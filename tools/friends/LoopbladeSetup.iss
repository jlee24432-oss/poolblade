; The setup for friends' test runs. Made by tools\make-friends.ps1, which passes Stage (the folder to install) and Out.
; It installs for the Windows user alone, so no admin rights are asked for. Uninstalling leaves songs and settings be.
#ifndef Stage
  #error Run tools\make-friends.ps1, which says where the files are
#endif
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

[Setup]
AppId={{5CE759E1-A329-4C1D-B8C0-F46445D90A14}
AppName=Loopblade
AppVersion={#AppVersion} test
AppVerName=Loopblade {#AppVersion} (test build)
AppPublisher=Loopblade
AppComments=A test build: free software under the GNU AGPL version 3, with its source.
DefaultDirName={localappdata}\Programs\Loopblade
DefaultGroupName=Loopblade
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
InfoBeforeFile={#Stage}\README-FIRST.txt
OutputDir={#Out}
OutputBaseFilename=LoopbladeSetup-{#AppVersion}-test
SetupIconFile={#SourcePath}..\..\Source\App\Loopblade.ico
UninstallDisplayIcon={app}\Loopblade.exe
UninstallDisplayName=Loopblade (test build)
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "A shortcut on the desktop"; Flags: unchecked

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\Loopblade"; Filename: "{app}\Loopblade.exe"
Name: "{autoprograms}\Loopblade - read me first"; Filename: "{app}\README-FIRST.txt"
Name: "{autodesktop}\Loopblade"; Filename: "{app}\Loopblade.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Loopblade.exe"; Description: "Start Loopblade"; Flags: nowait postinstall skipifsilent
