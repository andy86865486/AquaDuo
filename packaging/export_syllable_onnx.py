# Export AquaType's syllable model (the 12-layer bidirectional encoder, up to the MLM layer norm) to ONNX.
# The linears stay 4-bit: MLX's affine groups (w = q * scale + bias, 64 per group, 8 values per uint32 lowest bits
# first) map onto com.microsoft MatMulNBits (w = (q - zero_point) * scale, two values per byte, low nibble first) with
# zero_point = -bias / scale and the packed bytes reused as they are.  q, k and v are fused into one 3072-wide weight.
# Output: hidden [L, 1024] fp32, the array V2Model::syl_hidden returns; the span and character heads stay in C++.
# The Windows decoder built with AQ_WITH_ORT runs the syllable pass as this graph when syl.onnx is in its model folder
# (windows/install/stage.ps1 ships it):
#   python packaging/export_syllable_onnx.py packaging/payload/decoder packaging/payload/decoder/syl.onnx
# Needs numpy, safetensors and onnx.  Leave --accuracy-level at 0: 4 (int8 compute) drifts on long inputs (row cosine
# 0.94 at 44 keys) and is no faster.
# usage: python3 export_syllable_onnx.py <model_dir> <out.onnx> [--accuracy-level N] [--fixed-len L]
import sys, numpy as np, onnx
from onnx import helper as H, TensorProto as T, numpy_helper as NH
from safetensors.numpy import load_file

model_dir, out = sys.argv[1], sys.argv[2]
acc = int(sys.argv[sys.argv.index("--accuracy-level") + 1]) if "--accuracy-level" in sys.argv else 0
fixed = int(sys.argv[sys.argv.index("--fixed-len") + 1]) if "--fixed-len" in sys.argv else None
w = load_file(f"{model_dir}/model.safetensors")
D, NL, NH_, HD, EPS = 1024, 12, 16, 64, 1e-12
inits, nodes = [], []
def init(name, arr): inits.append(NH.from_array(np.ascontiguousarray(arr), name)); return name
def node(op, ins, outs, domain="", **kw): nodes.append(H.make_node(op, ins, outs, domain=domain, **kw)); return outs[0]
f32 = lambda a: a.astype(np.float32)

def qparts(name):
    q, s, b = w[name + ".weight.q"], f32(w[name + ".weight.scales"]), f32(w[name + ".weight.biases"])
    N, K = q.shape[0], q.shape[1] * 8
    s = np.where(s == 0, np.float32(1e-8), s)                     # a constant group: any scale works, the zero point carries it
    zp = -b / s
    packed = q.view(np.uint8).reshape(N, K // 64, 32)               # little-endian uint32 -> bytes: value 0 in the low nibble
    return packed, s, zp, f32(w[name + ".bias"]), N, K

SPLIT_ZP = "--float-zp" not in sys.argv
def mm4(x, names, tag):
    parts = [qparts(n) for n in names]
    packed = np.concatenate([p[0] for p in parts]); s = np.concatenate([p[1] for p in parts]); zp = np.concatenate([p[2] for p in parts])
    bias = np.concatenate([p[3] for p in parts]); N = packed.shape[0]; K = parts[0][5]
    if not SPLIT_ZP:   # float zero points: exact, but onnxruntime's CPU kernel takes a slow path for them
        y = node("MatMulNBits", [x, init(tag + ".B", packed), init(tag + ".s", s.reshape(-1)), init(tag + ".zp", zp.reshape(-1))], [tag + ".mm"],
                 domain="com.microsoft", K=K, N=N, bits=4, block_size=64, accuracy_level=acc)
        return node("Add", [y, init(tag + ".bias", bias)], [tag + ".y"])
    # Same weights, split so the 4-bit kernel needs no zero points: w = q s + b = (q - 8) s + c with c = 8 s + b constant per
    # group, so x.w = MatMulNBits(x; zero point 8) + groupsum(x) . c, where groupsum adds each group's 64 inputs.
    c = (8.0 * s - s * zp).astype(np.float32)                            # = 8 s + b
    y = node("MatMulNBits", [x, init(tag + ".B", packed), init(tag + ".s", s.reshape(-1))], [tag + ".mm"],
             domain="com.microsoft", K=K, N=N, bits=4, block_size=64, accuracy_level=acc)
    gs = node("ReduceSum", [node("Reshape", [x, init(tag + ".gshape", np.array([-1, K // 64, 64], np.int64))], [tag + ".xg"]),
                            init(tag + ".ax", np.array([-1], np.int64))], [tag + ".gs"], keepdims=0)
    yc = node("MatMul", [gs, init(tag + ".cT", np.ascontiguousarray(c.T))], [tag + ".yc"])
    return node("Add", [node("Add", [y, yc], [tag + ".y1"]), init(tag + ".bias", bias)], [tag + ".y"])

def ln(x, name, tag): return node("LayerNormalization", [x, init(tag + ".g", f32(w[name + ".weight"])), init(tag + ".b", f32(w[name + ".bias"]))], [tag], axis=-1, epsilon=EPS)
def gelu(x, tag): return node("Gelu", [x], [tag])                   # opset 20: 0.5 x (1 + erf(x / sqrt 2))

ids = "key_ids"
emb = node("Gather", [init("key_emb", f32(w["syl.key_emb"])), ids], ["emb"], axis=0)
L = node("Shape", [ids], ["L"])
zero = init("zero1", np.array([0], np.int64))
pos = node("Slice", [init("pos", f32(w["syl.pos"])), zero, L, zero], ["pos_l"])
x = node("Add", [node("Add", [emb, pos], ["e1"]), init("tok0", f32(w["syl.tok0"]))], ["e2"])
x = ln(x, "syl.emb_ln", "x_emb")
shp_heads = init("shp_heads", np.array([1, -1, NH_, HD], np.int64)); shp_flat = init("shp_flat", np.array([-1, D], np.int64))
scale = init("scale", np.array(1.0 / np.sqrt(HD), np.float32))
split = init("split", np.array([D, D, D], np.int64))
for i in range(NL):
    p = f"syl.layers.{i}."; t = f"l{i}"
    qkv = mm4(x, [p + "q", p + "k", p + "v"], t + ".qkv")
    nodes.append(H.make_node("Split", [qkv, split], [t + ".q", t + ".k", t + ".v"], axis=-1))
    q, k, v = [node("Transpose", [node("Reshape", [t + "." + c, shp_heads], [t + "." + c + "r"])], [t + "." + c + "t"], perm=[0, 2, 1, 3]) for c in "qkv"]
    sc = node("Mul", [node("MatMul", [q, node("Transpose", [k], [t + ".kT"], perm=[0, 1, 3, 2])], [t + ".qk"]), scale], [t + ".sc"])
    a = node("MatMul", [node("Softmax", [sc], [t + ".p"], axis=-1), v], [t + ".av"])
    a = node("Reshape", [node("Transpose", [a], [t + ".avt"], perm=[0, 2, 1, 3]), shp_flat], [t + ".a"])
    x = ln(node("Add", [x, mm4(a, [p + "o"], t + ".o")], [t + ".r1"]), p + "ln1", t + ".x1")
    f = gelu(mm4(x, [p + "ff1"], t + ".ff1"), t + ".g")
    x = ln(node("Add", [x, mm4(f, [p + "ff2"], t + ".ff2")], [t + ".r2"]), p + "ln2", t + ".x2")
hm = ln(gelu(mm4(x, ["syl.mlm_dense"], "mlm"), "mlm.g"), "syl.mlm_ln", "hidden")

Ldim = fixed if fixed else "L"
g = H.make_graph(nodes, "aquatype_syl", [H.make_tensor_value_info(ids, T.INT64, [Ldim])],
                 [H.make_tensor_value_info(hm, T.FLOAT, [Ldim, D])], inits)
m = H.make_model(g, opset_imports=[H.make_opsetid("", 20), H.make_opsetid("com.microsoft", 1)], producer_name="aquatype-export")
m.ir_version = 10
onnx.save(m, out, save_as_external_data=False)
print("wrote", out, "nodes", len(nodes), "acc", acc, "len", Ldim)
