; FastSnip Windows x64 Installer Script (Inno Setup 6)
; Build via: ISCC.exe /DAppVersion=1.3.0 /DBuildDir=..\build /DOutputDir=..\dist installer\FastSnip.iss

#ifndef AppVersion
  #define AppVersion "1.3.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\build"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

#define AppName "FastSnip"
#define AppPublisher "FastSnip Contributors"
#define AppURL "https://github.com/R0ll1ngSt0ne/fastsnip"
#define AppExeName "FastSnip.exe"

[Setup]
AppId={{8E92D6B4-5C41-4E53-B1F2-9D6E7A4C2B10}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}/issues
AppUpdatesURL={#AppURL}/releases
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
AllowNoIcons=yes
LicenseFile=..\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=FastSnip-Setup-{#AppVersion}-x64
SetupIconFile=..\assets\fastsnip.ico
UninstallDisplayIcon={app}\{#AppExeName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes
AppMutex=Local\FastSnipSingleInstanceMutex
CloseApplications=force
CloseApplicationsFilter={#AppExeName}
DisableProgramGroupPage=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Start {#AppName} automatically with Windows (recommended)"; GroupDescription: "Startup options:"
Name: "associate"; Description: "Associate .fsnip layered capture files with {#AppName} (current user, no admin required)"; GroupDescription: "File associations:"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BuildDir}\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; Startup registration (synced with SettingsWindow & AppConfig)
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "FastSnip"; ValueData: """{app}\{#AppExeName}"""; Flags: uninsdeletevalue; Tasks: autostart

; Per-user .fsnip layered file association (HKCU\Software\Classes requires zero admin privileges!)
Root: HKCU; Subkey: "Software\Classes\.fsnip"; ValueType: string; ValueName: ""; ValueData: "FastSnip.Document"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document"; ValueType: string; ValueName: ""; ValueData: "FastSnip Layered Capture"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",0"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Flags: uninsdeletekey; Tasks: associate

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName} in system tray now"; Flags: nowait postinstall skipifsilent
