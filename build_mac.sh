#!/bin/bash
# Compila Singer Loop para macOS (binario universal: Apple Silicon + Intel, macOS 11 o posterior), pasa las pruebas
# y crea el instalador dist/SingerLoop-<versión>-macOS.pkg con el VST3, el AU, el CLAP y el manual.
#
# Uso, en Terminal, dentro de la carpeta del proyecto:
#     chmod +x build_mac.sh
#     ./build_mac.sh
#
# Necesita las herramientas de línea de comandos de Xcode (xcode-select --install) y CMake 3.22 o posterior
# (https://cmake.org/download o `brew install cmake`). Tarda unos minutos la primera vez.

set -euo pipefail
cd "$(dirname "$0")"

VERSION=$(sed -n 's/^project(SingerLoop VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
BUILD=build_mac
ART="$BUILD/SingerLoop_artefacts/Release"
STAGE="$BUILD/pkg"
OUT="dist/SingerLoop-$VERSION-macOS.pkg"

say() { printf '\n== %s\n' "$1"; }
fail() { printf '\nERROR: %s\n' "$1" >&2; exit 1; }

# --- Herramientas -------------------------------------------------------------------------------------------
say "Comprobando herramientas"
xcrun --find clang >/dev/null 2>&1 || fail "faltan las herramientas de Xcode. Ejecuta: xcode-select --install"
command -v cmake >/dev/null 2>&1 || fail "falta CMake. Instálalo desde https://cmake.org/download o con: brew install cmake"
command -v pkgbuild >/dev/null && command -v productbuild >/dev/null || fail "faltan pkgbuild/productbuild (vienen con macOS)"
[ "$(ls docs/manual/*.pdf | wc -l)" -eq 2 ] || fail "faltan los PDF de docs/manual"
echo "macOS $(sw_vers -productVersion), $(uname -m), $(cmake --version | head -1), versión de Singer Loop $VERSION"

# --- Compilar -----------------------------------------------------------------------------------------------
say "Compilando (Release, universal arm64 + x86_64)"
JOBS=$(sysctl -n hw.ncpu)
cmake -S . -B "$BUILD" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
cmake --build "$BUILD" --config Release -j "$JOBS" \
      --target SingerLoop_VST3 SingerLoop_AU SingerLoop_CLAP singerloop_engine_tests SingerLoopUiPreview

VST3="$ART/VST3/Singer Loop.vst3"
AU="$ART/AU/Singer Loop.component"
CLAP="$ART/CLAP/Singer Loop.clap"
for bundle in "$VST3" "$AU" "$CLAP"; do
    [ -d "$bundle" ] || fail "no se ha generado $bundle"
done

say "Comprobando que los binarios son universales"
for binary in "$VST3/Contents/MacOS/Singer Loop" "$AU/Contents/MacOS/Singer Loop" "$CLAP/Contents/MacOS/Singer Loop"; do
    archs=$(lipo -archs "$binary")
    echo "$(basename "$(dirname "$(dirname "$(dirname "$binary")")")"): $archs"
    [[ "$archs" == *arm64* && "$archs" == *x86_64* ]] || fail "$binary no es universal ($archs)"
done

# --- Pruebas ------------------------------------------------------------------------------------------------
say "Pruebas"
mkdir -p "$BUILD/resultados"
FAILED_TESTS=""
run_test() {
    local name=$1; shift
    if "$@" > "$BUILD/resultados/$name.txt" 2>&1; then
        echo "$name: $(tail -n 1 "$BUILD/resultados/$name.txt")"
    else
        echo "$name: FALLA"
        grep -F "[FAIL]" "$BUILD/resultados/$name.txt" || tail -n 30 "$BUILD/resultados/$name.txt"
        FAILED_TESTS="$FAILED_TESTS $name"
    fi
}
find_exe() { find "$BUILD" -type f -perm -u+x -name "$1" -not -path "*/CMakeFiles/*" | head -n 1; }
run_test dsp "$(find_exe singerloop_engine_tests)"
run_test interfaz "$(find_exe SingerLoopUiPreview)" "$BUILD/capturas"
[ -z "$FAILED_TESTS" ] || fail "han fallado pruebas:$FAILED_TESTS (detalle en $BUILD/resultados)"

# --- Firma ad hoc -------------------------------------------------------------------------------------------
# Sin certificado de Apple Developer: firma ad hoc, la mínima para que los Mac con Apple Silicon carguen el plugin.
say "Firma ad hoc"
for bundle in "$VST3" "$AU" "$CLAP"; do
    codesign --force --deep --sign - "$bundle"
    codesign --verify --deep --strict "$bundle" || fail "la firma de $bundle no es válida"
done

# --- auval: el validador de Apple para Audio Units -----------------------------------------------------------
# Solo encuentra el AU instalado: se copia un momento a ~/Library/Audio/Plug-Ins/Components y se quita después
# (si ya había un Singer Loop ahí, se guarda y se devuelve).
say "auval (validador de Audio Units de Apple)"
USER_AU="$HOME/Library/Audio/Plug-Ins/Components/Singer Loop.component"
mkdir -p "$(dirname "$USER_AU")"
BACKUP=""
if [ -e "$USER_AU" ]; then BACKUP="$BUILD/Singer Loop.component.antes"; rm -rf "$BACKUP"; mv "$USER_AU" "$BACKUP"; fi
ditto "$AU" "$USER_AU"
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
if auval -v aufx Sglp Bpnd > "$BUILD/resultados/auval.txt" 2>&1; then AUVAL="pasa"; else AUVAL="FALLA"; fi
rm -rf "$USER_AU"
[ -n "$BACKUP" ] && mv "$BACKUP" "$USER_AU"
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "auval: $AUVAL ($(grep -E "AU VALIDATION (SUCCEEDED|FAILED)" "$BUILD/resultados/auval.txt" | head -n 1))"
[ "$AUVAL" = "pasa" ] || { tail -n 30 "$BUILD/resultados/auval.txt"; fail "auval no da por bueno el AU (ver $BUILD/resultados/auval.txt)"; }

# --- Paquete ------------------------------------------------------------------------------------------------
# Mismo criterio que en Windows: VST3 y CLAP en la subcarpeta Blackpanda. El AU va suelto en Components porque
# macOS no busca Audio Units dentro de subcarpetas.
say "Creando el instalador"
rm -rf "$STAGE"
mkdir -p "$STAGE/vst3/Library/Audio/Plug-Ins/VST3/Blackpanda" \
         "$STAGE/au/Library/Audio/Plug-Ins/Components" \
         "$STAGE/clap/Library/Audio/Plug-Ins/CLAP/Blackpanda" \
         "$STAGE/docs/Applications/Blackpanda/Singer Loop" \
         "$STAGE/scripts" "$STAGE/components"
ditto "$VST3" "$STAGE/vst3/Library/Audio/Plug-Ins/VST3/Blackpanda/Singer Loop.vst3"
ditto "$AU" "$STAGE/au/Library/Audio/Plug-Ins/Components/Singer Loop.component"
ditto "$CLAP" "$STAGE/clap/Library/Audio/Plug-Ins/CLAP/Blackpanda/Singer Loop.clap"
mkdir -p "$STAGE/docs/Applications/Blackpanda/Singer Loop/Manual"; cp docs/manual/*.pdf "$STAGE/docs/Applications/Blackpanda/Singer Loop/Manual/"

cat > "$STAGE/docs/Applications/Blackpanda/Singer Loop/Desinstalar Singer Loop.command" <<'EOF'
#!/bin/bash
# Quita Singer Loop de este Mac. Los loops de tus proyectos no se tocan.
echo "Se van a borrar el VST3, el AU, el CLAP y el manual de Singer Loop. Pedirá tu contraseña de administrador."
sudo rm -rf "/Library/Audio/Plug-Ins/VST3/Blackpanda/Singer Loop.vst3" \
            "/Library/Audio/Plug-Ins/Components/Singer Loop.component" \
            "/Library/Audio/Plug-Ins/CLAP/Blackpanda/Singer Loop.clap" \
            "/Applications/Blackpanda/Singer Loop"
sudo rmdir "/Library/Audio/Plug-Ins/VST3/Blackpanda" "/Library/Audio/Plug-Ins/CLAP/Blackpanda" "/Applications/Blackpanda" 2>/dev/null
for id in com.blackpanda.singerloop.vst3 com.blackpanda.singerloop.au com.blackpanda.singerloop.clap com.blackpanda.singerloop.docs; do
    sudo pkgutil --forget "$id" >/dev/null 2>&1
done
killall -9 AudioComponentRegistrar 2>/dev/null
echo "Singer Loop desinstalado."
EOF
chmod +x "$STAGE/docs/Applications/Blackpanda/Singer Loop/Desinstalar Singer Loop.command"

# MASTER LINK: con las guías y, al terminar, en la User Library de Live de quien instala.
L=Tools/master_link; A="$STAGE/docs/Applications/Blackpanda/Singer Loop"
mkdir -p "$A/MASTER LINK" "$STAGE/scripts_docs"
cp "$L/MASTER LINK.amxd" "$L/LEEME.txt" "$A/MASTER LINK/"
touch -t "$(tr -d ' :\r\n-' < "$L/fecha.txt" | cut -c1-12)" "$A/MASTER LINK/MASTER LINK.amxd"   # su fecha: no sustituye a uno más nuevo
tr -d '\r' < "$L/postinstall_mac.sh" > "$STAGE/scripts_docs/master_link"
printf '#!/bin/sh\n"$(dirname "$0")/master_link" "/Applications/Blackpanda/Singer Loop/MASTER LINK/MASTER LINK.amxd"\nexit 0\n' > "$STAGE/scripts_docs/postinstall"
chmod +x "$STAGE/scripts_docs/master_link" "$STAGE/scripts_docs/postinstall"

# Antes de instalar: se borra la versión anterior entera (un .pkg solo añade archivos, no quita los que sobran)
# y cualquier copia suelta en la raíz de VST3 o CLAP, para que el DAW no vea el plugin dos veces.
cat > "$STAGE/scripts/preinstall" <<'EOF'
#!/bin/bash
rm -rf "/Library/Audio/Plug-Ins/VST3/Blackpanda/Singer Loop.vst3" "/Library/Audio/Plug-Ins/VST3/Singer Loop.vst3" \
       "/Library/Audio/Plug-Ins/Components/Singer Loop.component" \
       "/Library/Audio/Plug-Ins/CLAP/Blackpanda/Singer Loop.clap" "/Library/Audio/Plug-Ins/CLAP/Singer Loop.clap"
exit 0
EOF
# Después: que macOS vuelva a leer la lista de Audio Units (Logic y GarageBand ven el AU sin reiniciar).
cat > "$STAGE/scripts/postinstall" <<'EOF'
#!/bin/bash
killall -9 AudioComponentRegistrar 2>/dev/null
exit 0
EOF
chmod +x "$STAGE/scripts/preinstall" "$STAGE/scripts/postinstall"

# pkgbuild marca los bundles como "reubicables": si encuentra otro con el mismo identificador en otra parte del
# disco (por ejemplo, la copia compilada en esta carpeta), instala ALLÍ. Se desactiva para cada componente.
make_component() {
    local name=$1 identifier=$2 scripts=${3:-}
    local plist="$STAGE/components/$name.plist"
    pkgbuild --analyze --root "$STAGE/$name" "$plist" >/dev/null
    local i=0
    while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" >/dev/null 2>&1; do
        /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$plist" 2>/dev/null \
            || /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"
        i=$((i + 1))
    done
    if [ -n "$scripts" ]; then
        pkgbuild --root "$STAGE/$name" --component-plist "$plist" --identifier "$identifier" --version "$VERSION" \
                 --install-location / --scripts "$scripts" "$STAGE/components/$name.pkg" >/dev/null
    else
        pkgbuild --root "$STAGE/$name" --component-plist "$plist" --identifier "$identifier" --version "$VERSION" \
                 --install-location / "$STAGE/components/$name.pkg" >/dev/null
    fi
}
make_component vst3 com.blackpanda.singerloop.vst3 "$STAGE/scripts"
make_component au com.blackpanda.singerloop.au
make_component clap com.blackpanda.singerloop.clap
make_component docs com.blackpanda.singerloop.docs "$STAGE/scripts_docs"

mkdir -p "$STAGE/resources"
cat > "$STAGE/resources/bienvenida.html" <<EOF
<html><body style="font-family:-apple-system,Helvetica;font-size:13px">
<h2>Singer Loop $VERSION · Blackpanda</h2>
<p>Loops para el cantante, con independencia del transporte. Se instala:</p>
<ul>
<li><b>VST3</b> en /Library/Audio/Plug-Ins/VST3/Blackpanda</li>
<li><b>Audio Unit</b> en /Library/Audio/Plug-Ins/Components (Logic, GarageBand y Ableton con AU)</li>
<li><b>CLAP</b> en /Library/Audio/Plug-Ins/CLAP/Blackpanda</li>
<li>El <b>manual</b> y el desinstalador en /Applications/Blackpanda/Singer Loop</li>
<li><b>MASTER LINK</b>, el dispositivo de Max for Live, en tu User Library: búscalo en el navegador de Live</li>
</ul>
<p>Cierra tu DAW antes de continuar. En «Personalizar» puedes elegir qué formatos instalar.</p>
<p>Los loops de tus proyectos no se tocan.</p>
</body></html>
EOF

cat > "$STAGE/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Singer Loop $VERSION</title>
    <welcome file="bienvenida.html"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <os-version min="11.0"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="au"/>
        <line choice="clap"/>
        <line choice="docs"/>
    </choices-outline>
    <choice id="vst3" title="VST3" description="Para Ableton Live, Cubase, Studio One, Reaper, FL Studio…">
        <pkg-ref id="com.blackpanda.singerloop.vst3"/>
    </choice>
    <choice id="au" title="Audio Unit (AU)" description="Para Logic Pro, GarageBand y Ableton Live (si usas AU).">
        <pkg-ref id="com.blackpanda.singerloop.au"/>
    </choice>
    <choice id="clap" title="CLAP" description="Para Bitwig, Reaper y otros DAW con CLAP.">
        <pkg-ref id="com.blackpanda.singerloop.clap"/>
    </choice>
    <choice id="docs" title="Manual, MASTER LINK y desinstalador" description="MASTER LINK comunica Ableton Live con Singer Loop. En /Applications/Blackpanda/Singer Loop.">
        <pkg-ref id="com.blackpanda.singerloop.docs"/>
    </choice>
    <pkg-ref id="com.blackpanda.singerloop.vst3" version="$VERSION">vst3.pkg</pkg-ref>
    <pkg-ref id="com.blackpanda.singerloop.au" version="$VERSION">au.pkg</pkg-ref>
    <pkg-ref id="com.blackpanda.singerloop.clap" version="$VERSION">clap.pkg</pkg-ref>
    <pkg-ref id="com.blackpanda.singerloop.docs" version="$VERSION">docs.pkg</pkg-ref>
</installer-gui-script>
EOF

mkdir -p dist
productbuild --distribution "$STAGE/distribution.xml" --package-path "$STAGE/components" \
             --resources "$STAGE/resources" "$OUT" >/dev/null

say "Contenido del instalador"
pkgutil --payload-files "$OUT" | grep -E "\.(vst3|component|clap|pdf|command|amxd)$" || fail "el instalador no contiene lo esperado"

# --- Imagen de disco (.dmg) con el instalador, el LÉEME y el manual --------------------------------------------
say "Creando la imagen de disco"
DMG="dist/SingerLoop-$VERSION-macOS.dmg"
DMGDIR="$BUILD/dmg"
rm -rf "$DMGDIR" "$DMG"
mkdir -p "$DMGDIR"
cp "$OUT" "$DMGDIR/Instalar Singer Loop.pkg"
sed "s/@VERSION@/$VERSION/" Tools/mac/LEEME.txt > "$DMGDIR/LÉEME.txt"
cp docs/manual/*.pdf "$DMGDIR/"
hdiutil create -volname "Singer Loop $VERSION" -srcfolder "$DMGDIR" -fs HFS+ -format UDZO -ov "$DMG" >/dev/null
hdiutil verify "$DMG" >/dev/null 2>&1 || fail "la imagen de disco no pasa hdiutil verify"
# Se monta una vez para ver que dentro está todo y que el .pkg es idéntico al original.
MNT=$(mktemp -d)
hdiutil attach -nobrowse -readonly -mountpoint "$MNT" "$DMG" >/dev/null
ls -la "$MNT"
cmp -s "$OUT" "$MNT/Instalar Singer Loop.pkg" && PKG_SAME=1 || PKG_SAME=0
hdiutil detach "$MNT" >/dev/null
[ "$PKG_SAME" = 1 ] || fail "el .pkg dentro del .dmg no es igual al original"

say "Listo"
echo "Instalador: $OUT ($(du -h "$OUT" | cut -f1))"
echo "Imagen de disco: $DMG ($(du -h "$DMG" | cut -f1))"
echo "No está firmado ni notarizado: la primera vez, clic derecho sobre el .pkg > Abrir > Abrir."
echo "Capturas de la interfaz en este Mac: $BUILD/capturas"
