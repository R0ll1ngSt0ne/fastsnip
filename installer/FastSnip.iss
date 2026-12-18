; FastSnip Windows x64 Installer Script (Inno Setup 6)
; Build via: ISCC.exe /DAppVersion=1.3.0 /DBuildDir=..\build /DOutputDir=..\dist installer\FastSnip.iss

#ifndef AppVersion
  #define AppVersion "2.0.0"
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
#define AppShellExtDll "FastSnipShellExt.dll"
#define AppPdfiumDll "pdfium.dll"
#define AppPdfiumLicense "PDFIUM_LICENSE.txt"
#define ThumbClsid "{{7A4E9C21-3B8D-4F62-9E15-2C8A6D4F1B30}"
#define ThumbShellExKey "{{e357fccd-a995-4576-b01f-234630154e96}"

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
Name: "viewer"; Description: "Register {#AppName} as a Windows Image Viewer (PNG, JPG, GIF, WebP, BMP, TIFF, ICO)"; GroupDescription: "File associations:"
Name: "pdfreader"; Description: "Register {#AppName} as a Windows PDF Reader (.pdf)"; GroupDescription: "File associations:"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BuildDir}\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BuildDir}\{#AppShellExtDll}"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "{#BuildDir}\{#AppPdfiumDll}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BuildDir}\{#AppPdfiumLicense}"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; Startup registration (synced with SettingsWindow & AppConfig)
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "FastSnip"; ValueData: """{app}\{#AppExeName}"""; Flags: uninsdeletevalue; Tasks: autostart

; Per-user .fsnip layered file association & Windows Explorer thumbnail handler (HKCU\Software\Classes requires zero admin privileges!)
Root: HKCU; Subkey: "Software\Classes\.fsnip"; ValueType: string; ValueName: ""; ValueData: "FastSnip.Document"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\.fsnip"; ValueType: string; ValueName: "PerceivedType"; ValueData: "image"; Flags: uninsdeletevalue; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\.fsnip"; ValueType: string; ValueName: "Content Type"; ValueData: "image/x-fastsnip"; Flags: uninsdeletevalue; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\.fsnip\ShellEx\{#ThumbShellExKey}"; ValueType: string; ValueName: ""; ValueData: "{#ThumbClsid}"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document"; ValueType: string; ValueName: ""; ValueData: "FastSnip Layered Capture"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",-104"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\FastSnip.Document\ShellEx\{#ThumbShellExKey}"; ValueType: string; ValueName: ""; ValueData: "{#ThumbClsid}"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\CLSID\{#ThumbClsid}"; ValueType: string; ValueName: ""; ValueData: "FastSnip Thumbnail Provider"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\CLSID\{#ThumbClsid}"; ValueType: dword; ValueName: "DisableProcessIsolation"; ValueData: "1"; Flags: uninsdeletevalue; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\CLSID\{#ThumbClsid}\InprocServer32"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppShellExtDll}"; Flags: uninsdeletekey; Tasks: associate
Root: HKCU; Subkey: "Software\Classes\CLSID\{#ThumbClsid}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"; Flags: uninsdeletekey; Tasks: associate

; Per-user Windows Image Viewer capabilities & Open With registration (HKCU, zero admin required)
Root: HKCU; Subkey: "Software\Classes\FastSnip.Image"; ValueType: string; ValueName: ""; ValueData: "FastSnip Image"; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\FastSnip.Image\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",-102"; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\FastSnip.Image\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "FastSnip"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\FastSnip.Image\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "FastSnip"; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",-101"; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".png"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".jpg"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".jpeg"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".jfif"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".bmp"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".gif"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".webp"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".tif"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".tiff"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".ico"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".fsnip"; ValueData: ""; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "FastSnip"; Flags: uninsdeletekey; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "Ultra-fast native Windows image viewer, screen capture tool, and layered annotation editor"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".png"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jpg"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jpeg"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jfif"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".bmp"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".gif"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".webp"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".tif"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".tiff"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".ico"; ValueData: "FastSnip.Image"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".fsnip"; ValueData: "FastSnip.Document"; Flags: uninsdeletevalue; Tasks: viewer
Root: HKCU; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "FastSnip"; ValueData: "Software\FastSnip\Capabilities"; Flags: uninsdeletevalue; Tasks: viewer

; Per-user Windows PDF Reader capabilities & Open With registration (HKCU, zero admin required)
Root: HKCU; Subkey: "Software\Classes\FastSnip.Pdf"; ValueType: string; ValueName: ""; ValueData: "FastSnip PDF Document"; Flags: uninsdeletekey; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\FastSnip.Pdf\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",-103"; Flags: uninsdeletekey; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\FastSnip.Pdf\shell"; ValueType: string; ValueName: ""; ValueData: "open"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\FastSnip.Pdf\shell\open"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "FastSnip"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\FastSnip.Pdf\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Flags: uninsdeletekey; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "FastSnip"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"",-101"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\shell"; ValueType: string; ValueName: ""; ValueData: "open"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".pdf"; ValueData: ""; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\Classes\.pdf\OpenWithProgids"; ValueType: string; ValueName: "FastSnip.Pdf"; ValueData: ""; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\FastSnip\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "FastSnip"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\FastSnip\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "Ultra-fast native Windows PDF reader, image viewer, screen capture tool, and layered annotation editor"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\FastSnip\Capabilities\FileAssociations"; ValueType: string; ValueName: ".pdf"; ValueData: "FastSnip.Pdf"; Flags: uninsdeletevalue; Tasks: pdfreader
Root: HKCU; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "FastSnip"; ValueData: "Software\FastSnip\Capabilities"; Flags: uninsdeletevalue; Tasks: pdfreader

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName} in system tray now"; Flags: nowait postinstall skipifsilent
