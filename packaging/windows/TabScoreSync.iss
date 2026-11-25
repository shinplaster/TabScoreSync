; SPDX-License-Identifier: AGPL-3.0-or-later
; Copyright (C) 2026 Shin-plaster

; Inno Setup 6 script for the TabScoreSync Windows installer (unsigned).
; Do not run ISCC on this file by hand: build-installer.ps1 supplies the /D defines below, stages the
; documents and finds the compiler.
;
; Required defines:
;   AppVersion   x.y.z (the project() VERSION in the top-level CMakeLists.txt)
;   Vst3Dir      path of the built TabScoreSync.vst3 bundle directory
;   StandaloneExe path of the built TabScoreSync.exe
;   DocsDir      directory with the staged LICENSE.txt, THIRD_PARTY_NOTICES.txt and README.txt
;   OutputDir    directory that receives the installer


#if Ver < 0x06030000
  #error Inno Setup 6.3 or later is required
#endif

#ifndef AppVersion
  #error AppVersion is not defined (use packaging/windows/build-installer.ps1)
#endif
#ifndef Vst3Dir
  #error Vst3Dir is not defined
#endif
#ifndef StandaloneExe
  #error StandaloneExe is not defined
#endif
#ifndef DocsDir
  #error DocsDir is not defined
#endif
#ifndef OutputDir
  #error OutputDir is not defined
#endif

#define AppName "TabScoreSync"
#define AppPublisher "Shin-plaster"
#define AppUrl "https://github.com/shinplaster/TabScoreSync"

[Setup]
; NOTE: AppId identifies this product to Windows (uninstall entry, upgrades). It must NEVER change
; after the first release, or an upgrade would install next to the old version instead of over it.
; The leading "{{" is Inno's escape for a literal "{".
AppId={{4790A3C4-4826-4091-9AC7-B05FEC0496C7}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}
AppCopyright=Copyright (C) 2026 Shin-plaster
VersionInfoVersion={#AppVersion}.0
VersionInfoCompany={#AppPublisher}
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} Setup

; Install for all users into the standard locations (admin is required). The VST3 location is fixed
; ({commoncf64}\VST3), so the directory page is disabled: it would only move the standalone app.
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes
UninstallDisplayName={#AppName}

; Never close or restart other programs (a DAW with unsaved work must not be touched, silent installs
; included). A DAW that has the plug-in loaded keeps the file locked: the information page and the
; README tell the user to close it first.
CloseApplications=no
RestartApplications=no

; The licence is shown for information only (no "I accept" page): the AGPLv3 grants the rights to use
; the software without acceptance. LicenseFile would force an agreement.
; INFO_BEFORE.txt is a note to close the DAW, followed by the licence text.
InfoBeforeFile={#DocsDir}\INFO_BEFORE.txt

OutputDir={#OutputDir}
OutputBaseFilename={#AppName}-{#AppVersion}-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

; App icon (resources/icon/README.md). SetupIconFile is the icon of the Setup and the uninstaller exe; the
; Apps & Features entry shows the uninstaller's icon, which exists whichever components are installed.
; The small wizard image is given in the sizes of the image area at 100/125/150/200 % DPI with the default
; settings of Inno Setup 6.6 and later (Setup picks the closest one; older versions scale it). Relative
; paths are relative to this script's directory.
SetupIconFile=..\..\resources\icon\windows\TabScoreSync.ico
UninstallDisplayIcon={uninstallexe}
WizardSmallImageFile=..\..\resources\icon\windows\WizardSmallImage-58.bmp,..\..\resources\icon\windows\WizardSmallImage-77.bmp,..\..\resources\icon\windows\WizardSmallImage-97.bmp,..\..\resources\icon\windows\WizardSmallImage-124.bmp

; Phase 5c: add code signing here (SignTool= and SignedUninstaller=yes), with the tool defined by a
; /S switch of ISCC (see the -IsccArgs parameter of build-installer.ps1).

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Full installation"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in"; Types: full custom
Name: "standalone"; Description: "Standalone app"; Types: full custom
Name: "docs"; Description: "Documents (license, third-party notices, source code location)"; Types: full custom; Flags: fixed

[InstallDelete]
; Remove the previous bundle first so that files of an older version do not remain.
Type: filesandordirs; Name: "{commoncf64}\VST3\{#AppName}.vst3"; Components: vst3

[Files]
Source: "{#Vst3Dir}\*"; DestDir: "{commoncf64}\VST3\{#AppName}.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion; Components: vst3
Source: "{#StandaloneExe}"; DestDir: "{app}"; Flags: ignoreversion; Components: standalone
Source: "{#DocsDir}\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion; Components: docs
Source: "{#DocsDir}\THIRD_PARTY_NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion; Components: docs
Source: "{#DocsDir}\README.txt"; DestDir: "{app}"; Flags: ignoreversion; Components: docs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppName}.exe"; Components: standalone

[Run]
; Finish-page checkbox, off by default.
Filename: "{app}\README.txt"; Description: "View the README"; Flags: postinstall shellexec skipifsilent unchecked runasoriginaluser; Components: docs

[UninstallDelete]
; The bundle contains only files that the installer wrote, but make sure that nothing is left behind.
Type: filesandordirs; Name: "{commoncf64}\VST3\{#AppName}.vst3"; Components: vst3

[Code]
#include "InUseCheck.iss"

// [InstallDelete] removes the old VST3 bundle after this function has run, so a locked plug-in must be
// caught here, before anything is changed. Returning a message sends the user back to the previous page
// (a silent install fails with the message). Nothing is closed for the user.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if WizardIsComponentSelected('vst3') and
     IsFileInUse(ExpandConstant('{commoncf64}\VST3\{#AppName}.vst3\Contents\x86_64-win\{#AppName}.vst3')) then
    Result := '{#AppName} is in use by another application (probably your DAW). ' +
      'Close it, then click Back and Next to try again.';
end;
