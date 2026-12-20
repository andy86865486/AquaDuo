# Removes AquaType, as administrator:
#   powershell -ExecutionPolicy Bypass -File "C:\Program Files\AquaType\uninstall.ps1"
# Everything in the install folder goes: the programs, data\, licenses\, x86\ and webgpu\ (the GPU's
# onnxruntime_providers_webgpu.dll, dxcompiler.dll, D3D12\).  The personal memory (%USERPROFILE%\.aquatype) and the
# settings (HKCU\Software\AquaType, with 運算方式's measurement) are kept; delete them too to forget everything.
param([string]$Target = "$env:ProgramFiles\AquaType")
$ErrorActionPreference = 'Continue'
$clsid = '{87FA8DDA-2BA4-476C-8510-93DCD553AD2B}'; $prof = '{3A6B588B-D85E-4EB1-A28D-38F3F7BEBE92}'
Add-Type -Namespace AquaType -Name Input -MemberDefinition '[DllImport("input.dll", CharSet = CharSet.Unicode)] public static extern bool InstallLayoutOrTip(string psz, uint flags);'
[void][AquaType.Input]::InstallLayoutOrTip("0404:$clsid$prof", 1)          # ILOT_UNINSTALL
Remove-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'AquaTypeEngine' -ErrorAction SilentlyContinue
foreach ($v in 'AQ_SYL_GPU', 'AQ_SYL_GPU_EP') {             # an earlier build's switcher's, as install.ps1 clears them
    if ($null -ne [Environment]::GetEnvironmentVariable($v, 'User')) { [Environment]::SetEnvironmentVariable($v, $null, 'User') }
}
Remove-Item "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\AquaType 設定.lnk" -Force -ErrorAction SilentlyContinue
Get-Process AquaTypeSettings -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Target\*" } | Stop-Process -Force
Get-Process AquaTypeEngine -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Target\*" } | Stop-Process -Force   # only the installed one
if (Test-Path "$Target\x86\AquaTypeTSF.dll") { Start-Process -FilePath "$env:WINDIR\SysWOW64\regsvr32.exe" -ArgumentList "/u /s `"$Target\x86\AquaTypeTSF.dll`"" -Wait -WindowStyle Hidden }
if (Test-Path "$Target\AquaTypeTSF.dll") { Start-Process -FilePath "$env:WINDIR\System32\regsvr32.exe" -ArgumentList "/u /s `"$Target\AquaTypeTSF.dll`"" -Wait -WindowStyle Hidden }
Remove-Item -Recurse -Force $Target -ErrorAction SilentlyContinue
if (Test-Path $Target) { "some files are still in use; sign out and delete $Target" } else { "removed" }
