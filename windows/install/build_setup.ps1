# Builds the installer, dist\AquaDuo-<version>-Setup.exe (windows/docs/installer-spec.md): stages the install folder
# with stage.ps1, then compiles windows\install\AquaDuo.iss with Inno Setup 6's compiler, ISCC.exe.
#   powershell -ExecutionPolicy Bypass -File windows\install\build_setup.ps1 [-Build <build folder>] [-WebGpu <folder>] [-NoStage] [-Iscc <ISCC.exe>]
# Needs: Inno Setup 6 (winget install JRSoftware.InnoSetup; only whoever packages needs it); the 64-bit build with ONNX
# Runtime (-Build, default windows\build-ort, with the aq_decoder_copy target built) and the 32-bit text service
# (windows\build32), as stage.ps1 does; the WebGPU files (-WebGpu, default ..\webgpu-release beside the repo).
# -NoStage: compile what is already in dist\AquaDuo-win.
# The version is windows/VERSION, AquaDuo's own: not that of AquaType for the Mac (packaging/build_app.sh).  Setup.exe, like the staged folder,
# holds the model and third-party DLLs and is never committed.
param([string]$Build = "", [string]$WebGpu = "", [switch]$NoStage, [string]$Iscc = "")
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
if (-not $Build) { $Build = "$repo\windows\build-ort" }
$staged = "$repo\dist\AquaDuo-win"; $out = "$repo\dist"

$version = (Get-Content "$repo\windows\VERSION" -TotalCount 1).Trim()
if ($version -notmatch '^[0-9]+(\.[0-9]+){2}$') { throw "windows\VERSION has no version x.y.z" }

if (-not $Iscc) {
    $Iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") |
            Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Iscc -or -not (Test-Path $Iscc)) { throw "Inno Setup 6 is not installed (winget install JRSoftware.InnoSetup), or give its ISCC.exe with -Iscc" }

if (-not $NoStage) {
    if ($WebGpu) { & "$PSScriptRoot\stage.ps1" -Build $Build -WebGpu $WebGpu } else { & "$PSScriptRoot\stage.ps1" -Build $Build }
}
# What Setup.exe is for: the GPU for 運算方式 (ONNX Runtime and its WebGPU files) and 32-bit apps too.
foreach ($f in 'AquaDuoTSF.dll', 'x86\AquaDuoTSF.dll', 'AquaDuoEngine.exe', 'AquaDuoSettings.exe', 'user.ps1', 'onnxruntime.dll', 'data\decoder\syl.onnx', 'webgpu\onnxruntime_providers_webgpu.dll', 'licenses\NOTICE.txt') {
    if (-not (Test-Path "$staged\$f")) { throw "$staged\$f is missing: stage with an ONNX Runtime build (-Build) and the WebGPU files (-WebGpu)" }
}
# The decoder names the commit it was built from ("<commit>-cpu+<date>", "-dirty" with uncommitted changes:
# decoder/native/cpu/aq_version.cmake).  A release is built from a clean tree at the commit its tag points to.
$decoderVersion = (& "$staged\AquaDuoEngine.exe" --version | Out-String).Trim() -replace '^AquaDuoEngine\s+', ''   # piped: PowerShell waits for a GUI-subsystem program only then
$head = try { (& git -C $repo rev-parse --short HEAD 2>$null) } catch { $null }
if (-not $head) { Write-Warning "git cannot say this tree's commit; the decoder is $decoderVersion" }
elseif ($decoderVersion -notlike "$head-cpu+*") { Write-Warning "the staged decoder is $decoderVersion, not this tree's commit $head with no changes (commit, then rebuild $Build)" }
else { "decoder $decoderVersion" }
# 「關於」 names the commit the settings program was compiled at (build_info.cmake; with a + if there were changes)
$settingsText = [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes("$staged\AquaDuoSettings.exe"))
$head7 = try { (& git -C $repo rev-parse --short=7 HEAD 2>$null) } catch { $null }
if ($head7 -and -not $settingsText.Contains("$head7`0")) { Write-Warning "the staged settings program does not name this tree's commit $head7 with no changes (commit, then rebuild $Build)" }

$setup = "$out\AquaDuo-$version-Setup.exe"
if (Test-Path $setup) { Remove-Item $setup -Force }
$log = "$out\AquaDuo-$version-Setup.iscc.log"
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $Iscc -ArgumentList "`"/DStaged=$staged`"", "/DAppVersion=$version", "`"/DOutputDir=$out`"", "`"$PSScriptRoot\AquaDuo.iss`"" `
                   -RedirectStandardOutput $log -RedirectStandardError "$log.err" -NoNewWindow -Wait -PassThru
Get-Content "$log.err" | Add-Content $log; Remove-Item "$log.err"
$code = $p.ExitCode; $sw.Stop()
$warnings = Select-String -Path $log -Pattern '^\s*Warning' -CaseSensitive:$false
$warnings | ForEach-Object { Write-Warning $_.Line.Trim() }
if ($code -ne 0) { Get-Content $log -Tail 20; throw "ISCC failed ($code); its output is in $log" }
"{0} ({1:N0} MB, from {2:N0} MB staged) in {3:N0} s; {4} warning(s); ISCC's output: {5}" -f $setup, ((Get-Item $setup).Length / 1MB),
    ((Get-ChildItem -Recurse -File $staged | Measure-Object Length -Sum).Sum / 1MB), $sw.Elapsed.TotalSeconds, @($warnings).Count, $log
