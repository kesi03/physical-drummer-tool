; Physical Drummer installer (Inno Setup)
; Build: ISCC.exe /DMyAppVersion=1.0.0 /DStageDir=<build\dist> packaging\windows\physical-drummer.iss

#ifndef MyAppVersion
  #define MyAppVersion "1.0.0"
#endif
#ifndef StageDir
  #define StageDir "build\dist"
#endif

[Setup]
AppId={{8E7B1F2A-4C5D-4E6F-9A0B-1C2D3E4F5A60}
AppName=Physical Drummer
AppVersion={#MyAppVersion}
AppPublisher=Kester Simm
DefaultDirName={autopf}\Physical Drummer
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=PhysicalDrummer-{#MyAppVersion}-win64-setup
Compression=lzma
SolidCompression=yes
WizardStyle=modern

[Files]
; CLAP: single file into the system CLAP folder
Source: "{#StageDir}\PhysicalDrummer.clap"; DestDir: "{commoncf}\CLAP"; Flags: ignoreversion
; VST3: bundle directory into the system VST3 folder
Source: "{#StageDir}\PhysicalDrummer.vst3\*"; DestDir: "{commoncf}\VST3\PhysicalDrummer.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
; bundles are removed with their files; clean any empty leftovers
Type: dirifempty; Name: "{commoncf}\CLAP"
Type: dirifempty; Name: "{commoncf}\VST3"
