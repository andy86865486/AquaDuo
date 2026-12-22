# Removes AquaDuo, as administrator:
#   powershell -ExecutionPolicy Bypass -File "C:\Program Files\AquaDuo\uninstall.ps1"
# Everything in the install folder goes: the programs, data\, licenses\, x86\ and webgpu\ (the GPU's
# onnxruntime_providers_webgpu.dll and dxcompiler.dll, and D3D12\ if an earlier build left it).  The personal memory
# (%USERPROFILE%\.aquaduo) and the settings (HKCU\Software\AquaDuo, with 運算方式's measurement) are kept; -Forget
# deletes them too, with the engine's log (%LOCALAPPDATA%\AquaDuo).
# For an install made with install.ps1 (development).  One made with Setup.exe is removed in Settings > Apps.
param([string]$Target = "$env:ProgramFiles\AquaDuo", [switch]$Forget)
$ErrorActionPreference = 'Continue'
# this user's part (user.ps1, as Setup's uninstaller does it): the keyboard list, the logon entry, the variables
if (Test-Path "$PSScriptRoot\user.ps1") { & "$PSScriptRoot\user.ps1" -Uninstall -Forget:$Forget } else { Write-Warning "user.ps1 is missing beside this script: AquaDuo stays in this user's keyboard list" }
Remove-Item "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\AquaDuo 設定.lnk" -Force -ErrorAction SilentlyContinue
Get-Process AquaDuoSettings -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Target\*" } | Stop-Process -Force
Get-Process AquaDuoEngine -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Target\*" } | Stop-Process -Force   # only the installed one
if (Test-Path "$Target\x86\AquaDuoTSF.dll") { Start-Process -FilePath "$env:WINDIR\SysWOW64\regsvr32.exe" -ArgumentList "/u /s `"$Target\x86\AquaDuoTSF.dll`"" -Wait -WindowStyle Hidden }
if (Test-Path "$Target\AquaDuoTSF.dll") { Start-Process -FilePath "$env:WINDIR\System32\regsvr32.exe" -ArgumentList "/u /s `"$Target\AquaDuoTSF.dll`"" -Wait -WindowStyle Hidden }
Remove-Item -Recurse -Force $Target -ErrorAction SilentlyContinue
if (Test-Path $Target) { "some files are still in use; sign out and delete $Target" } else { "removed" }
