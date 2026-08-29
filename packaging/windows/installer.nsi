; QuantumChess Windows installer.
;
; Expects the CI workflow to have copied QuantumChess.exe, the assets/
; folder, README.md, and LICENSE into this same directory (packaging/windows)
; before invoking makensis — every `File` command below is relative to here.

!include "MUI2.nsh"

Name "QuantumChess"
OutFile "QuantumChess-Setup.exe"
InstallDir "$PROGRAMFILES64\QuantumChess"
InstallDirRegKey HKCU "Software\QuantumChess" "Install_Dir"
RequestExecutionLevel admin

!define MUI_ABORTWARNING
!define MUI_ICON "icon.ico"
!define MUI_UNICON "icon.ico"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "QuantumChess (required)" SecMain
    SectionIn RO
    SetOutPath "$INSTDIR"

    File "QuantumChess.exe"
    File /r "assets"
    File "README.md"
    File "LICENSE"

    WriteRegStr HKCU "Software\QuantumChess" "Install_Dir" "$INSTDIR"
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    ; So Add/Remove Programs shows the app icon instead of a generic one.
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuantumChess" "DisplayIcon" "$INSTDIR\QuantumChess.exe"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuantumChess" "DisplayName" "QuantumChess"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuantumChess" "UninstallString" "$INSTDIR\Uninstall.exe"

    CreateDirectory "$SMPROGRAMS\QuantumChess"
    CreateShortcut "$SMPROGRAMS\QuantumChess\QuantumChess.lnk" "$INSTDIR\QuantumChess.exe"
    CreateShortcut "$SMPROGRAMS\QuantumChess\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Desktop shortcut" SecDesktop
    CreateShortcut "$DESKTOP\QuantumChess.lnk" "$INSTDIR\QuantumChess.exe"
SectionEnd

Section "Uninstall"
    Delete "$INSTDIR\QuantumChess.exe"
    RMDir /r "$INSTDIR\assets"
    Delete "$INSTDIR\README.md"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"

    Delete "$SMPROGRAMS\QuantumChess\QuantumChess.lnk"
    Delete "$SMPROGRAMS\QuantumChess\Uninstall.lnk"
    RMDir "$SMPROGRAMS\QuantumChess"
    Delete "$DESKTOP\QuantumChess.lnk"

    DeleteRegKey HKCU "Software\QuantumChess"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuantumChess"
SectionEnd
