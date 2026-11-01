; PARTIKL - Windows installer (Inno Setup 6)
; Built by CI:  iscc /DAppVersion=1.0.0 packaging\windows\PARTIKL.iss
; Installs the VST3 into the standard shared folder every host scans:  C:\Program Files\Common Files\VST3

#ifndef AppVersion
  #define AppVersion "dev"
#endif

[Setup]
AppId={{6B1C2E5A-3F4D-4C8E-9A71-2D5F8B0C4E19}
AppName=PARTIKL
AppVersion={#AppVersion}
AppVerName=PARTIKL {#AppVersion}
AppPublisher=Soundkiller
AppCopyright=Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
VersionInfoCopyright=Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
; license agreement page (must be accepted to install)
LicenseFile=..\..\docs\EULA.txt
; the uninstaller lives here, NOT in the VST3 folder (hosts would scan it)
DefaultDirName={commonpf64}\Soundkiller\PARTIKL
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
OutputDir=..\..\dist
OutputBaseFilename=PARTIKL-{#AppVersion}-Windows-Setup
UninstallDisplayName=PARTIKL (VST3)
CloseApplications=yes
; we deliberately create the preset folders in the installing user's Documents
UsedUserAreasWarning=no

[Files]
; the .vst3 is a folder (bundle) on Windows too - copy all of it
Source: "..\..\build\PARTIKL_artefacts\Release\VST3\PARTIKL.vst3\*"; DestDir: "{commoncf64}\VST3\PARTIKL.vst3"; \
    Flags: ignoreversion recursesubdirs createallsubdirs

; factory presets: a shared copy (the plugin restores missing ones from here) + the user's Documents
Source: "..\presets\factory\*.partikl"; DestDir: "{commonappdata}\Soundkiller\PARTIKL\Factory Presets"; \
    Flags: ignoreversion skipifsourcedoesntexist
Source: "..\presets\factory\*.partikl"; DestDir: "{userdocs}\Soundkiller\PARTIKL\Presets\Factory"; \
    Flags: ignoreversion skipifsourcedoesntexist uninsneveruninstall

; license, credits and read-me next to the uninstaller (Program Files\Soundkiller\PARTIKL)
Source: "..\..\docs\EULA.txt";                DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\THIRD_PARTY_NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\OFL-Poppins.txt";         DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\READ ME.txt";             DestDir: "{app}"; Flags: ignoreversion isreadme

[Dirs]
; preset folders in Documents - kept on uninstall so nobody loses their presets
Name: "{userdocs}\Soundkiller\PARTIKL\Presets\Factory"; Flags: uninsneveruninstall
Name: "{userdocs}\Soundkiller\PARTIKL\Presets\User";    Flags: uninsneveruninstall

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\PARTIKL.vst3"

[Messages]
FinishedLabel=PARTIKL has been installed to [name/ver]%n%nCommon Files\VST3.%n%nPresets live in Documents\Soundkiller\PARTIKL\Presets.%n%nOpen your DAW and rescan plugins to use it.
