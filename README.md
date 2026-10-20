# Singer Loop (VST3)

Port nativo del dispositivo **Singer Loop Beta 2.2 (build 2.2.4)** de Max for Live a un plugin **VST3** para Windows y macOS (Apple Silicon e Intel), con instaladores.

Un dispositivo `.amxd` no se puede convertir automáticamente a VST3: depende de Max y de la API de Live (LiveAPI, `plugsync~`, `groove~`…). Por eso este proyecto **reescribe la lógica en C++** (motor de audio propio + interfaz JUCE) siguiendo el `.js` y el parche originales.

## Qué hace (igual que el dispositivo de Max)

- 3 slots estéreo **A / B / C**, hasta 118 s cada uno.
- **CAPTURE**: pre-roll hasta la entrada del siguiente compás y graba *LOOP LENGTH* compases (1, 2, 4, 8, 16 o 32) en *REC SLOT*. Pulsarlo otra vez cancela. Con el transport parado cuenta un compás de pre-roll al tempo del proyecto.
- **PLAY / STOP**: reproducción independiente del transport. **A / B / C** eligen el loop; si ya hay uno sonando, el nuevo queda en cola y entra al acabar el ciclo, o antes con **NEXT BAR**.
- **AUTO FADE**, **TIME STRETCH** (el loop se adapta al tempo actual del proyecto), **AL PARAR** (SILENCIO / MAIN), **TONO** de prueba (220 Hz, −14 dB), **volumen**, medidores de entrada y salida, formas de onda con líneas de compás y cursor.
- Mensajes de estado como en Max: `READY`, `PREROLL:x.xs`, `CAPTURING-A:40%`, `LOOPING-A`, `SWITCH-QUEUED`, `SWAP-NEXT-BAR`, `RESTORED:ABC`, avisos en naranja…
- **El audio de los tres slots se guarda dentro del proyecto/set** y se restaura parado (`RESTORED:ABC`). Ojo con el tamaño: 1 minuto estéreo a 48 kHz son unos 23 MB sin comprimir (el plugin comprime con GZIP).

### Qué cambia respecto a Max for Live

| Max for Live | VST3 |
|---|---|
| Se pone en el Main de Live, graba el Main y cambia solo la entrada, el monitor y la salida de la pista | **No toca el ruteo.** Graba **el audio que entra en la pista donde lo pongas** y lo deja pasar/suma el loop a su salida (ver «Montaje en Live») |
| Dos dispositivos: audio y MIDI (`SingerLoop_MIDI`) | **Un solo plugin.** Los seis botones son parámetros que se mapean desde el DAW y, en los DAW que mandan MIDI a efectos, se pueden aprender notas/CC dentro del plugin (botón **MIDI**) |
| `groove~` / sincronía de Max | Motor propio. El *time stretch* usa WSOLA (conserva el tono): **no suena idéntico** al de Max |
| Tempo y compás de Live | Tempo, compás y posición los da el host (si el host no da tempo, el cuadro BPM se pone naranja y se asumen 120) |

Sólo estéreo (2 in / 2 out) y sólo formato VST3 (sin AU, AAX ni VST2).

## Instalar (usuarios)

**Windows 10/11 (64 bits):** ejecuta `SingerLoop-X.Y.Z-Windows-Setup.exe`. Instala en `C:\Program Files\Common Files\VST3\Singer Loop.vst3`. Se desinstala desde *Configuración › Aplicaciones*.

**macOS 10.13 o superior:** abre `SingerLoop-X.Y.Z-macOS.pkg`. Instala en `/Library/Audio/Plug-Ins/VST3/Singer Loop.vst3`. Para desinstalar: el script `Desinstalar Singer Loop.command` (viene en `Desinstalar-SingerLoop-macOS.zip`) o borrar esa carpeta.

Cierra el DAW antes de instalar y vuelve a escanear plugins después.

> **Avisos de seguridad.** Mientras los instaladores no estén firmados, Windows mostrará «SmartScreen ha protegido tu PC» (pulsa *Más información › Ejecutar de todas formas*) y macOS dirá que el .pkg es de un «desarrollador no identificado» (clic derecho › *Abrir*, o *Ajustes del Sistema › Privacidad y seguridad › Abrir igualmente*). Para quitar el aviso hay que firmar: certificado de firma de código en Windows y cuenta de Apple Developer Program (99 USD/año) para firmar y notarizar en Mac. El flujo de GitHub ya está preparado para la parte de Mac (ver más abajo).

## Montaje en Ableton Live 12

El dispositivo de Max grababa el Main y lo reenviaba a la salida de auriculares del cantante. Para reproducir eso con el VST3:

1. Crea una **pista de audio** nueva (p. ej. «Singer Loop»).
2. **Audio From: Resampling**, **Monitor: In** (si no oyes nada, arma la pista).
3. **Audio To:** la salida externa de los auriculares del cantante (**Ext. Out**). *No* la dejes en Main: el plugin se grabaría a sí mismo.
4. Arrastra **Singer Loop** a esa pista (Plug-ins › VST3).
5. **AL PARAR** = SILENCIO: al pulsar STOP el cantante no oye nada hasta que arranque otro loop o una captura. MAIN: al parar vuelve a oír la mezcla.

### Controlarlo con teclas, pads o pedal

Los botones CAPTURE, PLAY / STOP, SLOT A/B/C y NEXT BAR son parámetros del plugin:

- En Live los efectos de audio **no reciben MIDI**, así que se mapean los parámetros: pulsa **Configure** en la cabecera del plugin, toca el botón en la interfaz para añadirlo al panel de Live y luego **Cmd/Ctrl + M** y la tecla/pad/CC.
- Ajuste **Botones desde el host** (en el panel MIDI): *Toggle* (por defecto) cuenta cada cambio de valor como una pulsación —ideal para teclas y pads en Live—; *Momentary* sólo cuenta al pasar de 0 a 1 —ideal para pedales que mandan 127 al pisar y 0 al soltar.
- En DAW que sí mandan MIDI a efectos de audio (por ejemplo Reaper) puedes usar el botón **MIDI** del plugin: *APRENDER* y tocar una nota o CC.

## Obtener los instaladores (sin instalar nada en tu ordenador)

Sólo hay Linux en el entorno donde se escribió el proyecto, así que los binarios de Windows y Mac los compila **GitHub Actions** (`.github/workflows/build.yml`):

1. Crea un repositorio en GitHub y sube esta carpeta:
   ```
   git init -b main
   git add .
   git commit -m "Singer Loop VST3"
   git remote add origin https://github.com/TU_USUARIO/singerloop-vst3.git
   git push -u origin main
   ```
2. Pestaña **Actions › Instaladores**. Si no arranca sola, pulsa **Run workflow**.
3. Cuando termine (unos 10-20 min), abre la ejecución y descarga de **Artifacts**: `SingerLoop-Windows-Setup` (el `.exe`) y `SingerLoop-macOS-pkg` (el `.pkg`).
4. Para publicarlos como *Release*: `git tag v1.0.0 && git push origin v1.0.0`.

El flujo compila el VST3, ejecuta los tests del motor, pasa **pluginval** (nivel 5; el resultado queda en un artifact `pluginval-*-log` y no bloquea los instaladores) y empaqueta. En repositorios **privados** los minutos de macOS gastan más cupo gratuito que los de Linux: mira *Billing* en GitHub.

**Firmar el .pkg de Mac (opcional):** añade en *Settings › Secrets and variables › Actions* `MACOS_CERTS_P12` (base64 de un .p12 con «Developer ID Application» y «Developer ID Installer»), `MACOS_CERTS_PASSWORD`, `MACOS_APP_IDENTITY`, `MACOS_INSTALLER_IDENTITY` y, para notarizar, `APPLE_ID`, `APPLE_TEAM_ID`, `APPLE_APP_PASSWORD`. Sin ellos, el .pkg sale sin firmar (el plugin lleva firma ad-hoc, suficiente para Apple Silicon).

## Compilar en local

Requisitos: CMake ≥ 3.22 y un compilador C++17 (Visual Studio 2022, Xcode o GCC/Clang). JUCE se descarga solo (8.0.16-security) o se usa una copia local con `-DSINGERLOOP_JUCE_DIR=/ruta/a/JUCE`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target SingerLoop_VST3 singerloop_engine_tests
ctest --test-dir build -C Release --output-on-failure
```

El VST3 queda en `build/SingerLoop_artefacts/Release/VST3/Singer Loop.vst3`.

Opciones de CMake: `SINGERLOOP_MIDI_INPUT` (el plugin acepta MIDI; ON por defecto), `SINGERLOOP_BUILD_STANDALONE` (versión Standalone para pruebas), `SINGERLOOP_BUILD_TESTS`.

Instaladores a mano: Windows → `makensis -DVERSION=1.0.0 -DSRC=<carpeta que contiene "Singer Loop.vst3"> -DOUT=<instalador.exe> installers/windows/SingerLoop.nsi` (NSIS 3). macOS → `installers/macos/build_pkg.sh "<ruta a Singer Loop.vst3>" 1.0.0 <carpeta de salida>`.

## Licencias (importante antes de repartirlo)

- **JUCE** se ofrece bajo **AGPLv3** o bajo licencia **comercial**. Si repartes Singer Loop como software cerrado (sin publicar el código fuente a quien lo recibe), necesitas una licencia comercial de JUCE; con AGPLv3 el plugin entero tendría que ofrecerse con su código fuente bajo AGPLv3. JUCE tiene planes de pago y uno gratuito con límite de ingresos: consulta las condiciones actuales en <https://juce.com/get-juce>. No es asesoramiento legal.
- **VST** es marca registrada de Steinberg Media Technologies GmbH; el aviso ya está en el texto del instalador (`installers/LICENSE_ES.txt`). Ese texto es un aviso genérico: sustitúyelo por las condiciones que quieras aplicar.

## Cómo se ha comprobado y qué falta por probar

Hecho en Linux: 438 comprobaciones automáticas del motor (compases, pre-roll sample-accurate, cola de loops, NEXT BAR, time stretch con tono verificado, cambio de sample rate, guardar/cargar, uso concurrente, uso aleatorio) con ASAN/UBSAN; pluginval nivel 5 sin errores; interfaz renderizada a imagen; instalador de Windows ejecutado en un emulador (instala, registra y desinstala) con un plugin de relleno; script de Mac probado con herramientas simuladas.

**No se ha podido probar** aquí: el VST3 dentro de Ableton Live, Windows o macOS reales; la compilación con Visual Studio y Xcode (JUCE no admite MinGW, así que el primer build en GitHub podría destapar algún fallo propio de esos compiladores); los comandos reales `pkgbuild`/`productbuild`/`codesign`. Si el primer build falla, el registro del paso que falla es suficiente para corregirlo.

## Estructura

```
CMakeLists.txt
Source/Engine/     motor de audio (sin dependencias de JUCE) + time stretch
Source/Plugin/     procesador, parámetros, estado y editor (JUCE)
Tests/             tests del motor
Tools/UiPreview.cpp  dibuja la interfaz en un PNG (desarrollo; SINGERLOOP_UI_PREVIEW=ON)
installers/        windows (NSIS), macos (pkg), LICENSE_ES.txt
.github/workflows/ compilación e instaladores
```
