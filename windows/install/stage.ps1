# Assembles the install folder (dist\AquaDuo-win) from the build and the restored payload:
#   AquaDuoTSF.dll  AquaDuoEngine.exe  AquaDuoSettings.exe  aquadecoder.dll (+ _avx2 / _avx / _sse, the one it loads)  vcomp140.dll (their OpenMP runtime)  data\decoder\*  data\dict_store\*  data\char_to_keys.json  data\char_readings_tw.tsv  data\terra_pinyin.dict.yaml  data\english_words.txt  data\english_whole.txt
#   webgpu\* (onnxruntime_providers_webgpu.dll, dxcompiler.dll: the GPU for 運算方式, in AQ_WITH_ORT builds)
#   install.ps1  uninstall.ps1  user.ps1 (development installs; Setup.exe, built from this folder by build_setup.ps1, takes only user.ps1)
#   licenses\* (windows\install\legal's NOTICE.txt and THIRD-PARTY-LICENSES.txt, the licence texts that apply to Windows,
#   and setup-license.txt - the agreement Setup.exe shows - as LICENSE-AGREEMENT.txt)
#   powershell -File windows\install\stage.ps1 [-Build <build folder>] [-WebGpu <folder>]
# -Build: the 64-bit build to take the binaries from (default windows\build), e.g. windows\build-ort for one configured
# with -DAQ_WITH_ORT=ON, which also ships onnxruntime.dll and data\decoder\syl.onnx.
# -WebGpu: the WebGPU execution provider's release files (default ..\webgpu-release beside the repo, when it is there).
param([string]$Build = "", [string]$WebGpu = "")
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$build = if ($Build) { (Resolve-Path $Build).Path } else { "$repo\windows\build" }
$out = "$repo\dist\AquaDuo-win"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force "$out\data\decoder", "$out\data\dict_store", "$out\licenses" | Out-Null
Copy-Item "$build\AquaDuoTSF.dll", "$build\AquaDuoEngine.exe", "$build\aquadecoder.dll", "$build\aquadecoder_avx2.dll", "$build\aquadecoder_avx.dll", "$build\aquadecoder_sse.dll", "$build\vcomp140.dll", "$build\AquaDuoSettings.exe" $out
# for 32-bit apps: cmake -S windows -B windows\build32 -G Ninja -DCMAKE_BUILD_TYPE=Release -DAQ_TIP_ONLY=ON (vcvars32)
New-Item -ItemType Directory -Force "$out\x86" | Out-Null
Copy-Item "$repo\windows\build32\AquaDuoTSF.dll" "$out\x86"
# The switches of typing_test and of measuring (environment variables: AQ_PIPE, AQ_TRACE, AQTIP_TRACE) belong to the test
# build, <build>\test\AquaDuoTSF.dll.  In an installed text service they would hand out what is typed.
foreach ($dll in "$out\AquaDuoTSF.dll", "$out\x86\AquaDuoTSF.dll") {
    $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($dll)).Replace("`0", '')
    foreach ($switch in 'AQ_PIPE', 'AQ_TRACE', 'AQTIP_TRACE') { if ($text.Contains($switch)) { throw "$dll has the test switch $switch`: it is a test build, or older than the change that took them out" } }
}
$dec = "$repo\packaging\payload\decoder"
Copy-Item "$dec\model.json", "$dec\model.safetensors", "$dec\norm_rank.bin", "$dec\tables.json", "$dec\tables.safetensors" "$out\data\decoder"
# A build with ONNX Runtime (cmake -DAQ_WITH_ORT=ON -DAQ_ORT_DIR=<package>) runs the syllable pass as syl.onnx from the
# model folder: the runtime goes beside the decoder, the graph (made from model.safetensors) into data\decoder.
if (Test-Path "$build\onnxruntime.dll") {
    if (-not (Test-Path "$dec\syl.onnx")) {
        throw "this build has ONNX Runtime but $dec\syl.onnx is missing: python packaging\export_syllable_onnx.py packaging\payload\decoder packaging\payload\decoder\syl.onnx"
    }
    Copy-Item "$build\onnxruntime.dll" $out
    Copy-Item "$dec\syl.onnx" "$out\data\decoder"
    $ortDir = Select-String -Path "$build\CMakeCache.txt" -Pattern '^AQ_ORT_DIR:PATH=(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value }
    if ($ortDir -and (Test-Path "$ortDir\LICENSE")) {
        Copy-Item "$ortDir\LICENSE" "$out\licenses\LICENSE-onnxruntime.txt"
        if (Test-Path "$ortDir\ThirdPartyNotices.txt") { Copy-Item "$ortDir\ThirdPartyNotices.txt" "$out\licenses\ThirdPartyNotices-onnxruntime.txt" }
    }
}
# The WebGPU execution provider (windows/docs/compute-device-spec.md §6), for 運算方式 「顯示卡」 and 「自動」: ONNX Runtime's
# MIT plugin (PyPI onnxruntime-ep-webgpu 0.5.0, the last one built without the D3D12 Agility SDK: 0.6.0 ships a preview
# of it, whose licence does not allow redistributing it), and DirectXShaderCompiler's release dxcompiler.dll (GitHub
# v1.10.2611, not the plugin's own 1.8).  The decoder finds them in webgpu\ beside itself.  Taken from a folder laid
# out as webgpu\ and licenses\ - ..\webgpu-release, whose README says where each file comes from - and, like syl.onnx,
# never kept in the repo.  Each file must be the one checked for the release (SHA256 below, 2026-12-21), so nothing else
# ships by mistake: the copies in Windows ML's package look alike and may not be redistributed, nor may 0.6.0's D3D12\.
$webgpuFiles = [ordered]@{
    'webgpu\onnxruntime_providers_webgpu.dll' = 'dbbbbe7e22e8323167ca2f4c3f5bd7c72a2cc2ff66d00afe0c80251dadcf6ff0'
    'webgpu\dxcompiler.dll'                   = '518cca724267f5d89e1ab5610b70cdcb29311ed65bb9f20ce956f451e7245238'
    'licenses\webgpu\LICENSE'                 = 'c250d6278f0b47a6439fb7592b08b58a55eb9f535aa49a1db63211c3f982b674'
    'licenses\webgpu\ThirdPartyNotices.txt'   = 'c53a76501ef60db6f865f20599f220761201ac4057683acefdab37d861b86622'
    'licenses\dxc\LICENSE-LLVM.txt'           = '729615317e28dd03907e46f0fc3b5e88f7853cee61d1a1471d2749335516b46f'
    'licenses\dxc\LICENCE-MIT.txt'            = '903df5512f7d02609fed0c780a9b704f5a3eeb6e4d84ebe42a29845c81899a3c'
}
$webgpuSrc = if ($WebGpu) { (Resolve-Path $WebGpu).Path } elseif (Test-Path "$repo\..\webgpu-release\webgpu") { (Resolve-Path "$repo\..\webgpu-release").Path } else { $null }
if (-not (Test-Path "$build\onnxruntime.dll")) { $webgpuSrc = $null }   # the GPU runs the ONNX graph: nothing to do without ONNX Runtime
if ($webgpuSrc) {
    foreach ($f in $webgpuFiles.Keys) {
        $from = Join-Path $webgpuSrc $f
        if (-not (Test-Path $from)) { throw "$from is missing (-WebGpu: a folder with webgpu\ and licenses\, see windows/docs/compute-device-spec.md §6)" }
        $hash = (Get-FileHash -Algorithm SHA256 $from).Hash.ToLower()
        if ($hash -ne $webgpuFiles[$f]) { throw "$from is not the release file checked for AquaDuo (SHA256 $hash); see windows/docs/compute-device-spec.md §6" }
        $to = Join-Path $out $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item $from $to
    }
    "WebGPU execution provider from $webgpuSrc"
} elseif (Test-Path "$build\onnxruntime.dll") {
    Write-Warning "no WebGPU execution provider (-WebGpu <folder>, or ..\webgpu-release): this install cannot use the GPU"
}
$ds = "$repo\packaging\payload\dict_store"
Copy-Item "$ds\dictionary_fallback.v1.aqds", "$ds\dictionary_fallback.v1.aqds.manifest.json" "$out\data\dict_store"
Copy-Item "$repo\data\char_to_keys.json" "$out\data"
Copy-Item "$repo\data\char_readings_tw.tsv" "$out\data"   # Taiwan's readings, which replace Terra Pinyin's for the characters it has (packaging\build_char_readings.py)
Copy-Item "$repo\data\particles_tw.tsv" "$out\data"   # 語助詞 and the readings they are said with (windows/docs/candidate-order.md)
Copy-Item "$repo\packaging\payload\rime\terra_pinyin.dict.yaml" "$out\data"   # a character's other readings: the engine reads it beside char_to_keys.json
Copy-Item "$repo\data\english_words.txt", "$repo\data\english_whole.txt" "$out\data"   # the common words of 英文補完 (packaging\build_english_words.py), beside it too
Copy-Item "$PSScriptRoot\install.ps1", "$PSScriptRoot\uninstall.ps1", "$PSScriptRoot\user.ps1" $out
# The Mac's notices (packaging\legal) name its own parts and paths - MLX, librime, AquaType.app - so Windows has its own
# NOTICE.txt and THIRD-PARTY-LICENSES.txt (windows/docs/installer-spec.md §6.7), with the licence texts that apply here.
Copy-Item "$repo\LICENSE" "$out\licenses"
Copy-Item "$PSScriptRoot\legal\NOTICE.txt", "$PSScriptRoot\legal\THIRD-PARTY-LICENSES.txt" "$out\licenses"
Copy-Item "$PSScriptRoot\setup-license.txt" "$out\licenses\LICENSE-AGREEMENT.txt"   # the agreement Setup.exe asks people to accept, kept to read again
Copy-Item "$repo\packaging\legal\LICENSE-Apache-2.0.txt", "$repo\packaging\legal\LICENSE-CC-BY-NC-4.0.txt", "$repo\packaging\legal\LICENSE-LGPL-3.0.txt" "$out\licenses"
Copy-Item "$repo\third_party\squirrel\LICENSE.txt" "$out\licenses\LICENSE-GPL-3.0.txt"     # the text service and the settings window
$size = (Get-ChildItem -Recurse $out | Measure-Object Length -Sum).Sum / 1MB
"staged $out ({0:N0} MB)" -f $size
