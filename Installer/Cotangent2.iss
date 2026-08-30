; Inno Setup script for Cotangent2.
;
; Not built directly - invoke via Installer\build-release.ps1, which passes the
; staged-build location and version in:
;
;   ISCC.exe /DAppVersion=1.2.3 /DNumericVersion=1.2.3 ^
;            /DStageDir=...\Build\Archive\Windows ^
;            /DOutputDir=...\Build\Installer  Cotangent2.iss

#ifndef AppVersion
  #define AppVersion "0.0.0-dev"
#endif
#ifndef NumericVersion
  #define NumericVersion "0.0.0"
#endif
#ifndef StageDir
  #error StageDir must be defined (path to the UAT-staged Windows build)
#endif
#ifndef OutputDir
  #define OutputDir "..\Build\Installer"
#endif

#define AppName      "Cotangent2"
#define AppPublisher "Gradientspace Corp."
#define AppURL       "https://www.cotangent.io"
#define AppExeName   "Cotangent2.exe"

[Setup]
; A stable AppId is what lets a new version upgrade in place instead of
; installing alongside the old one. Do not change it between releases.
AppId={{8E2C4D71-3B6A-4F19-9E5D-1C7A0B4E2F83}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}
VersionInfoVersion={#NumericVersion}
VersionInfoProductName={#AppName}
VersionInfoCompany={#AppPublisher}

DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=Cotangent2-Setup-{#AppVersion}
SetupIconFile=..\assets\cotan_app_icon2.ico
UninstallDisplayIcon={app}\{#AppExeName}
WizardStyle=modern

; The staged tree is mostly already-compressed .pak data; LZMA2/max still wins
; noticeably on the uncompressed engine DLLs. Solid keeps the total down further.
Compression=lzma2/max
SolidCompression=yes

; UE ships Win64 only here.
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

; Per-machine install when elevated, per-user otherwise - avoids a hard admin
; requirement for users who can't elevate.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Whole staged tree: Cotangent2.exe + Engine\ + Cotangent2\ (pak + config).
; Manifest_*.txt are UAT bookkeeping and are not needed at runtime.
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs; Excludes: "Manifest_*.txt"

[Icons]
Name: "{group}\{#AppName}";           Filename: "{app}\{#AppExeName}"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}";     Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; UE writes logs/config next to the exe at runtime; clear them so uninstall
; leaves no orphaned folder behind.
Type: filesandordirs; Name: "{app}\Cotangent2\Saved"
