#!/usr/bin/env bash
# Singer Loop — crea el instalador .pkg de macOS (a partir del VST3 ya compilado).
#
# Uso:   build_pkg.sh "<ruta a 'Singer Loop.vst3'>" <versión> <carpeta de salida>
#
# Sin variables de entorno, el instalador sale SIN firmar (el plugin lleva firma "ad-hoc", suficiente para
# que funcione en Apple Silicon; macOS avisará de "desarrollador no identificado" al abrir el .pkg).
# Para firmar y notarizar (Apple Developer Program), define:
#   MACOS_APP_IDENTITY        "Developer ID Application: Tu Nombre (TEAMID)"   -> firma el plugin
#   MACOS_INSTALLER_IDENTITY  "Developer ID Installer: Tu Nombre (TEAMID)"     -> firma el .pkg
#   APPLE_ID, APPLE_TEAM_ID, APPLE_APP_PASSWORD                                 -> notariza y grapa el .pkg
set -euo pipefail

if [ "$#" -ne 3 ]; then
    echo "Uso: $0 \"<ruta a 'Singer Loop.vst3'>\" <versión> <carpeta de salida>" >&2
    exit 2
fi
BUNDLE_SRC="$1"
VERSION="$2"
OUT_DIR="$3"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUNDLE_NAME="Singer Loop.vst3"
PKG_ID="com.blackpanda.singerloop.vst3"
FINAL="$OUT_DIR/SingerLoop-$VERSION-macOS.pkg"

[ -d "$BUNDLE_SRC" ] || { echo "No existe $BUNDLE_SRC" >&2; exit 1; }
mkdir -p "$OUT_DIR"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/root" "$WORK/res"

# ---- 1. copia del plugin y firma
ditto "$BUNDLE_SRC" "$WORK/root/$BUNDLE_NAME"
BUNDLE="$WORK/root/$BUNDLE_NAME"

if [ -n "${MACOS_APP_IDENTITY:-}" ]; then
    echo "==> Firmando el plugin con: $MACOS_APP_IDENTITY"
    codesign --force --deep --options runtime --timestamp --sign "$MACOS_APP_IDENTITY" "$BUNDLE"
else
    echo "==> Firma ad-hoc del plugin (sin certificado de desarrollador)"
    codesign --force --deep --sign - "$BUNDLE"
fi
codesign --verify --deep --strict --verbose=2 "$BUNDLE"

BIN="$BUNDLE/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$BUNDLE/Contents/Info.plist")"
echo "==> Arquitecturas del binario: $(lipo -archs "$BIN")"

# ---- 2. paquete de componente (no reubicable: siempre va a /Library/Audio/Plug-Ins/VST3 aunque haya otra copia por el disco)
cat > "$WORK/component.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
    <dict>
        <key>BundleHasStrictIdentifier</key>
        <true/>
        <key>BundleIsRelocatable</key>
        <false/>
        <key>BundleIsVersionChecked</key>
        <false/>
        <key>BundleOverwriteAction</key>
        <string>upgrade</string>
        <key>RootRelativeBundlePath</key>
        <string>$BUNDLE_NAME</string>
    </dict>
</array>
</plist>
PLIST
plutil -lint "$WORK/component.plist"

pkgbuild --root "$WORK/root" \
         --component-plist "$WORK/component.plist" \
         --identifier "$PKG_ID" \
         --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/VST3" \
         "$WORK/SingerLoop-component.pkg"

# ---- 3. pantallas del instalador (la licencia se genera desde LICENSE_ES.txt, que es la única fuente)
cp "$HERE/resources/welcome.html" "$HERE/resources/conclusion.html" "$WORK/res/"
python3 - "$HERE/../LICENSE_ES.txt" "$WORK/res/license.html" <<'PY'
import html, sys
text = open(sys.argv[1], encoding="utf-8-sig").read()
page = ('<!DOCTYPE html><html lang="es"><head><meta charset="utf-8">'
        '<style>body{font-family:-apple-system,Helvetica,Arial,sans-serif;font-size:13px;line-height:1.45;white-space:pre-wrap}</style>'
        '</head><body>' + html.escape(text) + '</body></html>')
open(sys.argv[2], "w", encoding="utf-8").write(page)
PY
sed "s/@VERSION@/$VERSION/g" "$HERE/distribution.xml" > "$WORK/distribution.xml"

# ---- 4. instalador final
PB_ARGS=(--distribution "$WORK/distribution.xml" --resources "$WORK/res" --package-path "$WORK")
if [ -n "${MACOS_INSTALLER_IDENTITY:-}" ]; then
    echo "==> Firmando el instalador con: $MACOS_INSTALLER_IDENTITY"
    PB_ARGS+=(--sign "$MACOS_INSTALLER_IDENTITY" --timestamp)
else
    echo "==> Instalador sin firmar"
fi
rm -f "$FINAL"
productbuild "${PB_ARGS[@]}" "$FINAL"

# ---- 5. notarización (opcional)
if [ -n "${MACOS_INSTALLER_IDENTITY:-}" ] && [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
    echo "==> Notarizando (puede tardar unos minutos)..."
    xcrun notarytool submit "$FINAL" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD" --wait
    xcrun stapler staple "$FINAL"
    xcrun stapler validate "$FINAL"
fi

echo "==> Listo: $FINAL"
pkgutil --check-signature "$FINAL" || true
