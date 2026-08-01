#ifndef SourceDir
  #error SourceDir must point to the deployed application directory
#endif
#ifndef OutputDir
  #error OutputDir must point to the release output directory
#endif
#ifndef AppVersion
  #define AppVersion "0.6.3"
#endif
#ifndef RepoRoot
  #error RepoRoot must point to the repository root
#endif

#define AppName "MIST Desktop"
#define AppPublisher "MIST"
#define AppExeName "MIST.exe"

[Setup]
AppId={{EB943644-9D9A-4EAF-BBCA-6206536D3C38}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\MIST Desktop
DefaultGroupName=MIST Desktop
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=MIST-Desktop-{#AppVersion}-Setup-x64
SetupIconFile={#RepoRoot}\src\client\mist.ico
UninstallDisplayIcon={app}\{#AppExeName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
SetupLogging=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimplified"; MessagesFile: "{#RepoRoot}\packaging\windows\languages\ChineseSimplified.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#RepoRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\MIST Desktop"; Filename: "{app}\{#AppExeName}"
Name: "{autoprograms}\MIST Lite"; Filename: "{app}\MIST-Lite.exe"
Name: "{autodesktop}\MIST Desktop"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""MIST Desktop P2P"""; Flags: runhidden
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""MIST Lite P2P"""; Flags: runhidden
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall add rule name=""MIST Desktop P2P"" dir=in action=allow program=""{app}\{#AppExeName}"" enable=yes profile=private protocol=TCP"; Flags: runhidden
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall add rule name=""MIST Lite P2P"" dir=in action=allow program=""{app}\MIST-Lite.exe"" enable=yes profile=private protocol=TCP"; Flags: runhidden
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""MIST Desktop P2P"""; Flags: runhidden; RunOnceId: "RemoveMistP2PFirewall"
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""MIST Lite P2P"""; Flags: runhidden; RunOnceId: "RemoveMistLiteP2PFirewall"
