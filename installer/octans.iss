#ifndef MyAppVersion
  #define MyAppVersion "2.1.16"
#endif

[Setup]
AppId={{8E9A3F21-4B6C-4D7E-9A12-5C8F0E3B7D41}
AppName=Octans
AppVersion={#MyAppVersion}
AppVerName=Octans v{#MyAppVersion}
AppPublisher=Octans
DefaultDirName={autopf}\Octans
DefaultGroupName=Octans
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
SetupIconFile=..\assets\octans.ico
UninstallDisplayIcon={app}\Octans.exe
UninstallDisplayName=Octans v{#MyAppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
OutputDir=..\dist
OutputBaseFilename=Octans-Setup-v{#MyAppVersion}
CloseApplications=force
CloseApplicationsFilter=Octans.exe,octans-cli.exe
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
LaunchAfterInstall=立即启动 Octans
TaskAutostart=开机自动启动 Octans（静默驻留托盘）
TaskDesktopIcon=创建桌面快捷方式
DiagnosticsShortcut=Octans 设备诊断 (Diagnostics)
UninstallShortcut=卸载 Octans

[Tasks]
Name: "autostart"; Description: "{cm:TaskAutostart}"
Name: "desktopicon"; Description: "{cm:TaskDesktopIcon}"; Flags: unchecked

[InstallDelete]
Type: files; Name: "{app}\octans-add.exe"
Type: files; Name: "{autoprograms}\Octans\Octans 添加设备向导.lnk"

[Files]
Source: "..\build\Octans.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\octans-cli.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "Octans-Diagnostics.cmd"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\fonts\AnthropicSerifWebText.ttf"; DestDir: "{app}\fonts"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{autoprograms}\Octans\Octans"; Filename: "{app}\Octans.exe"
Name: "{autoprograms}\Octans\{cm:DiagnosticsShortcut}"; Filename: "{app}\Octans.exe"; Parameters: "--diagnostics"; WorkingDir: "{app}"
Name: "{autoprograms}\Octans\{cm:UninstallShortcut}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Octans"; Filename: "{app}\Octans.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Octans"; ValueData: """{app}\Octans.exe"" --silent"; Flags: uninsdeletevalue; Check: ShouldAutostart
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "Octans"; Flags: deletevalue; Check: not ShouldAutostart

[INI]
Filename: "{userappdata}\Octans\config.ini"; Section: "General"; Key: "AutostartInitialized"; String: "1"

[Run]
Filename: "{app}\Octans.exe"; Description: "{cm:LaunchAfterInstall}"; Flags: nowait postinstall skipifsilent; Check: InstalledVersionOK
Filename: "{app}\Octans.exe"; Flags: nowait skipifnotsilent; Check: InstalledVersionOK

[Code]
const
  WM_CLOSE_MSG = $0010;

var
  HadStartupPreference, WasStartupEnabled: Boolean;
  VersionChecked, VersionMatched: Boolean;

function InstalledVersionOK(): Boolean;
var
  Actual, Reason: String;
begin
  if not VersionChecked then
  begin
    VersionChecked := True;
    if not GetVersionNumbersString(ExpandConstant('{app}\Octans.exe'), Actual) then
      Actual := '未知';
    VersionMatched := Actual = '{#MyAppVersion}.0';
    if not VersionMatched then
    begin
      Reason := '安装未完成。主程序版本为 ' + Actual + '，应为 {#MyAppVersion}.0。请退出 Octans 后重新安装。';
      Log(Reason);
      SuppressibleMsgBox(Reason, mbError, MB_OK, IDOK);
      WizardForm.FinishedHeadingLabel.Caption := 'Octans 安装未完成';
      WizardForm.FinishedLabel.Caption := Reason;
    end;
  end;
  Result := VersionMatched;
end;

function GetCustomSetupExitCode(): Integer;
begin
  if InstalledVersionOK() then Result := 0 else Result := 1;
end;

function HasStartupPreference(): Boolean;
begin
  Result := GetIniInt('General', 'AutostartInitialized', 0, 0, 1,
                      ExpandConstant('{userappdata}\Octans\config.ini')) = 1;
end;

function StartupEnabled(): Boolean;
begin
  Result := RegValueExists(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Octans');
end;

procedure InitializeWizard();
begin
  { A user can change this in Octans after the previous installation. }
  HadStartupPreference := HasStartupPreference();
  WasStartupEnabled := StartupEnabled();
  if HadStartupPreference then
  begin
    if WasStartupEnabled then WizardSelectTasks('autostart')
    else WizardSelectTasks('!autostart');
  end;
end;

function ShouldAutostart(): Boolean;
begin
  if WizardSilent() and HadStartupPreference then Result := WasStartupEnabled
  else Result := WizardIsTaskSelected('autostart');
end;

procedure CloseRunningOctans();
var
  Hwnd: HWND;
  WaitLoop: Integer;
  ResultCode: Integer;
begin
  Hwnd := FindWindowByClassName('OctansAppCtrlWnd');
  if Hwnd <> 0 then
    PostMessage(Hwnd, WM_CLOSE_MSG, 0, 0);

  if (Hwnd <> 0) or CheckForMutexes('Local\OctansBatteryTraySingleInstance') then
  begin
    for WaitLoop := 1 to 30 do
    begin
      Sleep(100);
      if (FindWindowByClassName('OctansAppCtrlWnd') = 0) and
         (not CheckForMutexes('Local\OctansBatteryTraySingleInstance')) then
        Break;
      if WaitLoop = 10 then
      begin
        Hwnd := FindWindowByClassName('OctansAppCtrlWnd');
        if Hwnd <> 0 then
          PostMessage(Hwnd, WM_CLOSE_MSG, 0, 0);
      end;
    end;

    { Fallback: if a background HID poll delays graceful shutdown, force-close the old process }
    if (FindWindowByClassName('OctansAppCtrlWnd') <> 0) or
       CheckForMutexes('Local\OctansBatteryTraySingleInstance') then
    begin
      Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM Octans.exe /T', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
      for WaitLoop := 1 to 20 do
      begin
        Sleep(100);
        if (FindWindowByClassName('OctansAppCtrlWnd') = 0) and
           (not CheckForMutexes('Local\OctansBatteryTraySingleInstance')) then
          Break;
      end;
    end;
  end;
end;

function InitializeSetup(): Boolean;
begin
  CloseRunningOctans();
  Result := True;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseRunningOctans();
  Result := '';
end;

function InitializeUninstall(): Boolean;
begin
  CloseRunningOctans();
  Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
  begin
    RegDeleteValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Octans');
  end;
end;
