# Singer Loop 1.4.0

Efecto de audio que graba compases del proyecto en tres huecos (A, B y C) y los reproduce en bucle para el cantante, con independencia del transporte del DAW. Formatos: **VST3** y **CLAP** en Windows; **VST3**, **CLAP** y **AU** en macOS.

Las guías de uso están en `docs/manual/` (rápida y completa, en PDF). El plugin trae además un tour de inicio y una guía por panel.

## Con Ableton Live: MASTER LINK

Con el dispositivo de Max for Live en el proyecto, cada toma guarda el nombre de su escena o localizador, su tonalidad y sus acordes, y TONO da la tónica del proyecto. SECCIÓN graba hasta el localizador siguiente y SEGUIR ESCENA cambia de loop con la escena que lanzas. Sin él, el plugin es el de siempre. `Source/link/MasterLink.*` y `Tools/master_link` son copias de la carpeta `MasterLink`: los cambios se hacen allí. `Source/link/LiveInfo.*` es lo propio de Singer Loop.

## Relación con la 1.0

Mismos identificadores, parámetros y formato de guardado: los proyectos hechos con la 1.0 se abren con sus loops. `Tests/compat.cpp` lo comprueba con el VST3 1.0 real.

## Compilar en Windows

Hace falta Visual Studio Build Tools (C++) y, para el instalador, Inno Setup 7.

```
build.bat
powershell -File empaquetar.ps1
```

JUCE 9.0.4 y clap-juce-extensions se toman de `SINGERLOOP_EXTERNAL_DIR` (por defecto, `apeSCape\external`). Si esa carpeta no existe, CMake los descarga.

## Compilar en macOS

`bash build_mac.sh` compila en universal, pasa las pruebas y `auval`, y deja el `.pkg` y el `.dmg` en `dist/`. `.github/workflows/macos.yml` hace lo mismo en GitHub Actions y publica el resultado como Release del repositorio.

## Pruebas

| Programa | Qué comprueba |
|---|---|
| `singerloop_engine_tests` | El motor: captura, bucle, cambios, fundidos, stretch |
| `SingerLoopUiPreview <carpeta>` | El plugin entero y la interfaz; deja las capturas de los manuales |
| `SingerLoopCompat <vst3 antiguo> <vst3 nuevo>` | Que un estado de la 1.0 se abre y suena en la nueva |
| `Tests/instalador.ps1` | Instala, actualiza y desinstala en una carpeta aparte, sin tocar el sistema |

## Manuales e icono

`python docs/manual/construir.py` genera los PDF a partir de los HTML y de `docs/manual/capturas/`. `python Tools/icono/icono.py` genera el icono y las imágenes del instalador.

## Licencia

AGPLv3 (`LICENSE.md`). Componentes de terceros en `LICENCIAS_TERCEROS.md`.
