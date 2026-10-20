; Singer Loop — instalador de Windows (NSIS 3, Unicode)
;
; Se compila con:
;   makensis -DVERSION=1.0.0 -DSRC=<carpeta que contiene "Singer Loop.vst3"> -DOUT=<instalador.exe> SingerLoop.nsi
; (VERSION4 es opcional: la misma versión con 4 números, 1.0.0.0)
;
; Instala "Singer Loop.vst3" en la carpeta estándar de VST3 de Windows (C:\Program Files\Common Files\VST3),
; que es la que escanean Ableton Live, Reaper, Cubase, FL Studio, Bitwig, etc.

Unicode true
SetCompressor /SOLID lzma

!ifndef VERSION
  !define VERSION "1.0.0"
!endif
!ifndef VERSION4
  !define VERSION4 "${VERSION}.0"
!endif
!ifndef SRC
  !error "Falta -DSRC=<carpeta que contiene 'Singer Loop.vst3'>"
!endif
!ifndef OUT
  !define OUT "SingerLoop-${VERSION}-Windows-Setup.exe"
!endif

!define PRODUCT   "Singer Loop"
!define COMPANY   "Blackpanda"
!define BUNDLE    "Singer Loop.vst3"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\SingerLoopVST3"

!include "MUI2.nsh"
!include "x64.nsh"

Name "${PRODUCT} ${VERSION}"
OutFile "${OUT}"
BrandingText "${COMPANY} — ${PRODUCT} ${VERSION}"
RequestExecutionLevel admin
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "${VERSION4}"
VIAddVersionKey /LANG=1034 "ProductName" "${PRODUCT}"
VIAddVersionKey /LANG=1034 "CompanyName" "${COMPANY}"
VIAddVersionKey /LANG=1034 "FileDescription" "Instalador de ${PRODUCT} (VST3)"
VIAddVersionKey /LANG=1034 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1034 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1034 "LegalCopyright" "© ${COMPANY}"

; La carpeta de destino es fija (la que escanean los DAW), por eso no hay página de directorio.
InstallDir "$COMMONFILES64\VST3"

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Instalación de ${PRODUCT} ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "Este asistente instalará el plugin ${PRODUCT} (VST3, 64 bits) en la carpeta de plugins VST3 de Windows.$\r$\n$\r$\nCierra tu DAW antes de continuar.$\r$\n$\r$\nTras instalar, abre tu DAW y vuelve a escanear plugins si no aparece."
!define MUI_FINISHPAGE_TITLE "${PRODUCT} instalado"
!define MUI_FINISHPAGE_TEXT "El plugin se ha instalado en:$\r$\n$COMMONFILES64\VST3\${BUNDLE}$\r$\n$\r$\nAbre tu DAW y busca ${PRODUCT} entre los efectos de audio (VST3). Si no aparece, fuerza un nuevo escaneo de plugins."

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "..\LICENSE_ES.txt"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "Spanish"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "${PRODUCT} necesita Windows de 64 bits."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "${PRODUCT} (VST3)" SecMain
  SectionIn RO
  SetRegView 64

  ; Quita una versión anterior para no dejar archivos sueltos (si el DAW la tiene abierta, avisa).
  SetOutPath "$INSTDIR"
  RMDir /r "$INSTDIR\${BUNDLE}"
  File /r "${SRC}/${BUNDLE}"

  ; Desinstalador + entrada en "Aplicaciones instaladas"
  CreateDirectory "$PROGRAMFILES64\${COMPANY}\${PRODUCT}"
  WriteUninstaller "$PROGRAMFILES64\${COMPANY}\${PRODUCT}\Desinstalar.exe"

  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayName"     "${PRODUCT} (VST3)"
  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayVersion"  "${VERSION}"
  WriteRegStr   HKLM "${UNINSTKEY}" "Publisher"       "${COMPANY}"
  WriteRegStr   HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR\${BUNDLE}"
  WriteRegStr   HKLM "${UNINSTKEY}" "UninstallString" '"$PROGRAMFILES64\${COMPANY}\${PRODUCT}\Desinstalar.exe"'
  WriteRegStr   HKLM "${UNINSTKEY}" "QuietUninstallString" '"$PROGRAMFILES64\${COMPANY}\${PRODUCT}\Desinstalar.exe" /S'
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetRegView 64
  RMDir /r "$COMMONFILES64\VST3\${BUNDLE}"
  Delete "$INSTDIR\Desinstalar.exe"
  RMDir "$INSTDIR"
  RMDir "$PROGRAMFILES64\${COMPANY}"
  DeleteRegKey HKLM "${UNINSTKEY}"
SectionEnd
