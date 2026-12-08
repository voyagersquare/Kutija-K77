; Kutija K-77 — Official Windows 11 (x64) Installer Script (Inno Setup 6)

#ifndef MyAppVersion
  #define MyAppVersion "1.9.0"
#endif

#define MyAppName      "Kutija K-77"
#define MyAppPublisher "VoyagerSquare"
#define MyAppURL       "https://github.com/voyagersquare/Kutija-K77"
#define MyAppExeName   "KutijaK77.exe"

[Setup]
AppId={{77B2C5D8-1999-4A77-9A11-6B7574696A61}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
AllowNoIcons=yes
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir=..\dist
OutputBaseFilename=KutijaK77-Setup-v{#MyAppVersion}
SetupIconFile=..\assets\ui\app_icon.ico
UninstallDisplayIcon={app}\app_icon.ico
UninstallDisplayName={#MyAppName} Digital Phrase Sampler
WizardStyle=modern
WizardImageFile=wizard_side.bmp
WizardSmallImageFile=wizard_small.bmp
WizardImageStretch=no
Compression=lzma2/ultra64
SolidCompression=yes
ChangesAssociations=yes
CloseApplications=yes
RestartApplications=no
VersionInfoVersion={#MyAppVersion}.0
VersionInfoCompany={#MyAppPublisher}
VersionInfoProductName={#MyAppName}
VersionInfoDescription={#MyAppName} Windows 11 Installer

[Languages]
Name: "croatian"; MessagesFile: "compiler:Languages\Croatian.isl"
Name: "english";  MessagesFile: "compiler:Default.isl"

[CustomMessages]
croatian.CreateDesktopIcon=Stvori ikonu na radnoj površini (Desktop)
english.CreateDesktopIcon=Create a &desktop icon
croatian.AssocSmartMedia=Poveži .k77card datoteke (Virtual SmartMedia kartice) s programom Kutija K-77
english.AssocSmartMedia=Associate .k77card files (Virtual SmartMedia Cards) with Kutija K-77
croatian.LaunchApp=Pokreni {#MyAppName}
english.LaunchApp=Launch {#MyAppName}

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "fileassoc";   Description: "{cm:AssocSmartMedia}";   GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\dist\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\assets\ui\app_icon.ico"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\docs\SPECIFICATION.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\app_icon.ico"; Comment: "Kutija K-77 Digital Phrase Sampler"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"; IconFilename: "{app}\app_icon.ico"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\app_icon.ico"; Comment: "Kutija K-77 Digital Phrase Sampler"; Tasks: desktopicon

[Registry]
; Windows 11 file association for .k77card Virtual SmartMedia Card bundles (works for both Admin & Per-User installs)
Root: HKA; Subkey: "Software\Classes\.k77card"; ValueType: string; ValueName: ""; ValueData: "KutijaK77.SmartMediaCard"; Flags: uninsdeletevalue; Tasks: fileassoc
Root: HKA; Subkey: "Software\Classes\KutijaK77.SmartMediaCard"; ValueType: string; ValueName: ""; ValueData: "Kutija K-77 SmartMedia Card"; Flags: uninsdeletekey; Tasks: fileassoc
Root: HKA; Subkey: "Software\Classes\KutijaK77.SmartMediaCard\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\app_icon.ico,0"; Tasks: fileassoc
Root: HKA; Subkey: "Software\Classes\KutijaK77.SmartMediaCard\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""; Tasks: fileassoc

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchApp}"; Flags: nowait postinstall skipifsilent
