# Builds the installer, dist\AquaType-<version>-Setup.exe (windows/docs/installer-spec.md): stages the install folder
# with stage.ps1, then compiles windows\install\AquaType.iss with Inno Setup 6's compiler, ISCC.exe.
#   powershell -ExecutionPolicy Bypass -File windows\install\build_setup.ps1 [-Build <build folder>] [-WebGpu <folder>] [-NoStage] [-Iscc <ISCC.exe>]
# Needs: Inno Setup 6 (winget install JRSoftware.InnoSetup; only whoever packages needs it); the 64-bit build with ONNX
# Runtime (-Build, default windows\build-ort, with the aq_decoder_copy target built) and the 32-bit text service
# (windows\build32), as stage.ps1 does; the WebGPU files (-WebGpu, default ..\webgpu-release beside the repo).
# -NoStage: compile what is already in dist\AquaType-win.
# The version is packaging/build_app.sh's VERSION, the Mac's: one version for both.  Setup.exe, like the staged folder,
# holds the model and third-party DLLs and is never committed.
param([string]$Build = "", [string]$WebGpu = "", [switch]$NoStage, [string]$Iscc = "")
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
if (-not $Build) { $Build = "$repo\windows\build-ort" }
$staged = "$repo\dist\AquaType-win"; $out = "$repo\dist"

$m = Select-String -Path "$repo\packaging\build_app.sh" -Pattern '^VERSION="([0-9]+(\.[0-9]+)*)"' | Select-Object -First 1
if (-not $m) { throw "no VERSION=""x.y.z"" line in packaging\build_app.sh" }
$version = $m.Matches[0].Groups[1].Value

if (-not $Iscc) {
    $Iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") |
            Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Iscc -or -not (Test-Path $Iscc)) { throw "Inno Setup 6 is not installed (winget install JRSoftware.InnoSetup), or give its ISCC.exe with -Iscc" }

if (-not $NoStage) {
    if ($WebGpu) { & "$PSScriptRoot\stage.ps1" -Build $Build -WebGpu $WebGpu } else { & "$PSScriptRoot\stage.ps1" -Build $Build }
}
# What Setup.exe is for: the GPU for 運算方式 (ONNX Runtime and its WebGPU files) and 32-bit apps too.
foreach ($f in 'AquaTypeTSF.dll', 'x86\AquaTypeTSF.dll', 'AquaTypeEngine.exe', 'AquaTypeSettings.exe', 'user.ps1', 'onnxruntime.dll', 'data\decoder\syl.onnx', 'webgpu\onnxruntime_providers_webgpu.dll', 'licenses\NOTICE.txt') {
    if (-not (Test-Path "$staged\$f")) { throw "$staged\$f is missing: stage with an ONNX Runtime build (-Build) and the WebGPU files (-WebGpu)" }
}
# The decoder names the commit it was built from ("<commit>-cpu+<date>", "-dirty" with uncommitted changes:
# decoder/native/cpu/aq_version.cmake).  A release is built from a clean tree at the commit its tag points to.
$decoderVersion = (& "$staged\AquaTypeEngine.exe" --version | Out-String).Trim() -replace '^AquaTypeEngine\s+', ''   # piped: PowerShell waits for a GUI-subsystem program only then
$head = try { (& git -C $repo rev-parse --short HEAD 2>$null) } catch { $null }
if (-not $head) { Write-Warning "git cannot say this tree's commit; the decoder is $decoderVersion" }
elseif ($decoderVersion -notlike "$head-cpu+*") { Write-Warning "the staged decoder is $decoderVersion, not this tree's commit $head with no changes (commit, then rebuild $Build)" }
else { "decoder $decoderVersion" }

$setup = "$out\AquaType-$version-Setup.exe"
if (Test-Path $setup) { Remove-Item $setup -Force }
$log = "$out\AquaType-$version-Setup.iscc.log"
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $Iscc -ArgumentList "`"/DStaged=$staged`"", "/DAppVersion=$version", "`"/DOutputDir=$out`"", "`"$PSScriptRoot\AquaType.iss`"" `
                   -RedirectStandardOutput $log -RedirectStandardError "$log.err" -NoNewWindow -Wait -PassThru
Get-Content "$log.err" | Add-Content $log; Remove-Item "$log.err"
$code = $p.ExitCode; $sw.Stop()
$warnings = Select-String -Path $log -Pattern '^\s*Warning' -CaseSensitive:$false
$warnings | ForEach-Object { Write-Warning $_.Line.Trim() }
if ($code -ne 0) { Get-Content $log -Tail 20; throw "ISCC failed ($code); its output is in $log" }
"{0} ({1:N0} MB, from {2:N0} MB staged) in {3:N0} s; {4} warning(s); ISCC's output: {5}" -f $setup, ((Get-Item $setup).Length / 1MB),
    ((Get-ChildItem -Recurse -File $staged | Measure-Object Length -Sum).Sum / 1MB), $sw.Elapsed.TotalSeconds, @($warnings).Count, $log
