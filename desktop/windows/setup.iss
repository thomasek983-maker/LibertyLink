#if FileExists(SourcePath + "..\..\dist-windows\portable\LibertyLink-LAN-Bridge.txt") && FileExists(SourcePath + "..\..\dist-windows\portable\LibertyLink-Dashboard.exe")
  #define IntegratedDashboard
#endif
#ifndef LibertyLinkAppVersion
  #define LibertyLinkAppVersion "0.5.0"
#endif
[Setup]
AppId=LibertyLinkDevelopment
AppName=LibertyLink
AppVersion={#LibertyLinkAppVersion}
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
#ifdef IntegratedDashboard
Name: "{autoprograms}\LibertyLink"; Filename: "{app}\LibertyLink-Dashboard.exe"
Name: "{autoprograms}\LibertyLink (Classic)"; Filename: "{app}\LibertyLink.exe"
#else
Name: "{autoprograms}\LibertyLink"; Filename: "{app}\LibertyLink.exe"
#endif
[Run]
#ifdef IntegratedDashboard
Filename: "{app}\LibertyLink-Dashboard.exe"; Description: "Open LibertyLink"; Flags: nowait postinstall skipifsilent
#else
Filename: "{app}\LibertyLink.exe"; Description: "Open LibertyLink"; Flags: nowait postinstall skipifsilent
#endif
