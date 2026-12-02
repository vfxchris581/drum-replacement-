; Inno Setup script for Drum Replacer (built by .github/workflows/build.yml)
; Defines passed on the command line: AppVersion, SrcDir, OutDir

#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

[Setup]
AppId={{4E9B2C71-8A3D-4F6E-B5C2-7D1A9E3F6B24}
AppName=Drum Replacer
AppVersion={#AppVersion}
AppPublisher=vfxchris581
AppPublisherURL=https://github.com/vfxchris581/drum-replacement-
DefaultDirName={autopf}\Drum Replacer
DefaultGroupName=Drum Replacer
DisableProgramGroupPage=yes
OutputDir={#OutDir}
OutputBaseFilename=Drum-Replacer-{#AppVersion}-windows-setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
UninstallDisplayIcon={app}\Drum Replacer.exe
LicenseFile={#SrcDir}\LICENSE
PrivilegesRequired=admin

[Types]
Name: "full"; Description: "VST3 plugin and standalone application"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plugin (Common Files\VST3)"; Types: full custom
Name: "standalone"; Description: "Standalone application"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Components: standalone; Flags: unchecked

[Files]
Source: "{#SrcDir}\Drum Replacer.vst3\*"; DestDir: "{commoncf64}\VST3\Drum Replacer.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SrcDir}\Drum Replacer.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "{#SrcDir}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SrcDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SrcDir}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Drum Replacer"; Filename: "{app}\Drum Replacer.exe"; Components: standalone
Name: "{autodesktop}\Drum Replacer"; Filename: "{app}\Drum Replacer.exe"; Components: standalone; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Drum Replacer.vst3"

[Run]
Filename: "{app}\Drum Replacer.exe"; Description: "Launch Drum Replacer"; Components: standalone; Flags: nowait postinstall skipifsilent
