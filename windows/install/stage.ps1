# Assembles the install folder (dist\AquaType-win) from the build and the restored payload:
#   AquaTypeTSF.dll  AquaTypeEngine.exe  AquaTypeSettings.exe  aquadecoder.dll (+ _avx2 / _sse, the one it loads)  vcomp140.dll (their OpenMP runtime)  data\decoder\*  data\dict_store\*  data\char_to_keys.json  data\char_readings_tw.tsv  data\terra_pinyin.dict.yaml
#   install.ps1  uninstall.ps1  licenses\*
#   powershell -File windows\install\stage.ps1 [-Build <build folder>]
# -Build: the 64-bit build to take the binaries from (default windows\build), e.g. windows\build-ort for one configured
# with -DAQ_WITH_ORT=ON, which also ships onnxruntime.dll and data\decoder\syl.onnx.
param([string]$Build = "")
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$build = if ($Build) { (Resolve-Path $Build).Path } else { "$repo\windows\build" }
$out = "$repo\dist\AquaType-win"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force "$out\data\decoder", "$out\data\dict_store", "$out\licenses" | Out-Null
Copy-Item "$build\AquaTypeTSF.dll", "$build\AquaTypeEngine.exe", "$build\aquadecoder.dll", "$build\aquadecoder_avx2.dll", "$build\aquadecoder_sse.dll", "$build\vcomp140.dll", "$build\AquaTypeSettings.exe" $out
# for 32-bit apps: cmake -S windows -B windows\build32 -G Ninja -DCMAKE_BUILD_TYPE=Release -DAQ_TIP_ONLY=ON (vcvars32)
New-Item -ItemType Directory -Force "$out\x86" | Out-Null
Copy-Item "$repo\windows\build32\AquaTypeTSF.dll" "$out\x86"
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
$ds = "$repo\packaging\payload\dict_store"
Copy-Item "$ds\dictionary_fallback.v1.aqds", "$ds\dictionary_fallback.v1.aqds.manifest.json" "$out\data\dict_store"
Copy-Item "$repo\data\char_to_keys.json" "$out\data"
Copy-Item "$repo\data\char_readings_tw.tsv" "$out\data"   # Taiwan's readings, which replace Terra Pinyin's for the characters it has (packaging\build_char_readings.py)
Copy-Item "$repo\packaging\payload\rime\terra_pinyin.dict.yaml" "$out\data"   # a character's other readings: the engine reads it beside char_to_keys.json
Copy-Item "$PSScriptRoot\install.ps1", "$PSScriptRoot\uninstall.ps1" $out
Copy-Item "$repo\LICENSE", "$repo\NOTICE.txt" "$out\licenses"
Copy-Item "$repo\packaging\legal\*" "$out\licenses"
Copy-Item "$repo\third_party\squirrel\LICENSE.txt" "$out\licenses\LICENSE-GPL-3.0.txt"     # the text service and the settings window
$size = (Get-ChildItem -Recurse $out | Measure-Object Length -Sum).Sum / 1MB
"staged $out ({0:N0} MB)" -f $size
