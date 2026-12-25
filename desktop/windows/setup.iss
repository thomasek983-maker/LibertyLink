[Setup]
AppId=LibertyLinkDevelopment
AppName=LibertyLink
AppVersion=0.4.0
DefaultDirName={localappdata}\LibertyLink
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\dist-windows
OutputBaseFilename=LibertyLink-Setup
Compression=lzma2
SolidCompression=yes
UninstallDisplayIcon={app}\LibertyLink.exe
[Files]
Source: "..\..\dist-windows\portable\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{autoprograms}\LibertyLink"; Filename: "{app}\LibertyLink.exe"
[Run]
Filename: "{app}\LibertyLink.exe"; Description: "Open LibertyLink"; Flags: nowait postinstall skipifsilent
