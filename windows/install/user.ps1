# AquaDuo's steps for one user: the ones that belong to whoever installs or removes it, not to the machine.  Run as that
# user - the installer (Setup.exe) runs it with the credentials of the person who started Setup, not the administrator
# who approved UAC (windows/docs/installer-spec.md §4, §6.1); install.ps1 and uninstall.ps1 run it in their own session.
#   powershell -ExecutionPolicy Bypass -File user.ps1 -Install   [-Target <folder>]
#   powershell -ExecutionPolicy Bypass -File user.ps1 -Start
#   powershell -ExecutionPolicy Bypass -File user.ps1 -Uninstall [-Forget]
# -Install: clears the user environment variables an earlier switcher left, adds "AquaDuo 注音" to this user's keyboards
#   (zh-TW), starts the engine at logon (HKCU Run), and lets Windows' search box and store apps read the settings.  Exit
#   code 3: the keyboard could not be added (everything else was).
# -Start: starts the engine now, as the logon entry does, for a program that may not start it itself (the search box: it had no
#   candidates after an install until some other program was typed in).  Setup's last step; not when elevated.
# -Uninstall: takes AquaDuo off this user's keyboards, the logon entry and the variables go.  -Forget: also the personal
#   memory (%USERPROFILE%\.aquaduo), the settings (HKCU\Software\AquaDuo, with 運算方式's measurement) and the engine's
#   log (%LOCALAPPDATA%\AquaDuo).
param([switch]$Install, [switch]$Start, [switch]$Uninstall, [switch]$Forget, [string]$Target = "$env:ProgramFiles\AquaDuo")
$ErrorActionPreference = 'Stop'
$clsid = '{145D04D2-C197-4126-959D-2235F303CF3F}'; $prof = '{BCCE4F97-C754-4215-97E4-F6639A594A90}'
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
function Add-InputCall { Add-Type -Namespace AquaDuo -Name Input -MemberDefinition '[DllImport("input.dll", CharSet = CharSet.Unicode)] public static extern bool InstallLayoutOrTip(string psz, uint flags);' }

# An earlier build's switcher (切換運算模式.bat) chose the CPU or the GPU with user environment variables.  The settings
# app's 運算方式 does that now (the installed engine ignores the variables), so they go, rather than linger with a path
# that may no longer be there.  (AQ_SYL_GPU and AQ_SYL_GPU_EP stay for measuring, set in a shell for aq_check.)
function Clear-GpuVariables {
    foreach ($v in 'AQ_SYL_GPU', 'AQ_SYL_GPU_EP') {
        if ($null -ne [Environment]::GetEnvironmentVariable($v, 'User')) { [Environment]::SetEnvironmentVariable($v, $null, 'User'); "cleared the user environment variable $v" }
    }
}

# The search box and store apps run in a container (AppContainer), where a key is out of reach unless it says otherwise: the
# text service typed there with the defaults, 中英混打 off and the light list whatever was chosen (measured 2026-12-25).  They
# may read AquaDuo's settings, and not change them.
function Grant-ContainerRead($Key) {
    if (-not (Test-Path $Key)) { New-Item $Key | Out-Null }
    $acl = Get-Acl $Key; $packages = New-Object System.Security.Principal.SecurityIdentifier 'S-1-15-2-1'      # ALL APPLICATION PACKAGES
    $acl.SetAccessRule((New-Object System.Security.AccessControl.RegistryAccessRule($packages, 'ReadKey', 'ContainerInherit', 'None', 'Allow')))
    Set-Acl $Key $acl
}

if ($Install) {
    Add-InputCall; Clear-GpuVariables
    $added = [AquaDuo.Input]::InstallLayoutOrTip("0404:$clsid$prof", 0)
    if (-not $added) { Write-Warning "could not add the keyboard; add it in Settings > Time & language > Language > 中文(台灣) > Keyboards" }
    $engine = "$Target\AquaDuoEngine.exe"; $data = "$Target\data"; $log = "$env:LOCALAPPDATA\AquaDuo\engine.log"
    New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
    $cmd = "`"$engine`" --command serve-pipe --decoder-dir `"$data\decoder`" --char-to-keys `"$data\char_to_keys.json`" --fallback-aqds `"$data\dict_store\dictionary_fallback.v1.aqds`" --fallback-manifest `"$data\dict_store\dictionary_fallback.v1.aqds.manifest.json`" --log `"$log`""
    Set-ItemProperty $run -Name 'AquaDuoEngine' -Value $cmd
    try { Grant-ContainerRead 'HKCU:\Software\AquaDuo' } catch { Write-Warning "the search box and store apps cannot read the settings: $_" }
    "added for $env:USERNAME"
    if (-not $added) { exit 3 }
    exit 0
}
if ($Uninstall) {
    $ErrorActionPreference = 'Continue'; Add-InputCall
    [void][AquaDuo.Input]::InstallLayoutOrTip("0404:$clsid$prof", 1)          # ILOT_UNINSTALL
    Remove-ItemProperty $run -Name 'AquaDuoEngine' -ErrorAction SilentlyContinue
    Clear-GpuVariables
    if ($Forget) {
        Remove-Item -Recurse -Force "$env:USERPROFILE\.aquaduo" -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force 'HKCU:\Software\AquaDuo' -ErrorAction SilentlyContinue
        Remove-Item -Recurse -Force "$env:LOCALAPPDATA\AquaDuo" -ErrorAction SilentlyContinue
        "removed the personal memory, the settings and the log of $env:USERNAME"
    }
    "removed for $env:USERNAME"
    exit 0
}
if ($Start) {
    $me = New-Object Security.Principal.WindowsPrincipal ([Security.Principal.WindowsIdentity]::GetCurrent())
    if ($me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { "elevated: the engine is left to the first program typed in"; exit 0 }
    $cmd = (Get-ItemProperty $run -Name 'AquaDuoEngine' -ErrorAction SilentlyContinue).AquaDuoEngine
    if ($cmd -notmatch '^"([^"]+)"\s+(.*)$') { "no logon entry"; exit 1 }
    Start-Process -FilePath $Matches[1] -ArgumentList $Matches[2] -WindowStyle Hidden          # one already running keeps its place: the second exits
    "started for $env:USERNAME"
    exit 0
}
throw "-Install, -Start or -Uninstall"
