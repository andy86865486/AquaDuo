; AquaDuo for Windows: the installer, one Setup.exe (windows/docs/installer-spec.md).  Pages: 歡迎, 授權合約 (我同意 /
; 我不同意: no install without 我同意), the install - what install.ps1 does - then 量測這台電腦 for 運算方式「自動」 and 完成.
; Built by build_setup.ps1, which stages the install folder (stage.ps1) and runs
;   ISCC /DStaged=<dist\AquaDuo-win> /DAppVersion=<version> /DOutputDir=<dist> windows\install\AquaDuo.iss
; Inno Setup 6.7.3.  Saved as UTF-8 without a BOM, as Inno Setup reads it.
; /DPreview=<folder>: a dry run that needs no administrator, for looking at the pages and trying the script, never for
; people - installed into that folder, the text service not registered, no Start-menu entry, user.ps1 not run (it would
; change this account's keyboards), and an uninstaller that is not in Settings > Apps (run its unins000.exe), which
; neither runs user.ps1 nor unregisters the text service (that would unregister the installed one).

#ifndef Staged
  #error Pass /DStaged=<the staged folder> (build_setup.ps1 does)
#endif
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef OutputDir
  #define OutputDir AddBackslash(SourcePath) + "..\..\dist"
#endif
#ifdef Preview
  #define RegFlags ""
  #define RegFlags32 "32bit"
#else
  #define RegFlags "regserver"
  #define RegFlags32 "regserver 32bit noregerror"
#endif

[Setup]
; The same AppId in every version, or an update is not recognised as one.
AppId={{C2BF792F-84A5-4362-B95C-1EA9C3A280A0}
AppName=AquaDuo
AppVersion={#AppVersion}
AppVerName=AquaDuo {#AppVersion}
AppPublisher=AquaDuo
AppCopyright=Copyright (c) 2026 Dio Hsieh and contributors
VersionInfoVersion={#AppVersion}
VersionInfoDescription=AquaDuo 安裝程式
UninstallDisplayName=AquaDuo
UninstallDisplayIcon={app}\AquaDuoSettings.exe
SetupIconFile=..\tip\tsf\aquaduo.ico
; Always Program Files\AquaDuo, as install.ps1 (installer-spec §6.3): no folder page, no Start-menu folder page, and
; no Ready page - 說明與授權's button is 安裝 (CurPageChanged; Inno leaves it 下一步).  The welcome page is shown: Inno 6
; skips it unless told not to.
DisableWelcomePage=no
#ifdef Preview
DefaultDirName={#Preview}
PrivilegesRequired=lowest
CreateUninstallRegKey=no
OutputBaseFilename=AquaDuo-{#AppVersion}-Setup-preview
Compression=none
#else
DefaultDirName={autopf}\AquaDuo
PrivilegesRequired=admin
OutputBaseFilename=AquaDuo-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
#endif
UsePreviousAppDir=no
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
; x64 Windows only: on Arm64 an x64 text service loads only into emulated x64 apps.
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0
; The text service is loaded into nearly every running app (Explorer too): the Restart Manager would offer to close
; them all.  Loaded files are renamed aside instead, as install.ps1 does (CurStepChanged below; installer-spec §6.2).
CloseApplications=no
RestartApplications=no
; The agreement people accept before installing (installer-spec §3): the terms Microsoft asks every user of vcomp140.dll
; to agree to (Visual Studio 2022's Distributable Code), the model's non-commercial licence, and where AquaDuo goes and
; how it is removed.  stage.ps1 installs the same text as licenses\LICENSE-AGREEMENT.txt.  A silent install accepts it.
LicenseFile=setup-license.txt
WizardStyle=modern dynamic
ShowLanguageDialog=no
SetupLogging=yes
UninstallLogging=yes
OutputDir={#OutputDir}

[Languages]
Name: "zh_TW"; MessagesFile: "inno\ChineseTraditional.isl"

[Messages]
; Inno's messages know [name] and [name/ver] but not [ver]: the version is put in by the preprocessor.
WelcomeLabel2=AquaDuo 是 Windows 的注音輸入法，使用標準注音鍵盤（大千式）。輸入一整句注音後，AquaDuo 會用在這台電腦上執行的語言模型轉換成中文；按錯鍵時，候選中也會列出修正後的句子。%n%n系統需求：64 位元的 Windows 10 或 Windows 11。CPU 有 AVX2 的話最順；比較舊的 CPU 可以改用顯示卡，安裝的最後會量測這台電腦該用哪個。%n%n隱私權：AquaDuo 完全離線，只在這台電腦上執行，不會連線到網際網路，也不會傳送任何資料。你送出的字詞會連同當時按下的按鍵、次數和時間記錄在這台電腦上，稱為「個人記憶」，用來調整候選的順序。%n%n這是 AquaDuo {#AppVersion} 測試版，以 AquaType 為基礎修改而成，不是 AquaType 官方版本。
LicenseLabel=安裝前請閱讀以下授權合約。
LicenseLabel3=請閱讀以下授權合約。選「我同意」後，才能按一下 [安裝]。
FinishedHeadingLabel=AquaDuo 安裝完成

[InstallDelete]
; Left by an install made with install.ps1: Setup's installs are removed in Settings > Apps, not with these scripts, and
; Windows no longer ships the Mac's MLX licence (installer-spec §6.1, §6.7).
Type: files; Name: "{app}\install.ps1"
Type: files; Name: "{app}\uninstall.ps1"
Type: files; Name: "{app}\licenses\LICENSE-MLX.txt"
; The D3D12 Agility SDK (a preview) that test builds before the first release shipped in webgpu\D3D12\: its licence
; does not allow redistributing it, and the WebGPU plugin shipped now (onnxruntime-ep-webgpu 0.5.0) does not use it
; (compute-device-spec.md §6).  SetAsideLoaded has renamed anything still loaded there by the time this runs.
Type: filesandordirs; Name: "{app}\webgpu\D3D12"

[Files]
; The text service, registered (DllRegisterServer, as regsvr32) after every file is in place.  The 64-bit one must
; register; the 32-bit one, for 32-bit apps, may fail as in install.ps1.  Removal does not leave it to the uninstaller
; (uninsneveruninstall): it is nearly always loaded then, and a file the uninstaller queues for deletion at restart under
; its own name keeps Setup from installing again before that restart.  CurUninstallStepChanged unregisters it and
; deletes it or renames it aside, and only the renamed copy waits for the restart (installer-spec §6.6).  No file has
; uninsrestartdelete, for the same reason: the other programs are stopped, and set aside like it if still held.
Source: "{#Staged}\AquaDuoTSF.dll"; DestDir: "{app}"; Flags: ignoreversion {#RegFlags} uninsneveruninstall
Source: "{#Staged}\x86\AquaDuoTSF.dll"; DestDir: "{app}\x86"; Flags: ignoreversion {#RegFlags32} uninsneveruninstall
Source: "{#Staged}\*"; Excludes: "\AquaDuoTSF.dll,\x86\AquaDuoTSF.dll,\AquaDuoEngine.exe,\install.ps1,\uninstall.ps1"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
; The engine's program last of all: once it is there, an open app that has the text service loaded starts it, and it holds
; the dictionary and the model.  Until then there is nothing to start (CloseEngine; installer-spec §6.2).
Source: "{#Staged}\AquaDuoEngine.exe"; DestDir: "{app}"; Flags: ignoreversion

#ifndef Preview
[Icons]
; In the Start menu's Programs itself, as install.ps1 puts it: an update over a script install has one, not two.
Name: "{commonprograms}\AquaDuo 設定"; Filename: "{app}\AquaDuoSettings.exe"; WorkingDir: "{app}"
#endif

[Run]
; postinstall: as the user who started Setup, not elevated.
Filename: "{app}\AquaDuoSettings.exe"; Description: "開啟 AquaDuo 設定"; Flags: postinstall nowait skipifsilent unchecked

[Code]
const
  MeasureOut = 'AquaDuo-setup-measure.json';
  MeasureDone = 'AquaDuo-setup-measure.done';
  StatusOut = 'AquaDuo-setup-status.json';
  UserLog = 'AquaDuo-setup-user.log';

var
  Upgrade: Boolean;              { an AquaDuo was already in the install folder (Setup's or install.ps1's) }
  UserStepsCode: Integer;        { user.ps1 -Install's exit code; -1: it could not be run }
  StatusRead, Measured, HardwareChanged: Boolean;   { measure-status: this user's stored measurement }
  LastCpu, LastGpu, Setting: Integer;
  LastDate, LastChoice: String;
  Conclusion: String;            { the measurement's line on the finished page }
  MeasurePage: TWizardPage;
  MeasureIntro, MeasureNote: TNewStaticText;
  MeasureCheck: TNewCheckBox;
  MeasuringPage: TOutputMarqueeProgressWizardPage;

{ ---- small helpers }

function AppPath(const Rel: String): String;
begin
  Result := ExpandConstant('{app}\' + Rel);
end;

{ A file in the %TEMP% of the user who started Setup, as that user's cmd.exe names it.  Setup's own %TEMP% is the same
  folder when that user approved UAC; when another account did (over-the-shoulder) the file is not there, and what it
  would have said is unknown (installer-spec §6.5). }
function UserTemp(const Name: String): String;
begin
  Result := ExpandConstant('{%TEMP}\' + Name);
end;

function ReadText(const FileName: String): String;
var
  S: AnsiString;
begin
  Result := '';
  if LoadStringFromFile(FileName, S) then
    Result := Trim(String(S));
end;

{ The raw value after "Key": in the one-line JSON the engine prints (no spaces, as nlohmann's dump writes it). }
function JsonValue(const S, Key: String): String;
var
  P, E: Integer;
begin
  Result := '';
  P := Pos('"' + Key + '":', S);
  if P = 0 then
    Exit;
  P := P + Length(Key) + 3;
  if Copy(S, P, 1) = '"' then begin
    P := P + 1;
    E := P;
    while (E <= Length(S)) and (S[E] <> '"') do
      E := E + 1;
  end else begin
    E := P;
    while (E <= Length(S)) and (S[E] <> ',') and (S[E] <> '}') do
      E := E + 1;
  end;
  Result := Trim(Copy(S, P, E - P));
end;

function JsonInt(const S, Key: String): Integer;
begin
  Result := StrToIntDef(JsonValue(S, Key), 0);
end;

function Ms(V: Integer): String;
begin
  Result := IntToStr(V) + ' 毫秒';
end;

{ 「這台電腦建議用：顯示卡（CPU 每鍵 420 毫秒，顯示卡 60 毫秒）」, as the settings app's 重新量測 says it }
function Recommendation(const Choice: String; Cpu, Gpu: Integer): String;
var
  Device, GpuText: String;
begin
  if Choice = 'gpu' then Device := '顯示卡' else Device := 'CPU';
  if Gpu > 0 then GpuText := '顯示卡 ' + Ms(Gpu) else GpuText := '找不到可用的顯示卡';
  Result := '這台電腦建議用：' + Device + '（CPU 每鍵 ' + Ms(Cpu) + '，' + GpuText + '）';
end;

{ 運算方式 is not 自動: the measurement chooses nothing until it is }
function SettingReminder: String;
begin
  Result := '';
  if Setting = 1 then
    Result := #13#10 + '運算方式目前選的是「CPU」；要照量測結果，請在 AquaDuo 設定改選「自動（建議）」。'
  else if Setting = 2 then
    Result := #13#10 + '運算方式目前選的是「顯示卡（GPU）」；要照量測結果，請在 AquaDuo 設定改選「自動（建議）」。';
end;

{ ---- running things as the user who started Setup }

{ cmd.exe /S /C "<CommandLine>", as the user who started Setup (ExecAsOriginalUser: not the administrator who approved
  UAC), so HKCU, %TEMP% and %LOCALAPPDATA% are that user's.  Wait: the exit code, or -1 if it could not be started. }
function RunAsUser(const CommandLine: String; Wait: Boolean): Integer;
var
  Code: Integer;
  How: TExecWait;
begin
  Result := -1;
  if Wait then How := ewWaitUntilTerminated else How := ewNoWait;
  Log('as the user: ' + CommandLine);
  if ExecAsOriginalUser(ExpandConstant('{sys}\cmd.exe'), '/S /C "' + CommandLine + '"', ExpandConstant('{app}'), SW_HIDE, How, Code) then begin
    if Wait then Result := Code else Result := 0;
  end else
    Log('could not run it: ' + SysErrorMessage(Code));
end;

function PowerShell: String;
begin
  Result := '"' + ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe') + '" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass';
end;

{ ---- the installed programs: stopped (only those in the install folder, as install.ps1 does) }

function WmiProcesses(const Where: String): Variant;
var
  Locator, Service: Variant;
begin
  Locator := CreateOleObject('WbemScripting.SWbemLocator');
  Service := Locator.ConnectServer('.', 'root\CIMV2');
  Result := Service.ExecQuery('SELECT ProcessId, ExecutablePath FROM Win32_Process WHERE ' + Where);
end;

{ whether any was running }
function StopInstalled(const ExeName: String): Boolean;
var
  Procs, P: Variant;
  I: Integer;
  Dir, Path: String;
begin
  Dir := AddBackslash(ExpandConstant('{app}'));
  Result := False;
  try
    Procs := WmiProcesses('Name = ''' + ExeName + '''');
    for I := 0 to Procs.Count - 1 do begin
      P := Procs.ItemIndex(I);
      Path := '';
      if not VarIsNull(P.ExecutablePath) then
        Path := P.ExecutablePath;
      if CompareText(Copy(Path, 1, Length(Dir)), Dir) = 0 then begin
        Log('stopping ' + Path + ' (process ' + IntToStr(P.ProcessId) + ')');
        P.Terminate(0);
        Result := True;
      end;
    end;
  except
    Log('could not stop ' + ExeName + ': ' + GetExceptionMessage);
  end;
  if Result then
    Sleep(500);                  { its files are let go of }
end;

{ the measurement's engine is still running (any user's) }
function Measuring: Boolean;
begin
  Result := False;
  try
    Result := WmiProcesses('Name = ''AquaDuoEngine.exe'' AND CommandLine LIKE ''%--command measure --decoder-dir%''').Count > 0;
  except
    Log('could not look for the measurement: ' + GetExceptionMessage);
  end;
end;

{ ---- loaded files: renamed aside (install.ps1's list), and the old ones removed once nothing holds them }

{ x86\AquaDuoTSF.dll -> x86_AquaDuoTSF.dll: a file's name in the install folder itself }
function Flat(const Rel: String): String;
begin
  Result := Rel;
  StringChangeEx(Result, '\', '_', True);
end;

function NowStamp: String;
begin
  Result := GetDateTimeString('yyyymmddhhnnss', #0, #0);
end;

{ Rel deleted, or, when something has it loaded, renamed aside: a loaded file cannot be deleted or overwritten, but it
  can be renamed.  At install beside itself, for the new file to take its place; at removal into the install folder
  itself, so that the folder it was in can go now and only the install folder waits for the restart. }
procedure SetAside(const Rel, Stamp: String; ToRoot: Boolean);
var
  F, Aside: String;
begin
  F := AppPath(Rel);
  if not FileExists(F) or DeleteFile(F) then
    Exit;
  if ToRoot then
    Aside := AppPath(Flat(Rel)) + '.old-' + Stamp
  else
    Aside := F + '.old-' + Stamp;
  if RenameFile(F, Aside) then
    Log('in use, renamed aside: ' + F + ' -> ' + Aside)
  else
    Log('in use and could not be renamed: ' + F);
end;

{ The engine, before its files are replaced or removed.  Stopping it is not enough: every open app that has the text
  service loaded starts it again as soon as it is asked for (engine_link.cpp, prestart and connect), and it holds the
  dictionary and the model, which can be neither replaced nor renamed then.  So its program goes first - with nothing
  under its name there is nothing to start - and then the engines that run are stopped.  They are found by the name they
  were started with, renamed or not.  Again until none is found: one may have been starting at that moment. }
procedure CloseEngine(ToRoot: Boolean);
var
  I: Integer;
begin
  SetAside('AquaDuoEngine.exe', NowStamp, ToRoot);
  for I := 1 to 5 do
    if not StopInstalled('AquaDuoEngine.exe') then
      Break;
end;

{ the files a running program or app can have loaded }
procedure SetAsideLoaded(ToRoot: Boolean);
var
  S: String;
begin
  S := NowStamp;
  SetAside('AquaDuoTSF.dll', S, ToRoot);
  SetAside('x86\AquaDuoTSF.dll', S, ToRoot);
  SetAside('AquaDuoEngine.exe', S, ToRoot);
  SetAside('aquadecoder.dll', S, ToRoot);
  SetAside('aquadecoder_avx2.dll', S, ToRoot);
  SetAside('aquadecoder_avx.dll', S, ToRoot);
  SetAside('aquadecoder_sse.dll', S, ToRoot);
  SetAside('vcomp140.dll', S, ToRoot);
  SetAside('onnxruntime.dll', S, ToRoot);
  SetAside('AquaDuoSettings.exe', S, ToRoot);
  SetAside('webgpu\onnxruntime_providers_webgpu.dll', S, ToRoot);
  SetAside('webgpu\dxcompiler.dll', S, ToRoot);
  { left by test builds before the first release, which shipped the D3D12 Agility SDK ([InstallDelete]) }
  SetAside('webgpu\D3D12\D3D12Core.dll', S, ToRoot);
  SetAside('webgpu\D3D12\d3d12SDKLayers.dll', S, ToRoot);
end;

{ *.old-* under Dir: deleted, unless something still holds them (the next install tries again) }
procedure DeleteOld(const Dir: String);
var
  FR: TFindRec;
  F: String;
begin
  if FindFirst(Dir + '\*', FR) then begin
    try
      repeat
        F := Dir + '\' + FR.Name;
        if (FR.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then begin
          if (FR.Name <> '.') and (FR.Name <> '..') then
            DeleteOld(F);
        end else if Pos('.old-', FR.Name) > 0 then
          DeleteFile(F);
      until not FindNext(FR);
    finally
      FindClose(FR);
    end;
  end;
end;

{ ---- what removal leaves (installer-spec §6.6) }

procedure DeleteAtRestart(const F: String);
begin
  try
    RestartReplace(F, '');
    Log('deleted when Windows restarts: ' + F);
  except
    Log('could not delete ' + F + ': ' + GetExceptionMessage);
  end;
end;

{ A folder under the install folder, Rel its path there ('x86\'): its files deleted, or, still held, moved into the
  install folder itself; then the folder.  Only a file that cannot be moved waits for the restart where it is, and the
  folder after it. }
procedure ClearFolder(const Dir, Rel, Stamp: String);
var
  FR: TFindRec;
  F, Aside: String;
begin
  if FindFirst(Dir + '\*', FR) then begin
    try
      repeat
        F := Dir + '\' + FR.Name;
        if (FR.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then begin
          if (FR.Name <> '.') and (FR.Name <> '..') then
            ClearFolder(F, Rel + FR.Name + '\', Stamp);
        end else if not DeleteFile(F) then begin
          Aside := AppPath(Flat(Rel + FR.Name));
          if Pos('.old-', FR.Name) = 0 then
            Aside := Aside + '.old-' + Stamp;
          if RenameFile(F, Aside) then
            Log('in use, moved aside: ' + F + ' -> ' + Aside)
          else
            DeleteAtRestart(F);
        end;
      until not FindNext(FR);
    finally
      FindClose(FR);
    end;
  end;
  if not RemoveDir(Dir) then
    DeleteAtRestart(Dir);
end;

{ After the uninstaller: everything left in the install folder - the files renamed aside, folders an install made with
  install.ps1 created (the uninstaller removes only the ones Setup created) - deleted now, or what is still held when
  Windows restarts, and the install folder after it.  Nothing keeps its own name in that queue, so Setup can install
  again before the restart. }
procedure ClearInstallFolder;
var
  FR: TFindRec;
  App, F, S: String;
begin
  App := ExpandConstant('{app}');
  if not DirExists(App) then
    Exit;                        { the uninstaller removed it: nothing was left }
  if CompareText(ExtractFileName(App), 'AquaDuo') <> 0 then begin
    Log('not clearing ' + App + ': not an AquaDuo folder');
    Exit;
  end;
  S := NowStamp;
  { the folders first: what they still hold comes up into the install folder }
  if FindFirst(App + '\*', FR) then begin
    try
      repeat
        if ((FR.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0) and (FR.Name <> '.') and (FR.Name <> '..') then
          ClearFolder(App + '\' + FR.Name, FR.Name + '\', S);
      until not FindNext(FR);
    finally
      FindClose(FR);
    end;
  end;
  if FindFirst(App + '\*', FR) then begin
    try
      repeat
        F := App + '\' + FR.Name;
        if ((FR.Attributes and FILE_ATTRIBUTE_DIRECTORY) = 0) and not DeleteFile(F) then
          DeleteAtRestart(F);
      until not FindNext(FR);
    finally
      FindClose(FR);
    end;
  end;
  if not RemoveDir(App) then
    DeleteAtRestart(App);        { Windows removes it then, if it is empty by then }
end;

{ regsvr32 /u: what Setup's regserver did, undone (DllUnregisterServer) }
procedure Unregister(const Regsvr32, Rel: String);
var
  Code: Integer;
begin
  if not FileExists(AppPath(Rel)) then
    Exit;
  if Exec(ExpandConstant(Regsvr32), '/u /s "' + AppPath(Rel) + '"', '', SW_HIDE, ewWaitUntilTerminated, Code) then
    Log('regsvr32 /u ' + Rel + ': exit code ' + IntToStr(Code))
  else
    Log('could not run regsvr32 /u ' + Rel + ': ' + SysErrorMessage(Code));
end;

{ ---- the measure page (installer-spec §5) }

procedure UpdateMeasureButton;
begin
  if MeasureCheck.Checked then
    WizardForm.NextButton.Caption := '開始量測(&M)'
  else
    WizardForm.NextButton.Caption := SetupMessage(msgButtonNext);
end;

procedure MeasureCheckClick(Sender: TObject);
begin
  UpdateMeasureButton;
end;

procedure InitializeWizard;
begin
  MeasurePage := CreateCustomPage(wpInfoAfter, '量測這台電腦', '讓運算方式「自動」知道這台電腦該用 CPU 還是顯示卡');

  MeasureIntro := TNewStaticText.Create(MeasurePage);
  MeasureIntro.Parent := MeasurePage.Surface;
  MeasureIntro.Width := MeasurePage.SurfaceWidth;
  MeasureIntro.WordWrap := True;
  MeasureIntro.AutoSize := True;
  MeasureIntro.Caption := 'AquaDuo 的運算方式設為「自動」（預設）時，會照這台電腦的速度決定用 CPU 還是顯示卡。' + #13#10#13#10 +
    '量測約需一分鐘。' + #13#10 +
    '請先關掉遊戲、影片和其他正在跑的程式，量的時候不要操作電腦，不然結果會不準。';

  MeasureCheck := TNewCheckBox.Create(MeasurePage);
  MeasureCheck.Parent := MeasurePage.Surface;
  MeasureCheck.Top := MeasureIntro.Top + MeasureIntro.Height + ScaleY(16);
  MeasureCheck.Width := MeasurePage.SurfaceWidth;
  MeasureCheck.Height := ScaleY(20);
  MeasureCheck.Caption := '現在量測（建議）';
  MeasureCheck.Checked := True;
  MeasureCheck.OnClick := @MeasureCheckClick;

  MeasureNote := TNewStaticText.Create(MeasurePage);
  MeasureNote.Parent := MeasurePage.Surface;
  MeasureNote.Top := MeasureCheck.Top + MeasureCheck.Height + ScaleY(12);
  MeasureNote.Width := MeasurePage.SurfaceWidth;
  MeasureNote.WordWrap := True;
  MeasureNote.AutoSize := True;

  MeasuringPage := CreateOutputMarqueeProgressPage('量測這台電腦', '量測中，請稍候');
end;

{ measure-status, as the user: whether this user's machine was measured, what it found, whether the hardware changed }
procedure ReadMeasureStatus;
var
  S: String;
begin
  DeleteFile(UserTemp(StatusOut));
  RunAsUser('"' + AppPath('AquaDuoEngine.exe') + '" --command measure-status > "%TEMP%\' + StatusOut + '" 2>nul', True);
  S := ReadText(UserTemp(StatusOut));
  DeleteFile(UserTemp(StatusOut));
  Log('measure-status: ' + S);
  StatusRead := Pos('"measured":', S) > 0;
  if not StatusRead then
    Exit;
  Measured := JsonValue(S, 'measured') = 'true';
  HardwareChanged := JsonValue(S, 'hardware_changed') = 'true';
  LastCpu := JsonInt(S, 'cpu_ms');
  LastGpu := JsonInt(S, 'gpu_ms');
  LastDate := JsonValue(S, 'date');
  LastChoice := JsonValue(S, 'choice');
  Setting := JsonInt(S, 'setting');
end;

procedure RunMeasurement;
var
  Cmd, S, Done: String;
  Waited: Integer;
  Started: Boolean;
begin
  DeleteFile(UserTemp(MeasureOut));
  DeleteFile(UserTemp(MeasureDone));
  StopInstalled('AquaDuoEngine.exe');     { the text service may have started it again since the install }
  { as the settings app's 重新量測 runs it, its log in that user's engine.log; "ok" or "fail" when it ends }
  Cmd := '"' + AppPath('AquaDuoEngine.exe') + '" --command measure --decoder-dir "' + AppPath('data\decoder') + '" --log "%LOCALAPPDATA%\AquaDuo\engine.log"' +
         ' > "%TEMP%\' + MeasureOut + '" 2>nul && (echo ok> "%TEMP%\' + MeasureDone + '") || (echo fail> "%TEMP%\' + MeasureDone + '")';
  MeasuringPage.SetText('量測中，約需一分鐘…', '量的時候請不要操作電腦。量完會自動進到下一頁。');
  MeasuringPage.Show;
  try
    if RunAsUser(Cmd, False) <> 0 then begin
      Conclusion := '量測沒有開始。之後可以在 AquaDuo 設定的「效能」按「重新量測」。';
      Exit;
    end;
    { until it says it is done - or, when its files cannot be seen from here (another account approved UAC), until its
      process has come and gone }
    Waited := 0;
    Started := False;
    while not FileExists(UserTemp(MeasureDone)) and (Waited < 20 * 60 * 1000) do begin
      MeasuringPage.Animate;
      Sleep(50);
      Waited := Waited + 50;
      if Waited mod 2000 = 0 then begin
        if Measuring then
          Started := True
        else if Started or (Waited >= 30000) then
          Break;
      end;
    end;
  finally
    MeasuringPage.Hide;
  end;
  Sleep(300);
  Done := ReadText(UserTemp(MeasureDone));
  S := ReadText(UserTemp(MeasureOut));
  DeleteFile(UserTemp(MeasureOut));
  DeleteFile(UserTemp(MeasureDone));
  Log('measure (' + IntToStr(Waited div 1000) + ' s, ' + Done + '): ' + S);
  if (Done = 'ok') and (JsonValue(S, 'ok') = 'true') then
    Conclusion := Recommendation(JsonValue(S, 'choice'), JsonInt(S, 'cpu_ms'), JsonInt(S, 'gpu_ms')) + '。' + SettingReminder
  else if Done = 'fail' then
    Conclusion := '量測沒有完成。之後可以在 AquaDuo 設定的「效能」按「重新量測」；詳細的記錄在 %LOCALAPPDATA%\AquaDuo\engine.log。'
  else
    Conclusion := '量測結束了，結果請到 AquaDuo 設定的「效能」查看。';
end;

{ ---- the install }

function InitializeSetup: Boolean;
begin
  Upgrade := FileExists(ExpandConstant('{autopf}\AquaDuo\AquaDuoTSF.dll'));
  UserStepsCode := -1;
  Result := True;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  S: String;
begin
  if CurStep = ssInstall then begin
    { no engine from here until the new one is in place, the last file of all ([Files]) }
    CloseEngine(False);
    { loaded files renamed aside for the new ones; old renamed copies go once nothing holds them }
    SetAsideLoaded(False);
    DeleteOld(ExpandConstant('{app}'));
  end else if CurStep = ssPostInstall then begin
    { this user's part: the keyboard, the engine at logon, the old variables (user.ps1, as install.ps1 runs it) }
    WizardForm.StatusLabel.Caption := '正在把 AquaDuo 注音加到鍵盤清單…';
#ifdef Preview
    Log('preview: user.ps1 -Install not run');
    UserStepsCode := 0;
#else
    DeleteFile(UserTemp(UserLog));
    UserStepsCode := RunAsUser(PowerShell + ' -File "' + AppPath('user.ps1') + '" -Install -Target "' + ExpandConstant('{app}') + '" > "%TEMP%\' + UserLog + '" 2>&1', True);
    S := ReadText(UserTemp(UserLog));
    DeleteFile(UserTemp(UserLog));
    Log('user.ps1 -Install: exit code ' + IntToStr(UserStepsCode) + #13#10 + S);
#endif
    ReadMeasureStatus;
  end else if CurStep = ssDone then begin
    { last of all, after a measurement, which wants no other engine: the search box and store apps may not start it }
#ifndef Preview
    RunAsUser(PowerShell + ' -File "' + AppPath('user.ps1') + '" -Start', False);
#endif
  end;
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Text: String;
  Delta: Integer;
begin
  if CurPageID = wpLicense then
    { the last page before the install, with no Ready page (DisableReadyPage's help: Inno leaves it 下一步); Inno keeps
      it disabled until 我同意 is chosen }
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall)
  else if CurPageID = MeasurePage.ID then begin
    { after the install there is nothing to go back to }
    WizardForm.BackButton.Visible := False;
    MeasureNote.Caption := '';
    if StatusRead and Measured and not HardwareChanged then begin
      { measured before, on this hardware: no need again }
      MeasureCheck.Checked := False;
      MeasureNote.Caption := '上次量測：' + LastDate + '（CPU 每鍵 ' + Ms(LastCpu) + '，';
      if LastGpu > 0 then
        MeasureNote.Caption := MeasureNote.Caption + '顯示卡 ' + Ms(LastGpu) + '）。'
      else
        MeasureNote.Caption := MeasureNote.Caption + '顯示卡不能用）。';
      MeasureNote.Caption := MeasureNote.Caption + '這台電腦的硬體沒有變，不必重新量測。' + #13#10#13#10;
    end else if StatusRead and Measured then
      MeasureNote.Caption := '上次量測（' + LastDate + '）之後，這台電腦的 CPU 或顯示卡換了，建議重新量測。' + #13#10#13#10;
    MeasureNote.Caption := MeasureNote.Caption + '不量的話，之後可以在 AquaDuo 設定的「效能」按「重新量測」。';
    UpdateMeasureButton;
  end else if CurPageID = wpFinished then begin
    { Inno shows 上一步 here because the measure page comes after the install; going back would only measure again }
    WizardForm.BackButton.Visible := False;
    if Conclusion = '' then begin
      if StatusRead and Measured then
        Conclusion := Recommendation(LastChoice, LastCpu, LastGpu) + '（上次量測，' + LastDate + '）。' + SettingReminder
      else
        Conclusion := '沒有量測。之後可以在 AquaDuo 設定的「效能」按「重新量測」；在那之前，運算方式「自動」先照預設的規則選。';
    end;
    Text := Conclusion + #13#10#13#10 +
      '開始使用：按 Win＋空白鍵切換輸入法，選「AquaDuo 注音」。';
    if Upgrade then
      Text := Text + #13#10 + '已經開著的程式還在用舊版，要關掉再打開才會換成新版；也可以登出再重新登入。'
    else
      Text := Text + #13#10 + '已經開著的程式可能要關掉再打開，才會出現 AquaDuo；清單裡還沒有的話，請登出再重新登入。';
    if UserStepsCode = 3 then
      Text := Text + #13#10#13#10 + '沒能把 AquaDuo 注音加到鍵盤清單：請在 Windows 設定的「時間與語言」，從中文（台灣）的語言選項加入鍵盤。'
    else if UserStepsCode <> 0 then
      Text := Text + #13#10#13#10 + '這個帳號的設定沒有完成（代碼 ' + IntToStr(UserStepsCode) + '）：鍵盤清單裡沒有 AquaDuo 的話，請在 Windows 設定的「時間與語言」，從中文（台灣）的語言選項加入鍵盤。';
    Text := Text + #13#10#13#10 + '設定：開始功能表的「AquaDuo 設定」，或在工作列的「中／英」上按右鍵。';
    WizardForm.FinishedLabel.Caption := Text;
    Delta := WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
    WizardForm.RunList.Top := WizardForm.RunList.Top + Delta;
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  { a silent install "clicks" Next too, and does not measure (installer-spec §5) }
  if (CurPageID = MeasurePage.ID) and MeasureCheck.Checked and not WizardSilent then
    RunMeasurement;
end;

{ ---- removal (installer-spec §6.6) }

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Forget: Boolean;
  Args: String;
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then begin
    Forget := False;
    if not UninstallSilent then
      Forget := MsgBox('要一併刪除你的個人記憶、設定和記錄檔嗎？' + #13#10#13#10 +
        '個人記憶是 AquaDuo 記住的選字（使用者資料夾中的 .aquaduo），設定包括運算方式的量測（登錄檔的 HKEY_CURRENT_USER\Software\AquaDuo），記錄檔是 %LOCALAPPDATA%\AquaDuo 裡的 engine.log。' + #13#10#13#10 +
        '保留的話，之後重新安裝 AquaDuo 會沿用。刪除後無法復原。', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
    StopInstalled('AquaDuoSettings.exe');
    CloseEngine(True);           { for good: nothing starts it again, to hold files or write back a deleted memory }
    { This user's part.  The uninstaller cannot run things as the user who started it (ExecAsOriginalUser is Setup's
      only), so this runs as the account that approved UAC - the same one, unless another account's password was typed. }
    Args := ' -File "' + AppPath('user.ps1') + '" -Uninstall';
    if Forget then
      Args := Args + ' -Forget';
#ifdef Preview
    Log('preview: not run: user.ps1' + Args);
#else
    if Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'), '-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass' + Args, ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, Code) then
      Log('user.ps1 -Uninstall: exit code ' + IntToStr(Code))
    else
      Log('user.ps1 -Uninstall could not be run: ' + SysErrorMessage(Code));
#endif
    { The text service (uninsneveruninstall, [Files]): unregistered - no app loads it any more - then deleted, or renamed
      aside when an app still has it loaded.  So is anything else still held.  The uninstaller then finds those
      files gone and removes the rest. }
#ifndef Preview
    Unregister('{sys}\regsvr32.exe', 'AquaDuoTSF.dll');
    Unregister('{syswow64}\regsvr32.exe', 'x86\AquaDuoTSF.dll');
#endif
    SetAsideLoaded(True);
  end else if CurUninstallStep = usPostUninstall then
    ClearInstallFolder;
end;
