; Inno Setup Script for C Launcher (MinecraftXtra) Windows Installer (.exe)
#ifndef AppSourceDir
  #define AppSourceDir "..\..\build\dist\C Launcher"
#endif
#ifndef OutDir
  #define OutDir "..\..\build\dist"
#endif

[Setup]
AppName=C Launcher
AppVersion=1.0.0
AppPublisher=Pon Studios!
DefaultDirName={autopf}\C Launcher
DefaultGroupName=C Launcher
OutputDir={#OutDir}
OutputBaseFilename=C_Launcher-Setup-Windows-x64
SetupIconFile=..\assets\C_Launcher.ico
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#AppSourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\C Launcher"; Filename: "{app}\C Launcher.exe"
Name: "{autodesktop}\C Launcher"; Filename: "{app}\C Launcher.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\C Launcher.exe"; Description: "{cm:LaunchProgram,C Launcher}"; Flags: nowait postinstall skipifsilent
