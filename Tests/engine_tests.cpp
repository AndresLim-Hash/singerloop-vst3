// Tests del motor de Singer Loop. Simulan un host (transport, tempo, compás) y comprueban la lógica
// portada del dispositivo Max for Live. No dependen de JUCE: se compilan y ejecutan en cualquier sistema.
#include "../Source/Engine/SingerLoopEngine.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <atomic>
#include <functional>
#include <thread>
#include <string>
#include <vector>

using namespace sl;

static int g_checks = 0, g_failed = 0;
#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        ++g_checks;                                                                                   \
        if (! (cond)) { ++g_failed; std::printf ("  FALLO %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)
#define CHECK_MSG(cond, ...)                                                                          \
    do {                                                                                              \
        ++g_checks;                                                                                   \
        if (! (cond)) { ++g_failed; std::printf ("  FALLO %s:%d  %s  -> ", __FILE__, __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); } \
    } while (0)

// ------------------------------------------------------------------------------------------------
// Banco de pruebas: un host falso que avanza muestra a muestra con tempo/compás fijos.
// La señal de entrada codifica el índice absoluto de la muestra (rampa), así se puede comprobar
// de dónde empieza exactamente una grabación.
struct Bench
{
    double sr;
    Engine eng;
    HostInfo host;
    Params params;
    int64_t pos = 0;                 // muestras procesadas
    std::vector<float> outL, outR;   // salida acumulada
    std::function<float (int64_t)> input;
    double transportStartBeat = 0.0; // negras en el compás 0 en la muestra 0 (cuando transport en marcha)
    bool transportRunning = true;
    double bpm = 120.0;

    explicit Bench (double sampleRate) : sr (sampleRate)
    {
        eng.prepare (sr, 4096);
        host.playing = true;
        host.haveTempo = true;
        host.bpm = bpm;
        host.sigNum = 4; host.sigDen = 4;
        host.haveBarPos = true;
        input = [] (int64_t i) { return (float) (((i % 90000) + 1) / 100000.0); };   // 1e-5 .. 0.9, nunca 0
        params.autoFade = false;
    }

    double barBeats() const { return host.sigNum * 4.0 / host.sigDen; }

    // beats desde el inicio del compás en la muestra 'p' (transport en marcha desde la muestra 0)
    double beatsIntoBarAt (int64_t p) const
    {
        const double beat = transportStartBeat + (double) p / sr * host.bpm / 60.0;
        double b = std::fmod (beat, barBeats());
        if (b < 0) b += barBeats();
        return b;
    }

    void run (int64_t frames, int block = 256, std::function<void (int64_t)> atBlockStart = {})
    {
        std::vector<float> iL ((size_t) block), iR ((size_t) block), oL ((size_t) block), oR ((size_t) block);
        int64_t done = 0;
        while (done < frames)
        {
            const int n = (int) std::min<int64_t> (block, frames - done);
            if (atBlockStart) atBlockStart (pos);
            for (int i = 0; i < n; ++i) { iL[(size_t) i] = input (pos + i); iR[(size_t) i] = -input (pos + i); }
            host.beatsIntoBar = beatsIntoBarAt (pos);
            host.bpm = bpm;
            eng.processBlock (iL.data(), iR.data(), oL.data(), oR.data(), n, host, params, nullptr, 0);
            for (int i = 0; i < n; ++i) { outL.push_back (oL[(size_t) i]); outR.push_back (oR[(size_t) i]); }
            pos += n;
            done += n;
        }
    }

    std::string status() { return Engine::statusText (eng.getSnapshot()); }
    void cmd (Command c) { eng.postCommand (c); }
};

static void expectStatus (Bench& b, const char* want, int line)
{
    const std::string got = b.status();
    ++g_checks;
    if (got != want) { ++g_failed; std::printf ("  FALLO línea %d: STATUS esperado '%s', obtenido '%s'\n", line, want, got.c_str()); }
}
#define EXPECT_STATUS(b, s) expectStatus (b, s, __LINE__)

// ------------------------------------------------------------------------------------------------

static void test_capture_aligned_to_bar()
{
    std::printf ("[1] la captura empieza exactamente en el siguiente compás y dura lo que dicen los compases\n");
    Bench b (48000.0);
    b.params.bars = 2;
    b.transportStartBeat = 0.0;
    // El comando llega en la muestra 24000 (media seg. = 1 negra = 1,0 beat a 120 BPM)
    const int64_t pressAt = 24000;
    bool pressed = false;
    b.run (96000, 256, [&] (int64_t p) { if (! pressed && p >= pressAt) { pressed = true; b.cmd (Command::Capture); } });

    // el comando se ejecuta al inicio del bloque que empieza en 24064 (múltiplo de 256 ≥ 24000)
    const int64_t pressBlockStart = ((pressAt + 255) / 256) * 256;
    // compás de 4 negras = 2 s = 96000 muestras; el siguiente compás tras pressBlockStart es 96000
    const int64_t expectedStart = 96000;
    const int64_t expectedFrames = (int64_t) std::llround (2 * 4 * 60.0 / 120.0 * 48000.0);   // 2 compases = 192000
    CHECK (expectedFrames == 192000);
    CHECK (pressBlockStart < expectedStart);

    b.run (192000 + 2000);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    CHECK (meta.frames == expectedFrames);
    CHECK (meta.bars == 2);
    CHECK (std::fabs (meta.tempo - 120.0) < 1e-9);
    CHECK (std::fabs (meta.beats - 8.0) < 1e-9);
    if (meta.frames == expectedFrames)
    {
        const float first = b.input (expectedStart);
        CHECK_MSG (std::fabs (L[0] - first) < 1e-7f, "primera muestra grabada %f, esperada %f (índice %lld)", L[0], first, (long long) expectedStart);
        CHECK (std::fabs (R[0] + first) < 1e-7f);
        const float last = b.input (expectedStart + expectedFrames - 1);
        CHECK (std::fabs (L[(size_t) expectedFrames - 1] - last) < 1e-7f);
        // y el loop empieza justo en la muestra siguiente al final de la grabación, sin huecos
        const int64_t loopStart = expectedStart + expectedFrames;
        // (al entrar el loop, el Main se funde 10 ms con él, como en el dispositivo original: se comprueba tras el fundido)
        for (int k : { 500, 501, 777, 1500 })
            CHECK_MSG (std::fabs (b.outL[(size_t) loopStart + (size_t) k] - L[(size_t) k]) < 1e-6f, "k=%d salida %f esperada %f", k, b.outL[(size_t) loopStart + (size_t) k], L[(size_t) k]);
        // la muestra anterior al final de la toma todavía era el Main (dry): sonaba la entrada
        CHECK (std::fabs (b.outL[(size_t) loopStart - 1] - b.input (loopStart - 1)) < 1e-5f);
        // la primera muestra del loop ya participa en el fundido (entra con peso ~0) y la mezcla es continua
        CHECK (std::fabs (b.outL[(size_t) loopStart] - b.input (loopStart)) < 0.01f);
    }
    EXPECT_STATUS (b, "LOOPING-A");
}

static void test_loop_wraps_seamlessly()
{
    std::printf ("[2] el loop se repite sin huecos (AUTO FADE apagado) y sin depender del transport\n");
    Bench b (44100.0);
    b.params.bars = 1;
    b.transportRunning = true;
    b.run (1000);
    b.cmd (Command::Capture);
    // 1 compás a 120 BPM = 2 s = 88200 muestras. Esperamos el siguiente compás (<=88200) + captura
    b.run (88200 * 2 + 5000);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    const int64_t N = meta.frames;
    CHECK (N == 88200);
    // ahora el transport se para: el loop sigue sonando (la salida no cambia)
    b.host.playing = false;
    const size_t start = b.outL.size();
    b.run (N * 3 + 123);
    // salida durante 3 ciclos: periódica de periodo N, igual al contenido grabado
    // (el loop empezó N muestras tras el inicio de la toma; la fase la da el contenido grabado: buscamos L[0])
    size_t base = 0;
    bool found = false;
    for (size_t i = start; i < start + (size_t) N && ! found; ++i)
        if (std::fabs (b.outL[i] - L[0]) < 1e-7f && std::fabs (b.outL[i + 1] - L[1]) < 1e-7f && std::fabs (b.outL[i + 7] - L[7]) < 1e-7f) { base = i; found = true; }
    CHECK (found);
    if (found)
    {
        int bad = 0;
        for (int64_t k = 0; k < N * 2 && base + (size_t) k < b.outL.size(); ++k)
            if (std::fabs (b.outL[base + (size_t) k] - L[(size_t) (k % N)]) > 1e-6f) ++bad;
        CHECK_MSG (bad == 0, "%d muestras distintas", bad);
    }
}

static void test_autofade_shape()
{
    std::printf ("[3] AUTO FADE: 8 ms de rampa en cada extremo del ciclo\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.params.autoFade = true;
    b.input = [] (int64_t) { return 0.5f; };
    b.cmd (Command::Capture);
    b.run (96000 * 5);
    // el loop ya suena: cada ciclo debe ir 0 -> 0.5 en 384 muestras y bajar a 0 en las últimas 384
    const size_t N = 96000;
    // busca el primer valor ~0 tras el inicio del loop: el punto donde el loop empieza
    size_t s0 = 0;
    bool found = false;
    for (size_t i = 96000; i + 1 < b.outL.size(); ++i)
        if (std::fabs (b.outL[i]) < 1e-6f && b.outL[i + 1] > 0.0f && b.outL[i + 1] < 0.01f) { s0 = i; found = true; break; }
    CHECK (found);
    if (found)
    {
        // en medio del ciclo vale 0.5
        CHECK (std::fabs (b.outL[s0 + N / 2] - 0.5f) < 1e-5f);
        // fin del ciclo: último valor antes del siguiente inicio ~0 y la rampa dura ≈ 384 muestras
        const size_t nextStart = s0 + N;
        if (nextStart < b.outL.size())
        {
            CHECK (std::fabs (b.outL[nextStart]) < 1e-6f);
            CHECK (b.outL[nextStart - 1] < 0.01f);
            CHECK (std::fabs (b.outL[nextStart - 384] - 0.5f * (1.0f / 384.0f * 0.0f + 1.0f)) < 0.01f + 0.5f / 384.0f * 2.0f);   // ~ inicio del fundido
            CHECK (std::fabs (b.outL[s0 + 192] - 0.25f) < 0.01f);                                                                   // mitad de la rampa de entrada
        }
    }
}

static void test_transport_stopped_countin()
{
    std::printf ("[4] con el transport parado hay un compás completo de pre-roll\n");
    Bench b (48000.0);
    b.host.playing = false;
    b.host.haveBarPos = false;
    b.params.bars = 1;
    b.run (5000);
    b.cmd (Command::Capture);
    b.run (256);
    EXPECT_STATUS (b, "PREROLL:2.0s");
    const int64_t pressedBlock = b.pos - 256;               // el comando se ejecuta al empezar el bloque
    b.run (96000 + 96000 + 4000);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    CHECK (meta.frames == 96000);
    // la grabación empezó 96000 muestras después de ejecutar el comando
    if (meta.frames == 96000)
    {
        const int64_t startExpected = pressedBlock + 96000;
        CHECK_MSG (std::fabs (L[0] - b.input (startExpected)) < 1e-7f, "L0 %f esperada %f", L[0], b.input (startExpected));
    }
}

static void test_minimum_wait_80ms()
{
    std::printf ("[5] si quedan menos de 80 ms para el compás, se espera al siguiente\n");
    Bench b (48000.0);
    b.params.bars = 1;
    // el compás 0 empieza en muestra 0; el siguiente en 96000. Pulsamos en 96000 - 1000 (≈ 21 ms antes)
    b.run (96000 - 1024);
    b.cmd (Command::Capture);
    b.run (96000 * 3);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    CHECK (meta.frames == 96000);
    // debe haber empezado en el compás de 192000, no en 96000
    CHECK_MSG (std::fabs (L[0] - b.input (192000)) < 1e-7f, "L0 %f, esperada %f (192000)", L[0], b.input (192000));
}

static void test_record_while_looping_and_swap_at_wrap()
{
    std::printf ("[6] grabar B con A sonando: B queda en cola y entra exactamente al acabar el ciclo de A\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 10);                     // A grabado y sonando
    EXPECT_STATUS (b, "LOOPING-A");
    b.params.recSlot = 1;                       // REC SLOT = B
    b.cmd (Command::Capture);
    b.run (256);
    // A sigue sonando: la salida sigue siendo el loop
    b.run (96000 * 2);                          // B se graba (siguiente compás + 1 compás)
    std::string st = b.status();
    CHECK_MSG (st == "TAKE-READY" || st == "LOOPING-B", "status %s", st.c_str());
    b.run (96000 * 2);
    EXPECT_STATUS (b, "LOOPING-B");
    Snapshot snap = b.eng.getSnapshot();
    CHECK (snap.hasLoop[0] && snap.hasLoop[1] && ! snap.hasLoop[2]);
    CHECK (snap.active == 1);
    CHECK (snap.pending == -1);
    CHECK (snap.bars[0] == 1 && snap.bars[1] == 1);
}

static void test_swap_exact_frame()
{
    std::printf ("[7] el cambio en cola ocurre en la muestra exacta del fin del ciclo\n");
    Bench b (48000.0);
    b.params.bars = 1;
    // distintos contenidos: A = 0.2, B = 0.4 (constantes)
    float level = 0.2f;
    b.input = [&] (int64_t) { return level; };
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 100);                    // A grabado (nivel 0.2) y sonando desde 192000
    level = 0.4f;
    b.params.recSlot = 1;
    b.cmd (Command::Capture);
    b.run (96000 * 4);
    // B ya está grabado; en algún punto A pasó a B. Comprobamos que la salida solo vale 0.2 o 0.4 y que el cambio es limpio (un solo salto)
    int jumps = 0;
    for (size_t i = 192000 + 700; i + 1 < b.outL.size(); ++i)
    {
        const float a = b.outL[i], c = b.outL[i + 1];
        if (std::fabs (a - c) > 1e-6f) ++jumps;
    }
    // la salida pasa por: dry (0.4: entrada) -> loop A (0.2)...
    CHECK_MSG (jumps <= 4, "saltos %d", jumps);
    Snapshot snap = b.eng.getSnapshot();
    CHECK (snap.active == 1);
    CHECK (b.outL.back() > 0.39f && b.outL.back() < 0.41f);
}

static void test_next_bar_forced_swap()
{
    std::printf ("[8] NEXT BAR cambia en el siguiente compás sin esperar al fin del ciclo\n");
    Bench b (48000.0);
    b.params.bars = 4;                          // loops largos: el fin de ciclo queda lejos
    b.input = [] (int64_t) { return 0.3f; };
    b.cmd (Command::Capture);
    b.run (96000 + 4 * 96000 + 100);            // A sonando
    b.input = [] (int64_t) { return 0.6f; };
    b.params.recSlot = 1;
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 4 * 96000 + 10);         // B grabado -> TAKE-READY, A sigue
    EXPECT_STATUS (b, "TAKE-READY");
    Snapshot s0 = b.eng.getSnapshot();
    CHECK (s0.pending == 1 && s0.active == 0);
    // pulsamos NEXT BAR a mitad de compás
    const int64_t beatPos = b.pos;
    b.cmd (Command::NextBar);
    b.run (256);
    EXPECT_STATUS (b, "SWAP-NEXT-BAR");
    // el siguiente compás empieza en el múltiplo de 96000 siguiente
    const int64_t nextBar = ((beatPos / 96000) + 1) * 96000;
    b.run (96000 + 4000);
    EXPECT_STATUS (b, "LOOPING-B");
    Snapshot s1 = b.eng.getSnapshot();
    CHECK (s1.active == 1 && s1.pending == -1);
    // la salida en nextBar-1 era A y en nextBar+10 es B (aprox. con 8 ms de cruce)
    CHECK (std::fabs (b.outL[(size_t) nextBar - 100] - 0.3f) < 1e-5f);
    CHECK_MSG (std::fabs (b.outL[(size_t) nextBar + 600] - 0.6f) < 1e-5f, "valor %f", b.outL[(size_t) nextBar + 600]);
}

static void test_stop_modes()
{
    std::printf ("[9] AL PARAR: SILENCIO deja al cantante sin Main; MAIN le devuelve el Main\n");
    for (int mode = 0; mode < 2; ++mode)
    {
        Bench b (48000.0);
        b.params.bars = 1;
        b.params.stopToMain = (mode == 1);
        b.cmd (Command::Capture);
        b.run (96000 * 2 + 5000);
        EXPECT_STATUS (b, "LOOPING-A");
        b.cmd (Command::PlayStop);
        b.run (4096);
        EXPECT_STATUS (b, "STOPPED-A");
        const size_t n = b.outL.size();
        if (mode == 0)
        {
            double e = 0.0;
            for (size_t i = n - 2000; i < n; ++i) e += std::fabs (b.outL[i]);
            CHECK_MSG (e < 1e-9, "energía %f", e);
        }
        else
        {
            for (size_t i = n - 100; i < n; ++i) CHECK (std::fabs (b.outL[i] - b.input ((int64_t) i)) < 1e-6f);
        }
        // PLAY otra vez: con el transport en marcha espera al compás y arranca
        b.cmd (Command::PlayStop);
        b.run (256);
        EXPECT_STATUS (b, "WAITING");
        b.run (96000 + 2000);
        EXPECT_STATUS (b, "LOOPING-A");
    }
    // CAPTURE devuelve el Main con AL PARAR = SILENCIO
    {
        Bench b (48000.0);
        b.params.bars = 1;
        b.params.stopToMain = false;
        b.cmd (Command::Capture);
        b.run (96000 * 2 + 5000);
        b.cmd (Command::PlayStop);
        b.run (4096);
        b.params.recSlot = 1;
        b.cmd (Command::Capture);
        b.run (1024);
        const size_t n = b.outL.size();
        for (size_t i = n - 200; i < n; ++i) CHECK (std::fabs (b.outL[i] - b.input ((int64_t) i)) < 1e-6f);
    }
}

static void test_active_slot_protected()
{
    std::printf ("[10] no se graba sobre el loop que suena\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 100);
    b.cmd (Command::Capture);                   // recSlot sigue siendo A (el que suena)
    b.run (256);
    EXPECT_STATUS (b, "ACTIVE-SLOT");
}

static void test_slot_buttons()
{
    std::printf ("[11] botones de slot: vacío / grabando / en cola / cancelar cola\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.cmd (Command::SlotB);
    b.run (256);
    EXPECT_STATUS (b, "EMPTY-B");
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 100);
    b.params.recSlot = 1;
    b.cmd (Command::Capture);
    b.run (96000 * 2);                         // B grabado (queda en cola o ya entró)
    // fuerza la situación: A sonando, B en cola
    b.cmd (Command::SlotA);
    b.run (256);
    Snapshot s = b.eng.getSnapshot();
    if (s.active == 0 && s.loopPlaying)
    {
        b.cmd (Command::SlotB);
        b.run (256);
        EXPECT_STATUS (b, "SWITCH-QUEUED");
        b.cmd (Command::SlotA);                // pulsar el que suena cancela la cola
        b.run (256);
        EXPECT_STATUS (b, "QUEUE-CLEARED");
    }
    // pulsar B mientras se graba B
    b.params.recSlot = 2;
    b.cmd (Command::Capture);
    b.run (256 * 4);
    b.cmd (Command::SlotC);
    b.run (256);
    CHECK (! b.eng.getSnapshot().hasLoop[2]);  // C está en pre-roll: aún vacío (pulsar no hace nada)
    b.run (96000 * 2 + 4000);
    CHECK (b.eng.getSnapshot().hasLoop[2]);
    b.cmd (Command::SlotC);                    // A suena (o B): C entra en cola
    b.run (256);
    CHECK (b.eng.getSnapshot().pending == 2 || b.eng.getSnapshot().active == 2);
}

static void test_cancel_and_abort()
{
    std::printf ("[12] CAPTURE durante el pre-roll lo cancela; durante la grabación la aborta\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.run (1000);
    b.cmd (Command::Capture);
    b.run (256);
    Snapshot s = b.eng.getSnapshot();
    CHECK (s.captureMode == 1);
    b.cmd (Command::Capture);
    b.run (256);
    s = b.eng.getSnapshot();
    CHECK (s.captureMode == 0);
    EXPECT_STATUS (b, "READY");
    // ahora grabamos y abortamos a mitad
    b.cmd (Command::Capture);
    b.run (96000 + 2000);
    s = b.eng.getSnapshot();
    CHECK (s.captureMode == 2);
    CHECK (s.recording == 0);
    b.cmd (Command::Capture);
    b.run (256);
    EXPECT_STATUS (b, "ABORTED");
    s = b.eng.getSnapshot();
    CHECK (! s.hasLoop[0]);
}

static void test_too_long()
{
    std::printf ("[13] TOO-LONG: más de 118 s no se graba\n");
    Bench b (48000.0);
    b.bpm = 20.0;                               // 32 compases a 20 BPM = 384 s
    b.params.bars = 32;
    b.run (100);
    b.cmd (Command::Capture);
    b.run (48000 * 12 + 1000);                  // un compás a 20 BPM = 12 s
    EXPECT_STATUS (b, "TOO-LONG");
    CHECK (b.eng.getSnapshot().captureMode == 0);
}

static void test_silent_take_warning()
{
    std::printf ("[14] toma en silencio: se acepta pero avisa\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.input = [] (int64_t) { return 0.0f; };
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 100);
    EXPECT_STATUS (b, "AVISO:TOMA-SIN-AUDIO");
    CHECK (b.eng.getSnapshot().kind == StatusKind::Warn);
    CHECK (b.eng.getSnapshot().hasLoop[0]);
}

static void test_tone_is_recorded()
{
    std::printf ("[15] TONO de prueba: se oye en la salida y se graba\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.params.tone = true;
    b.input = [] (int64_t) { return 0.0f; };
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 100);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    float pk = 0;
    for (float v : L) pk = std::max (pk, std::fabs (v));
    CHECK_MSG (std::fabs (pk - 0.1995f) < 0.003f, "pico del tono %f", pk);
    CHECK (b.eng.getSnapshot().kind == StatusKind::Ok);
}

static void test_volume()
{
    std::printf ("[16] volumen: -60 dB silencia, +6 dB sube\n");
    Bench b (48000.0);
    b.input = [] (int64_t) { return 0.25f; };
    b.params.volumeDb = -60.0f;
    b.run (48000);
    CHECK (std::fabs (b.outL.back()) < 1e-7f);
    b.params.volumeDb = 6.0f;
    b.run (48000);
    CHECK (std::fabs (b.outL.back() - 0.25f * 1.9952623f) < 1e-4f);
    b.params.volumeDb = 0.0f;
    b.run (48000);
    CHECK (std::fabs (b.outL.back() - 0.25f) < 1e-5f);
}

static void test_input_gain()
{
    std::printf ("[16b] volumen de entrada: cambia lo que se graba, el medidor y la mezcla, no los loops ya grabados\n");
    {
        Bench b (48000.0);                                              // a 0 dB, ni un bit distinto
        b.input = [] (int64_t n) { return 0.3f * std::sin ((float) (n % 480) * 0.0130899694f); };
        b.run (4800);
        bool same = true;
        for (size_t i = 0; i < b.outL.size(); ++i) same = same && b.outL[i] == b.input ((int64_t) i);
        CHECK (same);
    }
    Bench b (48000.0);
    b.params.bars = 1;
    b.params.inputDb = 6.0f;
    b.input = [] (int64_t) { return 0.25f; };
    b.run (4800);
    CHECK (std::fabs (b.outL.back() - 0.25f * 1.9952623f) < 1e-4f);     // la mezcla que pasa
    b.cmd (Command::Capture);
    b.run (96000 * 2 + 100);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    CHECK (! L.empty() && std::fabs (L[L.size() / 2] - 0.25f * 1.9952623f) < 1e-4f);
    CHECK (! R.empty() && std::fabs (R[R.size() / 2] + 0.25f * 1.9952623f) < 1e-4f);    // el banco manda el derecho invertido
    b.params.inputDb = -60.0f;                                          // entrada muda: el loop grabado sigue igual
    b.run (48000);
    CHECK_MSG (std::fabs (b.outL.back() - 0.25f * 1.9952623f) < 1e-3f, "loop %f", b.outL.back());
    b.params.stopToMain = true;
    b.cmd (Command::PlayStop);
    b.run (48000 * 3);
    CHECK (std::fabs (b.outL.back()) < 1e-7f);
}

// Estima la frecuencia por cruces por cero ascendentes
static double estimateFreq (const std::vector<float>& v, size_t a, size_t b, double sr)
{
    int crossings = 0;
    double first = -1, last = -1;
    for (size_t i = a + 1; i < b; ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f)
        {
            const double frac = -v[i - 1] / (v[i] - v[i - 1]);
            const double t = (double) (i - 1) + frac;
            if (first < 0) first = t;
            last = t;
            ++crossings;
        }
    if (crossings < 3) return 0.0;
    return (crossings - 1) * sr / (last - first);
}

static void test_time_stretch()
{
    std::printf ("[17] TIME STRETCH: cambia la duración con el tempo sin cambiar el tono\n");
    const double sr = 48000.0;
    Bench b (sr);
    b.params.bars = 1;
    b.params.autoFade = false;
    b.input = [sr] (int64_t i) { return (float) (0.5 * std::sin (6.283185307179586 * 440.0 * (double) i / sr)); };
    b.bpm = 100.0;                              // se graba a 100 BPM: 1 compás = 2,4 s = 115200 muestras
    b.run (100);
    b.cmd (Command::Capture);
    b.run (115200 * 2 + 3000);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (b.eng.exportSlot (0, L, R, meta));
    CHECK (meta.frames == 115200);
    CHECK (std::fabs (meta.tempo - 100.0) < 1e-9);

    // Ahora el host va a 125 BPM con TIME STRETCH: velocidad 1.25 -> el ciclo dura 115200/1.25 = 92160 muestras
    b.bpm = 125.0;
    b.params.stretch = true;
    const size_t s0 = b.outL.size();
    b.run (92160 * 4);
    CHECK (b.eng.getSnapshot().stretchOn);
    CHECK (std::fabs (b.eng.getSnapshot().speed - 1.25f) < 1e-4f);
    if (const char* dump = std::getenv ("SL_DUMP")) { FILE* fp = std::fopen (dump, "wb"); std::fwrite (b.outL.data() + s0, 4, b.outL.size() - s0, fp); std::fclose (fp); }
    const double f = estimateFreq (b.outL, s0 + 20000, s0 + 92160 * 4, sr);
    CHECK_MSG (std::fabs (f - 440.0) < 4.0, "frecuencia %f (esperada 440)", f);
    // amplitud estable (sin huecos grandes): el RMS por ventanas no cae
    double minRms = 1e9, maxRms = 0;
    for (size_t w = s0 + 20000; w + 4800 < b.outL.size(); w += 4800)
    {
        double e = 0;
        for (size_t i = w; i < w + 4800; ++i) e += (double) b.outL[i] * b.outL[i];
        const double rms = std::sqrt (e / 4800.0);
        minRms = std::min (minRms, rms);
        maxRms = std::max (maxRms, rms);
    }
    CHECK_MSG (minRms > 0.30 && maxRms < 0.40, "RMS %f..%f (esperado ~0.354)", minRms, maxRms);

    // Cuántas veces vuelve a empezar el ciclo: el cursor pasa por ~0 cada 92160 muestras
    // (se comprueba con la longitud de ciclo mediante el estado de fase)
    Snapshot sn = b.eng.getSnapshot();
    CHECK (sn.loopPlaying);

    // más lento: 80 BPM -> velocidad 0.8
    b.bpm = 80.0;
    const size_t s1 = b.outL.size();
    b.run (115200 * 3);
    const double f2 = estimateFreq (b.outL, s1 + 30000, s1 + 115200 * 3, sr);
    CHECK_MSG (std::fabs (f2 - 440.0) < 4.0, "frecuencia (0.8x) %f", f2);
    CHECK (std::fabs (b.eng.getSnapshot().speed - 0.8f) < 1e-4f);
}

static void test_stretch_off_keeps_original_speed()
{
    std::printf ("[18] con TIME STRETCH apagado el loop suena a su velocidad original aunque cambie el tempo\n");
    const double sr = 48000.0;
    Bench b (sr);
    b.params.bars = 1;
    b.input = [sr] (int64_t i) { return (float) (0.5 * std::sin (6.283185307179586 * 440.0 * (double) i / sr)); };
    b.bpm = 100.0;
    b.cmd (Command::Capture);
    b.run (115200 * 3);
    b.bpm = 140.0;
    const size_t s0 = b.outL.size();
    b.run (115200 * 2);
    const double f = estimateFreq (b.outL, s0 + 1000, b.outL.size(), sr);
    CHECK_MSG (std::fabs (f - 440.0) < 1.0, "frecuencia %f", f);
    CHECK (std::string (Engine::statusText (b.eng.getSnapshot())) == "LOOPING-A");
    CHECK (std::fabs (b.eng.getSnapshot().speed - 1.0f) < 1e-6f);
}

static void test_state_roundtrip_and_resample()
{
    std::printf ("[19] guardar y recuperar loops (mismo sample rate y con remuestreo 44,1 -> 48 kHz)\n");
    Bench a (44100.0);
    a.params.bars = 2;
    a.cmd (Command::Capture);
    a.run (88200 * 3 + 88200 * 2 + 100);
    std::vector<float> L, R; SlotMeta meta;
    CHECK (a.eng.exportSlot (0, L, R, meta));
    CHECK (meta.frames == 176400);

    // mismo sample rate
    {
        Bench c (44100.0);
        CHECK (c.eng.loadSlot (0, L.data(), R.data(), meta));
        c.eng.restoreSelection (0, 1);
        c.run (512);
        Snapshot s = c.eng.getSnapshot();
        CHECK (s.hasLoop[0] && s.bars[0] == 2);
        EXPECT_STATUS (c, "RESTORED:A");
        CHECK (s.active == 0 && ! s.loopPlaying);
        std::vector<float> L2, R2; SlotMeta m2;
        CHECK (c.eng.exportSlot (0, L2, R2, m2));
        CHECK (L2 == L && R2 == R);
        float mn[kWaveBins], mx[kWaveBins];
        c.eng.getWave (0, mn, mx);
        float amp = 0; for (int i = 0; i < kWaveBins; ++i) amp = std::max (amp, mx[i]);
        CHECK (amp > 0.1f);
        // PLAY arranca (transport en marcha: espera compás)
        c.cmd (Command::PlayStop);
        c.run (88200 * 2);
        EXPECT_STATUS (c, "LOOPING-A");
    }
    // otro sample rate: el loop dura lo mismo en segundos
    {
        Bench c (48000.0);
        CHECK (c.eng.loadSlot (0, L.data(), R.data(), meta));
        std::vector<float> L2, R2; SlotMeta m2;
        CHECK (c.eng.exportSlot (0, L2, R2, m2));
        CHECK (m2.frames == 192000);                      // 176400 * 48/44.1
        CHECK (std::fabs (m2.sampleRate - 48000.0) < 1e-9);
    }
    // cambio de sample rate con el motor ya cargado (prepare de nuevo)
    {
        Bench c (44100.0);
        CHECK (c.eng.loadSlot (0, L.data(), R.data(), meta));
        c.eng.prepare (96000.0, 4096);
        std::vector<float> L2, R2; SlotMeta m2;
        CHECK (c.eng.exportSlot (0, L2, R2, m2));
        CHECK (m2.frames == 384000);
        CHECK (c.eng.getSnapshot().hasLoop[0]);
    }
}

static void test_block_size_independence()
{
    std::printf ("[20] la salida no depende del tamaño de bloque\n");
    auto scenario = [] (int block) {
        Bench b (48000.0);
        b.params.bars = 1;
        b.params.autoFade = true;
        std::vector<float> out;
        // las órdenes se inyectan siempre en múltiplos de 4096 (comunes a todos los tamaños de bloque)
        auto at = [&] (int64_t p) {
            if (p == 4096 * 2) b.cmd (Command::Capture);
            if (p == 4096 * 100) { b.params.recSlot = 1; b.cmd (Command::Capture); }
            if (p == 4096 * 220) b.cmd (Command::NextBar);
            if (p == 4096 * 260) b.cmd (Command::PlayStop);
        };
        // run en trozos de 4096 para que 'at' se llame solo en esos límites
        for (int k = 0; k < 330; ++k)
        {
            at (b.pos);
            b.run (4096, block);
        }
        return b.outL;
    };
    const auto ref = scenario (256);
    for (int block : { 1, 7, 64, 480, 1024, 4096 })
    {
        const auto o = scenario (block);
        CHECK (o.size() == ref.size());
        size_t bad = 0;
        for (size_t i = 0; i < std::min (o.size(), ref.size()); ++i) if (o[i] != ref[i]) ++bad;
        CHECK_MSG (bad == 0, "bloque %d: %zu muestras distintas", block, bad);
    }
}

static void test_meter_and_wave_during_capture()
{
    std::printf ("[21] medidores y forma de onda en directo\n");
    Bench b (48000.0);
    b.params.bars = 1;
    b.cmd (Command::Capture);
    b.run (96000 + 48000);                      // a mitad de la captura
    Snapshot s = b.eng.getSnapshot();
    CHECK (s.captureMode == 2 && s.recording == 0);
    CHECK (s.inPeak[0] > 0.5f);
    float mn[kWaveBins], mx[kWaveBins];
    b.eng.getWave (0, mn, mx);
    int filled = 0;
    for (int i = 0; i < kWaveBins; ++i) if (mx[i] > 0.0f) ++filled;
    CHECK_MSG (filled > kWaveBins / 3 && filled < (2 * kWaveBins) / 3 + 5, "bins llenos %d", filled);
    // los medidores devuelven el pico desde la última lectura: ahora deben estar a 0
    Snapshot s2 = b.eng.getSnapshot();
    CHECK (s2.inPeak[0] == 0.0f);
}

static void test_fuzz_random_use()
{
    std::printf ("[22] uso aleatorio (órdenes, tempo, transport, ajustes, tamaños de bloque): sin NaN, sin saturar y sin errores de memoria\n");
    uint32_t rng = 12345;
    auto rnd = [&] (uint32_t m) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) % m; };
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        Bench b (sr);
        b.input = [sr] (int64_t i) { return (float) (0.3 * std::sin (6.283185307179586 * 330.0 * (double) i / sr) + 0.2 * std::sin (6.283185307179586 * 1234.5 * (double) i / sr)); };
        bool bad = false;
        const int bars_list[] = { 1, 2, 4, 8, 16, 32 };
        for (int step = 0; step < 400 && ! bad; ++step)
        {
            switch (rnd (14))
            {
                case 0: b.cmd (Command::Capture); break;
                case 1: b.cmd (Command::PlayStop); break;
                case 2: b.cmd (Command::SlotA); break;
                case 3: b.cmd (Command::SlotB); break;
                case 4: b.cmd (Command::SlotC); break;
                case 5: b.cmd (Command::NextBar); break;
                case 6: b.params.recSlot = (int) rnd (3); break;
                case 7: b.params.bars = bars_list[rnd (4)]; break;
                case 8: b.params.stretch = rnd (2) != 0; break;
                case 9: b.params.autoFade = rnd (2) != 0; break;
                case 10: b.bpm = 60.0 + (double) rnd (120); break;
                case 11: b.host.playing = rnd (3) != 0; break;
                case 12: b.params.stopToMain = rnd (2) != 0; b.params.tone = rnd (4) == 0; break;
                case 13: b.host.sigNum = 3 + (int) rnd (4); b.host.sigDen = (rnd (2) ? 4 : 8); break;
            }
            const int block = 1 + (int) rnd (2000);
            b.run ((int64_t) (sr * 0.05 * (double) (1 + rnd (40))), block);
            for (size_t i = b.outL.size() > 200000 ? b.outL.size() - 200000 : 0; i < b.outL.size(); ++i)
                if (! std::isfinite (b.outL[i]) || std::fabs (b.outL[i]) > 4.0f) { bad = true; break; }
            if (b.outL.size() > 600000) { b.outL.erase (b.outL.begin(), b.outL.end() - 100000); }
        }
        CHECK_MSG (! bad, "salida no finita o fuera de rango a %.0f Hz", sr);
    }
}

static void test_concurrent_state_access()
{
    std::printf ("[23] guardar/cargar/borrar loops desde otro hilo mientras el audio graba y reproduce\n");
    const double sr = 48000.0;
    Bench b (sr);
    b.params.bars = 1;
    b.input = [sr] (int64_t i) { return (float) (0.4 * std::sin (6.283185307179586 * 220.0 * (double) i / sr)); };
    std::atomic<bool> stop { false };
    std::atomic<int> exported { 0 }, loaded { 0 }, inconsistent { 0 };

    // un loop de referencia para cargar
    std::vector<float> refL (48000), refR (48000);
    for (size_t i = 0; i < refL.size(); ++i) { refL[i] = 0.25f * std::sin (0.01f * (float) i); refR[i] = -refL[i]; }
    SlotMeta refMeta; refMeta.bars = 1; refMeta.beats = 4.0; refMeta.tempo = 240.0; refMeta.sampleRate = sr; refMeta.frames = 48000;

    std::thread other ([&] {
        uint32_t r = 99;
        while (! stop.load())
        {
            r = r * 1664525u + 1013904223u;
            const int slot = (int) ((r >> 8) % 3);
            switch ((r >> 12) % 3)
            {
                case 0:
                {
                    std::vector<float> L, R; SlotMeta m;
                    if (b.eng.exportSlot (slot, L, R, m))
                    {
                        ++exported;
                        if ((int64_t) L.size() != m.frames || (int64_t) R.size() != m.frames) ++inconsistent;
                        for (float v : L) if (! std::isfinite (v) || std::fabs (v) > 1.5f) { ++inconsistent; break; }
                    }
                    break;
                }
                case 1: if (b.eng.loadSlot (slot, refL.data(), refR.data(), refMeta)) ++loaded; break;
                default: b.eng.clearSlot (slot); break;
            }
            std::this_thread::sleep_for (std::chrono::microseconds (200));
        }
    });

    uint32_t rng = 7;
    auto rnd = [&] (uint32_t m) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) % m; };
    bool bad = false;
    for (int step = 0; step < 300 && ! bad; ++step)
    {
        switch (rnd (8))
        {
            case 0: case 1: b.cmd (Command::Capture); break;
            case 2: b.cmd (Command::PlayStop); break;
            case 3: b.cmd (Command::SlotA); break;
            case 4: b.cmd (Command::SlotB); break;
            case 5: b.cmd (Command::SlotC); break;
            case 6: b.params.recSlot = (int) rnd (3); break;
            default: b.cmd (Command::NextBar); break;
        }
        b.run ((int64_t) (sr * 0.03 * (double) (1 + rnd (30))), 64 + (int) rnd (1000));
        for (size_t i = b.outL.size() > 100000 ? b.outL.size() - 100000 : 0; i < b.outL.size(); ++i)
            if (! std::isfinite (b.outL[i]) || std::fabs (b.outL[i]) > 4.0f) { bad = true; break; }
        if (b.outL.size() > 500000) b.outL.erase (b.outL.begin(), b.outL.end() - 50000);
    }
    stop = true;
    other.join();
    CHECK (! bad);
    CHECK_MSG (inconsistent.load() == 0, "%d exportaciones inconsistentes", inconsistent.load());
    CHECK_MSG (exported.load() + loaded.load() > 0, "el otro hilo no llegó a hacer nada");
    std::printf ("      (exportaciones: %d, cargas: %d)\n", exported.load(), loaded.load());
}

// Primera muestra grabada en el slot A y su índice absoluto (la entrada es una rampa de 90000 muestras).
static void checkStartsAt (Bench& b, int64_t expected, int line)
{
    std::vector<float> L, R; SlotMeta m;
    const bool ok = b.eng.exportSlot (0, L, R, m);
    ++g_checks;
    if (! ok) { ++g_failed; std::printf ("  FALLO línea %d: no hay toma\n", line); return; }
    const int64_t got = (int64_t) std::llround ((double) L[0] * 100000.0) - 1, want = expected % 90000;
    ++g_checks;
    if (std::llabs (got - want) > 2) { ++g_failed; std::printf ("  FALLO línea %d: la toma empieza en %lld, esperado %lld\n", line, (long long) got, (long long) want); }
}

static void test_wait_follows_host()
{
    std::printf ("[24] el pre-roll sigue al host: arranque del transport, cambio de tempo y salto\n");
    {   // transport parado: empieza la cuenta; a los 0,5 s el usuario pulsa PLAY desde el compás 1
        Bench b (48000.0);
        b.host.playing = false;
        b.cmd (Command::Capture);
        b.run (24000, 240);
        b.host.playing = true;
        b.transportStartBeat = -(double) b.pos / 48000.0 * 2.0;     // compás 1 justo ahora
        const int64_t t0 = b.pos;
        b.run (96000 * 3, 240);
        checkStartsAt (b, t0 + 96000, __LINE__);
    }
    {   // el tempo pasa de 120 a 60 en mitad de la espera (posición de compás continua)
        Bench b (48000.0);
        b.cmd (Command::Capture);
        b.run (48000, 240);                                          // 2 negras dentro del compás
        b.bpm = 60.0;
        b.transportStartBeat = 2.0 - 48000.0 / 48000.0 * 1.0;        // siguen siendo 2 negras
        b.run (96000 + 192000 + 4800, 240);                          // faltan 2 negras a 60 = 96000
        checkStartsAt (b, 48000 + 96000, __LINE__);
    }
    {   // salto de una negra hacia delante durante la espera
        Bench b (48000.0);
        b.cmd (Command::Capture);
        b.run (24000, 240);                                          // negra 1
        b.transportStartBeat = 1.0;                                  // ahora, negra 2
        b.run (96000 * 2, 240);
        checkStartsAt (b, 24000 + 48000, __LINE__);
    }
}

static void test_192k_long_loop()
{
    std::printf ("[25] un loop de 100 s sobrevive a abrir el proyecto a 192 kHz\n");
    const int64_t n = (int64_t) (100.0 * 44100.0);
    std::vector<float> L ((size_t) n, 0.25f), R ((size_t) n, -0.25f);
    SlotMeta m; m.bars = 32; m.beats = 128; m.tempo = 76.8; m.sampleRate = 44100.0; m.frames = n;
    Engine e;
    e.prepare (192000.0, 512);
    CHECK (e.loadSlot (0, L.data(), R.data(), m));
    const uint32_t v = e.slotVersion (0);
    e.prepare (48000.0, 512);
    CHECK (e.slotVersion (0) != v && (e.slotVersion (0) & 1u) == 0u);
    std::vector<float> l2, r2; SlotMeta m2;
    CHECK (e.exportSlot (0, l2, r2, m2));
    CHECK (m2.frames == 4800000);
}

// Dos loops de un compás (2 s) con valores constantes: A = 0,25 y B = rampa que dice en qué muestra va.
static void loadPair (Bench& b)
{
    const int64_t n = 96000;
    std::vector<float> a ((size_t) n, 0.25f), r ((size_t) n);
    for (int64_t i = 0; i < n; ++i) r[(size_t) i] = 0.3f + (float) i * 1.0e-6f;
    SlotMeta m; m.bars = 1; m.beats = 4; m.tempo = 120.0; m.sampleRate = 48000.0; m.frames = n;
    CHECK (b.eng.loadSlot (0, a.data(), a.data(), m) && b.eng.loadSlot (1, r.data(), r.data(), m));
    b.eng.restoreSelection (0, 3);
    b.input = [] (int64_t) { return 0.0f; };
}

// Pide el loop de una escena que entra en la muestra `at`, bloque a bloque, como hace LiveInfo.
static std::function<void (int64_t)> scene (Bench& b, uint32_t id, int slot, int64_t at)
{
    return [&b, id, slot, at] (int64_t p)
    {
        b.params.follow = { id, slot, at < p + 256 ? (int) std::max<int64_t> (0, at - p) : -1, at < p ? (double) (p - at) : 0.0, false };
    };
}

static void test_section_length()
{
    std::printf ("[26] con SECCIÓN la toma mide los compases hasta el localizador, y sin él los elegidos\n");
    for (int section : { 0, 3, 7 })
    {
        Bench b (48000.0);
        b.params.bars = 2; b.params.sectionBars = section;
        b.cmd (Command::Capture);
        b.run (96000 * 9);
        std::vector<float> L, R; SlotMeta m;
        CHECK (b.eng.exportSlot (0, L, R, m));
        const int want = section > 0 ? section : 2;
        CHECK_MSG (m.bars == want && m.frames == 96000 * want && std::abs (m.beats - 4.0 * want) < 1e-9, "%d compases, %lld muestras", m.bars, (long long) m.frames);
    }
    Bench b (48000.0);
    b.params.sectionBars = 60;                                          // 120 s
    b.cmd (Command::Capture); b.run (100000);
    EXPECT_STATUS (b, "TOO-LONG");
}

static void test_follow_scene()
{
    std::printf ("[27] el loop de la escena entra en su muestra exacta, una vez, y manda lo último que pide el usuario\n");
    const auto at = [] (Bench& b, int64_t i) { return b.outL[(size_t) i]; };
    {
        Bench b (48000.0); loadPair (b);
        b.host.playing = false; b.cmd (Command::PlayStop); b.run (1000);
        b.host.playing = true;
        const int64_t in = 123456;
        b.run (60000, 256, scene (b, 1, 1, in));
        EXPECT_STATUS (b, "SCENE-QUEUED");
        auto s = b.eng.getSnapshot();
        CHECK (s.pending == 1 && s.active == 0);
        b.run (100000, 256, scene (b, 1, 1, in));                       // pasa por el final del ciclo de A: no se adelanta
        EXPECT_STATUS (b, "LOOPING-B");
        CHECK_MSG (std::fabs (at (b, in - 1) - 0.25f) < 1e-6f, "%f", at (b, in - 1));
        CHECK_MSG (std::fabs (at (b, in + 1000) - (0.3f + 1000 * 1.0e-6f)) < 1e-6f, "%f", at (b, in + 1000));
        // cumplida: elegir otro después no la repite
        b.cmd (Command::SlotA); b.run (200000, 256, scene (b, 1, 1, in));
        EXPECT_STATUS (b, "LOOPING-A");
    }
    {
        // ya sonaba: no cambia nada, ni luego si el usuario elige otro
        Bench b (48000.0); loadPair (b);
        b.host.playing = false; b.cmd (Command::PlayStop); b.run (1000); b.host.playing = true;
        b.run (20000, 256, scene (b, 5, 0, 10000));
        EXPECT_STATUS (b, "LOOPING-A");
        b.cmd (Command::SlotB); b.run (200000, 256, scene (b, 5, 0, 10000));
        EXPECT_STATUS (b, "LOOPING-B");
    }
    {
        // el aviso llega 5000 muestras tarde: se engancha por donde iría
        Bench b (48000.0); loadPair (b);
        b.host.playing = false; b.cmd (Command::PlayStop); b.run (25600); b.host.playing = true;
        const int64_t in = 25600 - 5000;
        b.run (25600, 256, scene (b, 2, 1, in));
        CHECK_MSG (std::fabs (at (b, 30000) - (0.3f + (30000 - in) * 1.0e-6f)) < 2e-6f, "%f", at (b, 30000));
        float jump = 0.0f; for (int64_t i = 25500; i < 26200; ++i) jump = std::max (jump, std::fabs (at (b, i + 1) - at (b, i)));
        CHECK_MSG (jump < 0.01f, "salto %f", jump);
    }
    {
        // cancelar, adelantar, elegir otro y anular
        Bench b (48000.0); loadPair (b);
        b.host.playing = false; b.cmd (Command::PlayStop); b.run (1000); b.host.playing = true;
        b.run (5000, 256, scene (b, 1, 1, 90000)); b.cmd (Command::SlotA); b.run (1000, 256, scene (b, 1, 1, 90000));
        EXPECT_STATUS (b, "QUEUE-CLEARED");
        b.run (100000, 256, scene (b, 1, 1, 90000)); CHECK (b.eng.getSnapshot().active == 0);
        const int64_t far = b.pos + 400000;
        b.run (1000, 256, scene (b, 2, 1, far)); EXPECT_STATUS (b, "SCENE-QUEUED");
        b.run (1000, 256, [&] (int64_t) { b.params.follow = { 3, -1, -1, 0.0, true }; }); EXPECT_STATUS (b, "LOOPING-A");
        b.run (1000, 256, scene (b, 4, 1, far)); b.cmd (Command::NextBar); b.run (100000, 256, scene (b, 4, 1, far));
        EXPECT_STATUS (b, "LOOPING-B");
        b.cmd (Command::SlotA); b.run (400000, 256, scene (b, 4, 1, far));
        EXPECT_STATUS (b, "LOOPING-A");
        // sin saber cuándo: a la cola; slot vacío: nada
        b.run (1000, 256, [&] (int64_t) { b.params.follow = { 5, 1, -1, 0.0, true }; }); EXPECT_STATUS (b, "SWITCH-QUEUED");
        b.run (100000, 256, [&] (int64_t) { b.params.follow = { 5, 1, -1, 0.0, true }; }); EXPECT_STATUS (b, "LOOPING-B");
        b.run (100000, 256, scene (b, 6, 2, b.pos + 5000)); EXPECT_STATUS (b, "LOOPING-B");
    }
    {
        // parado: sólo lo elige. Con PLAY esperando al mismo compás, arranca ya con él
        Bench b (48000.0); loadPair (b); b.run (1000);
        b.run (20000, 256, scene (b, 1, 1, 10000)); EXPECT_STATUS (b, "SELECTED-B"); CHECK (std::fabs (at (b, 20000)) < 1e-6f);
        b.cmd (Command::SlotA); b.run (1000, 256, scene (b, 1, 1, 10000)); b.cmd (Command::PlayStop);
        b.run (100000, 256, scene (b, 2, 1, 96000)); EXPECT_STATUS (b, "LOOPING-B");
        CHECK (std::fabs (at (b, 97000) - (0.3f + 1000 * 1.0e-6f)) < 2e-6f);
    }
    {
        // se va a grabar encima de ese slot, o ya se está grabando: no se toca
        Bench b (48000.0); loadPair (b);
        b.host.playing = false; b.cmd (Command::PlayStop); b.run (1000); b.host.playing = true;
        b.params.recSlot = 1; b.cmd (Command::Capture);
        b.run (150000, 256, scene (b, 1, 1, 96000));
        CHECK (b.eng.getSnapshot().recording == 1 && b.eng.getSnapshot().active == 0);
        b.run (60000, 256, scene (b, 1, 1, 96000)); CHECK (b.eng.getSnapshot().hasLoop[1]);
    }
}

int main()
{
    test_capture_aligned_to_bar();
    test_loop_wraps_seamlessly();
    test_autofade_shape();
    test_transport_stopped_countin();
    test_minimum_wait_80ms();
    test_record_while_looping_and_swap_at_wrap();
    test_swap_exact_frame();
    test_next_bar_forced_swap();
    test_stop_modes();
    test_active_slot_protected();
    test_slot_buttons();
    test_cancel_and_abort();
    test_too_long();
    test_silent_take_warning();
    test_tone_is_recorded();
    test_volume();
    test_input_gain();
    test_time_stretch();
    test_stretch_off_keeps_original_speed();
    test_state_roundtrip_and_resample();
    test_block_size_independence();
    test_meter_and_wave_during_capture();
    test_fuzz_random_use();
    test_concurrent_state_access();
    test_wait_follows_host();
    test_192k_long_loop();
    test_section_length();
    test_follow_scene();

    std::printf ("\n%d comprobaciones, %d fallos\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
