#!/bin/bash
# Desinstala Singer Loop (VST3) de macOS. Doble clic para ejecutarlo; pedirá tu contraseña de administrador.
set -u
BUNDLE="/Library/Audio/Plug-Ins/VST3/Singer Loop.vst3"
USER_BUNDLE="$HOME/Library/Audio/Plug-Ins/VST3/Singer Loop.vst3"

echo "Se va a borrar:"
[ -e "$BUNDLE" ] && echo "  $BUNDLE"
[ -e "$USER_BUNDLE" ] && echo "  $USER_BUNDLE"
if [ ! -e "$BUNDLE" ] && [ ! -e "$USER_BUNDLE" ]; then
    echo "  (no se encontró Singer Loop instalado)"
    read -r -p "Pulsa Intro para cerrar. " _
    exit 0
fi
echo
echo "Cierra tu DAW antes de continuar."
read -r -p "¿Seguro? Escribe 's' y pulsa Intro: " ok
if [ "$ok" != "s" ] && [ "$ok" != "S" ]; then echo "Cancelado."; exit 0; fi

[ -e "$USER_BUNDLE" ] && rm -rf "$USER_BUNDLE"
if [ -e "$BUNDLE" ]; then sudo rm -rf "$BUNDLE"; fi
sudo pkgutil --forget com.blackpanda.singerloop.vst3 >/dev/null 2>&1 || true
echo
echo "Singer Loop se ha desinstalado."
read -r -p "Pulsa Intro para cerrar. " _
