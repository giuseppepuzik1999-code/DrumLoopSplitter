[Setup]
AppId={{6B0E3C55-7E0B-4B69-9C0E-D51C0A5E7D11}
AppName=Drum Loop Splitter
AppVersion={#AppVersion}
AppPublisher=DrumLoopSplitter
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallFilesDir={commonappdata}\Drum Loop Splitter
OutputDir=..\dist
OutputBaseFilename=DrumLoopSplitter-Setup
Compression=lzma2
SolidCompression=yes
CloseApplications=yes

[Files]
Source: "..\pack\Drum Loop Splitter.vst3\*"; DestDir: "{commoncf64}\VST3\Drum Loop Splitter.vst3"; Flags: recursesubdirs ignoreversion
