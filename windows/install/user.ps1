# AquaType's steps for one user: the ones that belong to whoever installs or removes it, not to the machine.  Run as that
# user - the installer (Setup.exe) runs it with the credentials of the person who started Setup, not the administrator
# who approved UAC (windows/docs/installer-spec.md §4, §6.1); install.ps1 and uninstall.ps1 run it in their own session.
#   powershell -ExecutionPolicy Bypass -File user.ps1 -Install   [-Target <folder>]
#   powershell -ExecutionPolicy Bypass -File user.ps1 -Uninstall [-Forget]
# -Install: clears the user environment variables an earlier switcher left, adds "AquaType 注音" to this user's keyboards
#   (zh-TW), and starts the engine at logon (HKCU Run).  Exit code 3: the keyboard could not be added (everything else was).
# -Uninstall: takes AquaType off this user's keyboards, the logon entry and the variables go.  -Forget: also the personal
#   memory (%USERPROFILE%\.aquatype), the settings (HKCU\Software\AquaType, with 運算方式's measurement) and the engine's
#   log (%LOCALAPPDATA%\AquaType).
param([switch]$Install, [switch]$Uninstall, [switch]$Forget, [string]$Target = "$env:ProgramFiles\AquaType")
$ErrorActionPreference = 'Stop'
$clsid = '{87FA8DDA-2BA4-476C-8510-93DCD553AD2B}'; $prof = '{3A6B588B-D85E-4EB1-A28D-38F3F7BEBE92}'
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
Add-Type -Namespace AquaType -Name Input -MemberDefinition '[DllImport("input.dll", CharSet = CharSet.Unicode)] public static extern bool InstallLayoutOrTip(string psz, uint flags);'

# An earlier build's switcher (切換運算模式.bat) chose the CPU or the GPU with user environment variables.  The settings
# app's 運算方式 does that now (the installed engine ignores the variables), so they go, rather than linger with a path
# that may no longer be there.  (AQ_SYL_GPU and AQ_SYL_GPU_EP stay for measuring, set in a shell for aq_check.)
function Clear-GpuVariables {
    foreach ($v in 'AQ_SYL_GPU', 'AQ_SYL_GPU_EP') {
        if ($null -ne [Environment]::GetEnvironmentVariable($v, 'User')) { [Environment]::SetEnvironmentVariable($v, $null, 'User'); "cleared the user environment variable $v" }
    }
}

if ($Install) {
    Clear-GpuVariables
    $added = [AquaType.Input]::InstallLayoutOrTip("0404:$clsid$prof", 0)
    if (-not $added) { Write-Warning "could not add the keyboard; add it in Settings > Time & language > Language > 中文(台灣) > Keyboards" }
    $engine = "$Target\AquaTypeEngine.exe"; $data = "$Target\data"; $log = "$env:LOCALAPPDATA\AquaType\engine.log"
    New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
    $cmd = "`"$engine`" --command serve-pipe --decoder-dir `"$data\decoder`" --char-to-keys `"$data\char_to_keys.json`" --fallback-aqds `"$data\dict_store\dictionary_fallback.v1.aqds`" --fallback-manifest `"$data\dict_store\dictionary_fallback.v1.aqds.manifest.json`" --log `"$log`""
    Set-ItemProperty $run -Name 'AquaTypeEngine' -Value $cmd
    "added for $env:USERNAME"
    if (-not $added) { exit 3 }
    exit 0
}
if ($Uninstall) {
    $ErrorActionPreference = 'Continue'
    [void][AquaType.Input]::InstallLayoutOrTip("0404:$clsid$prof", 1)          # ILOT_UNINSTALL
    Remove-ItemProperty $run -Name 'AquaTypeEngine' -ErrorAction SilentlyContinue
    Clear-GpuVariables
    if ($Forget) {
        Remove-Item -Recurse -Force "$env:USERPROFILE\.aquatype" -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force 'HKCU:\Software\AquaType' -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force "$env:LOCALAPPDATA\AquaType" -ErrorAction SilentlyContinue
        "removed the personal memory, the settings and the log of $env:USERNAME"
    }
    "removed for $env:USERNAME"
    exit 0
}
throw "-Install or -Uninstall"
