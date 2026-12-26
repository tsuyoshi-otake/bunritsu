[Setup]
AppId=tsuyoshi-otake.bunritsu
AppName=文律
AppVersion={#ProductVersion}
VersionInfoVersion={#ProductVersion}.0
AppPublisher=tsuyoshi-otake
AppPublisherURL=https://github.com/tsuyoshi-otake/bunritsu
AppSupportURL=https://tsuyoshi-otake.github.io/bunritsu/
AppUpdatesURL=https://github.com/tsuyoshi-otake/bunritsu/releases
DefaultDirName={localappdata}\Programs\Bunritsu
DefaultGroupName=文律
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputBaseFilename=bunritsu-{#ProductVersion}-setup-x64
UninstallDisplayIcon={app}\bunritsu.exe
SetupIconFile=..\assets\bunritsu.ico
WizardStyle=modern
Compression=lzma2/fast
SolidCompression=yes
DisableProgramGroupPage=yes
CloseApplications=no
RestartApplications=no

[Languages]
Name: "ja"; MessagesFile: "compiler:Languages\Japanese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\out\bunritsu.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\out\assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Distribution}\THIRD-PARTY.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Crt}\msvcp140.dll"; DestDir: "{app}"
Source: "{#Crt}\msvcp140_1.dll"; DestDir: "{app}"
Source: "{#Crt}\vcruntime140.dll"; DestDir: "{app}"
Source: "{#Crt}\vcruntime140_1.dll"; DestDir: "{app}"

[Icons]
Name: "{userprograms}\文律"; Filename: "{app}\bunritsu.exe"; WorkingDir: "{app}"
Name: "{userdesktop}\文律"; Filename: "{app}\bunritsu.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\bunritsu.exe"; Description: "文律を起動"; Flags: postinstall nowait skipifsilent
