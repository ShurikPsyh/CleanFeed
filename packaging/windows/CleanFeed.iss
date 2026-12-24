; CleanFeed — Windows VST3 installer (Inno Setup 6)
; Build:  ISCC.exe /DAppVersion=4.0 /O<repo>\dist packaging\windows\CleanFeed.iss
#ifndef AppVersion
  #define AppVersion "4.0"
#endif

[Setup]
AppId={{B6C3E3B2-7A5D-4C0E-9F1A-6E0C7B9D2A11}
AppName=CleanFeed
AppVersion={#AppVersion}
AppVerName=CleanFeed {#AppVersion}
AppPublisher=Shorokhov Audio
AppCopyright=Shorokhov Audio
DefaultDirName={commonpf}\CleanFeed
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\dist
OutputBaseFilename=CleanFeed-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
InfoBeforeFile=README.txt
UninstallDisplayName=CleanFeed {#AppVersion}

[Files]
Source: "..\..\Build\CleanFeed_artefacts\Release\VST3\CleanFeed.vst3\*"; DestDir: "{commonpf}\Common Files\VST3\CleanFeed.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
