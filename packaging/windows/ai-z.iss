#define AppName "ai-z"
#define AppDisplayName "AI-Z"
#define AppPublisher "ai-z"
#define AppURL "https://www.ai-z.org/"
#define AppExeName "ai-z.exe"

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif

#ifndef SourceDir
  #define SourceDir "."
#endif

#ifndef OutputDir
  #define OutputDir "."
#endif

#ifndef OutputBaseFilename
  #define OutputBaseFilename "ai-z-setup"
#endif

#ifndef IconFile
  #define IconFile ""
#endif

[Setup]
AppId={{9A4E9F4C-CC9A-4B58-B7C6-87CE1A0A8D7C}
AppName={#AppDisplayName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ChangesEnvironment=yes
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}
#if IconFile != ""
SetupIconFile={#IconFile}
#endif
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop icon"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#SourceDir}\\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppDisplayName}"; Filename: "{app}\gui\Aiz.Gui.exe"; Check: IsWindows11
Name: "{autodesktop}\{#AppDisplayName}"; Filename: "{app}\gui\Aiz.Gui.exe"; Tasks: desktopicon; Check: IsWindows11
Name: "{autoprograms}\{#AppDisplayName}"; Filename: "{app}\{#AppExeName}"; Parameters: "dmon"; Check: not IsWindows11
Name: "{autodesktop}\{#AppDisplayName}"; Filename: "{app}\{#AppExeName}"; Parameters: "dmon"; Tasks: desktopicon; Check: not IsWindows11

[Run]
Filename: "{app}\gui\Aiz.Gui.exe"; Description: "Run {#AppDisplayName}"; Flags: nowait postinstall skipifsilent; Check: IsWindows11
Filename: "{app}\{#AppExeName}"; Parameters: "dmon"; Description: "Run the {#AppDisplayName} GPU monitor"; Flags: nowait postinstall skipifsilent; Check: not IsWindows11

[Code]
// Manage only the user PATH entry that this installer added.
const
  EnvKey = 'Environment';
  InstallState = 'Software\AI-Z\Installer';

function IsWindows11: Boolean;
var
  Version: TWindowsVersion;
begin
  GetWindowsVersionEx(Version);
  Result := Version.Build >= 22000;
end;

function SameDirectory(const A, B: String): Boolean;
begin
  Result := CompareText(RemoveBackslashUnlessRoot(RemoveQuotes(Trim(A))),
                        RemoveBackslashUnlessRoot(RemoveQuotes(Trim(B)))) = 0;
end;

function UpdateUserPath(const Directory: String; AddEntry: Boolean): Boolean;
var
  Path, Part, Updated: String;
  Start, Stop: Integer;
  Found, First: Boolean;
begin
  RegQueryStringValue(HKCU, EnvKey, 'Path', Path);
  Start := 1;
  Found := False;
  First := True;
  Updated := '';
  repeat
    Stop := Start;
    while (Stop <= Length(Path)) and (Path[Stop] <> ';') do
      Stop := Stop + 1;
    Part := Copy(Path, Start, Stop - Start);
    if SameDirectory(Part, Directory) then
      Found := True
    else begin
      if not First then Updated := Updated + ';';
      First := False;
      Updated := Updated + Part;
    end;
    Start := Stop + 1;
  until Stop > Length(Path);
  Result := False;
  if AddEntry and (not Found) then begin
    if (Path <> '') and (Copy(Path, Length(Path), 1) <> ';') then Path := Path + ';';
    Result := RegWriteExpandStringValue(HKCU, EnvKey, 'Path', Path + Directory);
  end else if (not AddEntry) and Found then
    Result := RegWriteExpandStringValue(HKCU, EnvKey, 'Path', Updated);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Directory, Previous: String;
begin
  if CurStep <> ssPostInstall then Exit;
  Directory := ExpandConstant('{app}');
  if RegQueryStringValue(HKCU, InstallState, 'PathEntry', Previous) and
     (not SameDirectory(Previous, Directory)) then begin
    UpdateUserPath(Previous, False);
    RegDeleteValue(HKCU, InstallState, 'PathEntry');
  end;
  if UpdateUserPath(Directory, True) then
    RegWriteStringValue(HKCU, InstallState, 'PathEntry', Directory);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Directory: String;
begin
  if (CurUninstallStep = usPostUninstall) and
     RegQueryStringValue(HKCU, InstallState, 'PathEntry', Directory) then begin
    UpdateUserPath(Directory, False);
    RegDeleteValue(HKCU, InstallState, 'PathEntry');
    RegDeleteKeyIfEmpty(HKCU, InstallState);
  end;
end;
