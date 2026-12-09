; Inno Setup script of the MDBridge Windows installer.
;
;   ISCC.exe /DAppVersion=0.1.0 /DSourceDir=<install tree> /DOutputDir=<dist> ^
;            /DOutputName=MDBridge-0.1.0-windows-x64-setup /DIconFile=<mdbridge.ico> packaging\windows\mdbridge.iss
;
; packaging\windows\build_windows.ps1 calls it with these values; <install tree> is what
; `cmake --install` wrote (bin\ with the programs, Qt and the MSVC runtime; licences beside it).
; Installs per user by default (no administrator rights needed); "Install for all users" is offered
; in the setup dialog. The Start-menu entry "MDBridge" starts bin\mdbridge-gui.exe, which opens a
; project file given as its argument ("Open with", a file dropped on the shortcut). No file type is
; registered, as in MDATK's installer: Windows associates by the last extension only, and claiming
; .toml would take every TOML file (docs/DIFFERENCES.md PKG-03). CI checks the entry and its target
; (.github/workflows/ci.yml, job windows; packaging/smoke_test.py --gui-exe).
; Since milestone 9 wave R "MDBridge" opens RNAdo, MDBridge's main window; since milestone 9 D15 it is
; the one launcher (docs/DIFFERENCES.md MW-02): the entries "RNAdo" (bin\rnado-gui.exe, milestone 7
; W3-A, MDATK 0.0.11's installer), its optional desktop shortcut and start after installing, and
; "MDBridge analysis window" (mdbridge-gui.exe --analysis, wave R) went. Installing over an older
; MDBridge removes them and rnado-gui.exe ([InstallDelete]; the desktop shortcut "RNAdo" only when it
; starts this installation's rnado-gui.exe, so MDATK's RNAdo shortcut stays: CurStepChanged).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #error SourceDir (the install tree of the build) must be given with /DSourceDir=...
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef OutputName
  #define OutputName "MDBridge-" + AppVersion + "-windows-x64-setup"
#endif

[Setup]
AppId={{5D17C581-B109-4915-BCF0-81DA7AEE87DA}
AppName=MDBridge
AppVersion={#AppVersion}
AppVerName=MDBridge {#AppVersion}
AppPublisher=MDBridge
AppPublisherURL=https://github.com/htchamblee/MDBridge
AppSupportURL=https://github.com/htchamblee/MDBridge/issues
AppComments=Analysis and visualisation of MD trajectories of RNA systems
AppCopyright=Copyright (c) 2026 the MDBridge author. All rights reserved.
DefaultDirName={autopf}\MDBridge
DefaultGroupName=MDBridge
DisableProgramGroupPage=yes
LicenseFile={#SourceDir}\LICENSE.txt
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
#ifdef IconFile
SetupIconFile={#IconFile}
#endif
UninstallDisplayIcon={app}\bin\mdbridge-gui.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ChangesEnvironment=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "addtopath"; Description: "Add the mdbridge command line program to PATH"; GroupDescription: "Command line:"; Flags: unchecked

[InstallDelete]
; what MDBridge before milestone 9 D15 installed (one launcher since)
Type: files; Name: "{app}\bin\rnado-gui.exe"
Type: files; Name: "{group}\RNAdo.lnk"
Type: files; Name: "{group}\MDBridge analysis window.lnk"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\MDBridge"; Filename: "{app}\bin\mdbridge-gui.exe"
Name: "{group}\MDBridge command prompt"; Filename: "{cmd}"; Parameters: "/k ""{app}\bin\mdbridge.exe"" --help"; \
    WorkingDir: "{%USERPROFILE}"
Name: "{group}\Licences"; Filename: "{app}\THIRD_PARTY_NOTICES.txt"
Name: "{group}\{cm:UninstallProgram,MDBridge}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MDBridge"; Filename: "{app}\bin\mdbridge-gui.exe"; Tasks: desktopicon

[Registry]
; per-user or all-users PATH entry, depending on the install mode
Root: HKCU; Subkey: "Environment"; ValueType: expandsz; ValueName: "Path"; ValueData: "{olddata};{app}\bin"; \
    Tasks: addtopath; Check: (not IsAdminInstallMode) and NeedsAddPath(ExpandConstant('{app}\bin'))
Root: HKLM; Subkey: "SYSTEM\CurrentControlSet\Control\Session Manager\Environment"; ValueType: expandsz; \
    ValueName: "Path"; ValueData: "{olddata};{app}\bin"; \
    Tasks: addtopath; Check: IsAdminInstallMode and NeedsAddPath(ExpandConstant('{app}\bin'))

[Run]
Filename: "{app}\bin\mdbridge-gui.exe"; Description: "{cm:LaunchProgram,MDBridge}"; Flags: nowait postinstall skipifsilent

[Code]
function EnvironmentKey(var Root: Integer): string;
begin
  if IsAdminInstallMode then begin
    Root := HKEY_LOCAL_MACHINE;
    Result := 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment';
  end else begin
    Root := HKEY_CURRENT_USER;
    Result := 'Environment';
  end;
end;

function NeedsAddPath(Dir: string): Boolean;
var
  Root: Integer;
  Key, Paths: string;
begin
  Key := EnvironmentKey(Root);
  if not RegQueryStringValue(Root, Key, 'Path', Paths) then begin
    Result := True;
    exit;
  end;
  Result := Pos(';' + Uppercase(Dir) + ';', ';' + Uppercase(Paths) + ';') = 0;
end;

procedure RemovePath(Dir: string);
var
  Root: Integer;
  Key, Paths: string;
  P: Integer;
begin
  Key := EnvironmentKey(Root);
  if not RegQueryStringValue(Root, Key, 'Path', Paths) then
    exit;
  P := Pos(';' + Uppercase(Dir), Uppercase(Paths));
  if P > 0 then begin
    Delete(Paths, P, Length(Dir) + 1);
    RegWriteExpandStringValue(Root, Key, 'Path', Paths);
  end;
end;

{ The target of a shortcut ('' when there is none or it cannot be read). }
function ShortcutTarget(Lnk: string): string;
var
  Shell, Link: Variant;
begin
  Result := '';
  if not FileExists(Lnk) then
    exit;
  try
    Shell := CreateOleObject('WScript.Shell');
    Link := Shell.CreateShortcut(Lnk);
    Result := Link.TargetPath;
  except
    Result := '';
  end;
end;

{ Installing over an MDBridge before milestone 9 D15: its optional desktop shortcut "RNAdo" (task
  rnadodesktopicon) goes, but only when it starts this installation's rnado-gui.exe (MDATK's installer
  makes a desktop shortcut of the same name). }
procedure CurStepChanged(CurStep: TSetupStep);
var
  Lnk: string;
begin
  if CurStep = ssInstall then begin
    Lnk := ExpandConstant('{autodesktop}\RNAdo.lnk');
    if CompareText(ShortcutTarget(Lnk), ExpandConstant('{app}\bin\rnado-gui.exe')) = 0 then
      DeleteFile(Lnk);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    RemovePath(ExpandConstant('{app}\bin'));
end;
