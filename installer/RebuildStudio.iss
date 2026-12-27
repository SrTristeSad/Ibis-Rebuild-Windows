; SPDX-License-Identifier: GPL-3.0-only
#ifndef SourceDir
  #error SourceDir must point to the validated runtime
#endif
#ifndef OutputDir
  #error OutputDir must be specified
#endif
[Setup]
AppId=RebuildStudio
AppName=Rebuild Studio
AppVersion=0.1-dev
DefaultDirName={localappdata}\Programs\RebuildStudio
DefaultGroupName=Rebuild Studio
PrivilegesRequired=lowest
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
OutputDir={#OutputDir}
OutputBaseFilename=RebuildStudio-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\bin\rebuild-studio.exe
[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Tasks]
Name: "desktopicon"; Description: "Criar atalho na area de trabalho"; Flags: unchecked
[Icons]
Name: "{group}\Rebuild Studio"; Filename: "{app}\bin\rebuild-studio.exe"; WorkingDir: "{app}\bin"
Name: "{autodesktop}\Rebuild Studio"; Filename: "{app}\bin\rebuild-studio.exe"; WorkingDir: "{app}\bin"; Tasks: desktopicon
[Run]
Filename: "{app}\bin\rebuild-studio.exe"; Description: "Abrir Rebuild Studio"; Flags: nowait postinstall skipifsilent
