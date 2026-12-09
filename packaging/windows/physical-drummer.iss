; Physical Drummer installer (Inno Setup)
; Build: ISCC.exe /DMyAppVersion=<version> /DStageDir=<build\dist> /DRepoDir=<repo> packaging\windows\physical-drummer.iss
; (scripts/package.ps1 passes the CMake project version automatically.)

#ifndef MyAppVersion
  #define MyAppVersion "dev"
#endif
#ifndef StageDir
  #define StageDir "build\dist"
#endif
#ifndef RepoDir
  #define RepoDir "."
#endif

#define MyAppName "Physical Drummer"
#define MyAppPublisher "Kester Simm"

[Setup]
AppId={{8E7B1F2A-4C5D-4E6F-9A0B-1C2D3E4F5A60}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppCopyright=Copyright (C) 2026 Kester Simm. Apache-2.0.
DefaultDirName={autopf}\{#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=PhysicalDrummer-{#MyAppVersion}-win64-setup
Compression=lzma
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\PhysicalDrummer.clap

[Files]
;--- plugin formats (standard system locations) ---
; CLAP: single file into the system CLAP folder
Source: "{#StageDir}\PhysicalDrummer.clap"; DestDir: "{commoncf}\CLAP"; Flags: ignoreversion
; VST3: bundle directory into the system VST3 folder
Source: "{#StageDir}\PhysicalDrummer.vst3\*"; DestDir: "{commoncf}\VST3\PhysicalDrummer.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
;--- app payload (manual/presets/license) ---
Source: "{#RepoDir}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoDir}\NOTICE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoDir}\docs\FORMATS.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoDir}\presets\*.pd"; DestDir: "{app}\presets"; Flags: ignoreversion

[Icons]
Name: "{group}\Physical Drummer Manual"; Filename: "{app}\README.md"
Name: "{group}\Physical Drummer Presets"; Filename: "{app}\presets"

[UninstallDelete]
; bundles are removed with their files; clean any empty leftovers
Type: dirifempty; Name: "{commoncf}\CLAP"
Type: dirifempty; Name: "{commoncf}\VST3"
; presets folder contents are removed with the app; never touch user documents
