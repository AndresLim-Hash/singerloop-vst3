// Singer Loop — motor de audio (sin dependencias de JUCE).
//
// Port nativo de la lógica del dispositivo Max for Live "Singer Loop" (Beta 2.2, build 2.2.4):
// 3 slots estéreo A/B/C, captura que siempre empieza en la entrada de un compás (pre-roll),
// reproducción independiente del transport, cambio de slot al acabar el ciclo o en NEXT BAR,
// AUTO FADE, TIME STRETCH, AL PARAR (silencio / main), TONO de prueba y volumen.
//
// Hilos:
//   - processBlock() y todo lo marcado "audio" lo llama el hilo de audio.
//   - postCommand(), getSnapshot(), getWave(), exportSlot(), loadSlot() son para el hilo de interfaz/estado.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Stretcher.h"

namespace sl {

constexpr int kSlots = 3;
constexpr int kWaveBins = 800;
constexpr double kMaxCaptureSeconds = 118.0;     // igual que el dispositivo Max for Live
constexpr int64_t kMaxSlotFrames = 22656000;     // tope de memoria por slot: 118 s a 192 kHz

enum class Command : int { Capture = 0, PlayStop, SlotA, SlotB, SlotC, NextBar };
constexpr int kNumCommands = 6;

enum class StatusCode : uint8_t
{
    Ready = 0, Preroll, Capturing, Looping, Stopped, Selected, TakeReady, SwitchQueued, SwapNextBar,
    Waiting, QueueCleared, Restored,
    // avisos
    EmptySlot, RecSlot, ActiveSlot, NoLoop, NoPendingLoop, NoOtherLoop, Aborted, TooLong, SilentTake,
    SceneQueued                     // normal: el loop de la escena lanzada entrará con ella
};

enum class StatusKind { Ok, Warn, Error };

struct HostInfo
{
    bool playing = false;           // el transport del host está en marcha
    bool haveTempo = false;
    double bpm = 120.0;
    int sigNum = 4, sigDen = 4;
    bool haveBarPos = false;        // beatsIntoBar es válido
    double beatsIntoBar = 0.0;      // negras desde el inicio del compás, al principio del bloque
};

/** El loop de la escena que se ha lanzado en Live. Cada petición (`id`) se cumple una vez. */
struct Follow
{
    uint32_t id = 0;
    int slot = -1;                  // -1: nada que seguir
    int frame = -1;                 // muestra de este bloque en que entra la escena; -1: todavía no
    double late = 0.0;              // muestras que hace que entró, si el aviso llegó tarde: el loop se engancha por donde iría
    bool queue = false;             // no se sabe cuándo entró: a la cola, como al pulsar su botón
};

struct Params
{
    int bars = 1;                   // 1, 2, 4, 8, 16, 32
    int sectionBars = 0;            // compases hasta el localizador siguiente; 0: los de `bars`
    Follow follow;
    int recSlot = 0;                // 0..2
    bool autoFade = true;
    bool stretch = false;
    bool stopToMain = false;        // false = AL PARAR: SILENCIO
    bool tone = false;
    float toneHz = 220.0f;          // con MASTER LINK, la tónica del proyecto
    float volumeDb = 0.0f;          // -60..+6, todo lo que sale
    float inputDb = 0.0f;           // -60..+12, lo que entra: cambia lo que se graba y la mezcla que pasa
};

struct SlotMeta
{
    int bars = 0;
    double beats = 0.0;             // negras que dura el loop
    double tempo = 120.0;           // BPM con el que se grabó
    double sampleRate = 48000.0;
    int64_t frames = 0;
};

struct Snapshot
{
    StatusCode status = StatusCode::Ready;
    int statusSlot = 0;
    int statusValue = 0;
    StatusKind kind = StatusKind::Ok;
    int captureMode = 0;            // 0 reposo, 1 pre-roll (parpadea), 2 grabando
    bool playOn = false;            // botón PLAY/STOP en verde (suena o espera)
    bool hasLoop[kSlots] = { false, false, false };
    int bars[kSlots] = { 0, 0, 0 };
    float seconds[kSlots] = { 0, 0, 0 };    // duración y tempo de grabación de cada loop
    float tempo[kSlots] = { 0, 0, 0 };
    int active = -1, pending = -1, recording = -1;
    bool loopPlaying = false;
    float phase[kSlots] = { 0, 0, 0 };
    double bpm = 120.0;
    bool haveTempo = false;
    bool stretchOn = false;
    float speed = 1.0f;
    float inPeak[2] = { 0, 0 };
    float outPeak[2] = { 0, 0 };
};

class Engine
{
public:
    Engine();
    ~Engine();

    Engine (const Engine&) = delete;
    Engine& operator= (const Engine&) = delete;

    // Hilo no-audio, con el audio parado. Si cambia la frecuencia de muestreo, los loops se remuestrean.
    void prepare (double sampleRate, int maxBlockSize);
    double sampleRate() const { return sr_; }

    // Cualquier hilo de interfaz (un solo productor).
    void postCommand (Command c);

    // Audio. cmds = órdenes que ya vienen del hilo de audio (MIDI, parámetros mapeados). Entrada y salida pueden ser el mismo buffer.
    void processBlock (const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                       const HostInfo& host, const Params& params, const Command* cmds, int numCmds);

    Snapshot getSnapshot();                                      // los medidores devuelven el pico desde la última lectura
    bool hasLoop (int slot) const { return slot >= 0 && slot < kSlots && slots_[slot].state.load (std::memory_order_acquire) == Ready; }
    int playingSlot() const { return uiLoopPlaying_.load (std::memory_order_relaxed) ? uiActive_.load (std::memory_order_relaxed) : -1; }   // -1: ninguno
    int recordingSlot() const { return uiRecording_.load (std::memory_order_relaxed); }     // -1: no se graba
    static std::string statusText (const Snapshot& s);
    static StatusKind statusKindOf (StatusCode c);

    // Forma de onda resumida (kWaveBins) de un slot, para pintar.
    void getWave (int slot, float* minOut, float* maxOut) const;

    // Estado: guardar / recuperar loops (hilo de interfaz).
    bool exportSlot (int slot, std::vector<float>& L, std::vector<float>& R, SlotMeta& meta) const;
    bool loadSlot (int slot, const float* L, const float* R, const SlotMeta& meta);
    uint32_t slotVersion (int slot) const { return slots_[slot].gen.load (std::memory_order_acquire); }   // cambia cada vez que cambia el audio del slot
    bool clearSlot (int slot);
    void restoreSelection (int activeSlot, int loadedMask);     // tras cargar: slot activo + estado RESTORED:ABC

private:
    enum SlotState : int { Empty = 0, Ready = 1, Recording = 2, Loading = 3 };

    struct Slot
    {
        std::unique_ptr<float[]> data[2];
        int64_t capacity = 0;
        int64_t frames = 0;
        int bars = 0;
        double beats = 0.0;
        double tempo = 120.0;
        std::atomic<int> state { Empty };
        std::atomic<uint32_t> gen { 0 };
        std::atomic<float> waveMin[kWaveBins];
        std::atomic<float> waveMax[kWaveBins];
    };

    struct Voice
    {
        bool active = false;
        int slot = -1;
        double pos = 0.0;
        bool stretching = false;
        int fadeLeft = 0;
        int fadeTotal = 0;
        int inLeft = 0;                 // fundido de entrada, sólo si no empieza por el principio
        Stretcher st;
    };

    struct Ramp
    {
        float cur = 0.0f, target = 0.0f, step = 0.0f;
        void set (float t, int frames);
        void snap (float v) { cur = target = v; step = 0.0f; }
        float next();
    };

    // --- órdenes
    void execute (Command c);
    void doCapture();
    void doPlayStop();
    void doPressSlot (int slot);
    void doNextBar();
    void enterFollowed();
    void dropFollow() { followDone_ = params_.follow.id; followWaiting_ = -1; }

    // --- máquina de estados (portada del .js)
    void beginCapture();
    void finishCapture();
    void abortCapture();
    void cancelWaitingCapture();
    void activateBank (int bank, bool crossfade);
    void beginForcedSwap();
    void playState (bool on);
    void queueOrSelectBank (int bank);
    void stopVoice (Voice& v, int fadeFrames);
    bool scheduleBarWait (bool countIn);
    void resyncBarWait();
    void onBarEvent();
    bool anyWaiting() const { return waitingCapture_ || waitingPlay_ || (forcedSwapRequested_ && pendingBank_ >= 0); }
    void setStatus (StatusCode c, int slot = 0, int value = 0);
    void setCaptureMode (int m) { captureMode_ = m; }
    void setDry (float target) { dry_.set (target, tenMs_); }

    // --- audio
    double barBeats() const;
    double tempo() const;
    double speedFor (int slot) const;
    void startVoice (Voice& v, int slot);
    bool readVoice (Voice& v, float& l, float& r, bool autoFade);
    void computeOverview (int slot);
    bool reserveSlot (Slot& s);                      // Empty/Ready -> Loading, esperando a que el audio no lo esté usando
    void clearWave (Slot& s);
    void allocateSlots (double newSr);
    void killVoicesOnNonReadySlots();

    // --- configuración
    double sr_ = 0.0;
    int maxBlock_ = 0;
    int tenMs_ = 480, fadeMs8_ = 384, fadeMs12_ = 576, toneMs_ = 1440, volMs_ = 960;
    Slot slots_[kSlots];
    Voice voices_[2];
    int cur_ = 0;                       // índice de la voz que suena; la otra se usa para los fundidos de salida
    std::atomic<int> audioInside_ { 0 };

    // --- estado del hilo de audio
    HostInfo host_;
    Params params_;
    bool readyAtBlock_[kSlots] = { false, false, false };
    int activeBank_ = -1, pendingBank_ = -1, recordingBank_ = -1;
    bool loopPlaying_ = false;
    bool waitingCapture_ = false, waitingPlay_ = false;
    bool forcedSwapRequested_ = false;
    bool stoppedByUser_ = false;
    bool capturing_ = false;
    int captureMode_ = 0;
    bool playOn_ = false;
    uint32_t followDone_ = 0;           // última petición cumplida o descartada
    int followWaiting_ = -1;            // slot que espera a su escena

    bool waitArmed_ = false;
    int64_t waitFrames_ = 0;

    int64_t captureFrames_ = 0, writePos_ = 0;
    int captureBars_ = 1;
    double captureBeats_ = 4.0, captureTempo_ = 120.0;
    float capturePeak_ = 0.0f;
    int curBin_ = -1;
    float binMin_ = 0.0f, binMax_ = 0.0f;
    int lastPct_ = -1;

    Ramp dry_, loop_, vol_, inGain_, toneGain_;
    double tonePhase_ = 0.0;
    bool lastStopToMain_ = false;
    bool lastTone_ = false;
    float lastVolDb_ = 1000.0f, lastInDb_ = 1000.0f;
    bool havePrevParams_ = false;

    // --- cola de órdenes (hilo de interfaz -> audio)
    static constexpr int kQueue = 64;
    std::array<std::atomic<int>, kQueue> queue_ {};
    std::atomic<uint32_t> qHead_ { 0 }, qTail_ { 0 };
    std::atomic<int> restoreActive_ { -2 };
    std::atomic<int> restoreMask_ { 0 };

    // --- lo que ve la interfaz
    std::atomic<uint32_t> uiStatus_ { 0 };
    std::atomic<int> uiCaptureMode_ { 0 }, uiActive_ { -1 }, uiPending_ { -1 }, uiRecording_ { -1 };
    std::atomic<bool> uiPlayOn_ { false }, uiLoopPlaying_ { false }, uiHaveTempo_ { false }, uiStretch_ { false };
    std::atomic<float> uiPhase_[kSlots];
    std::atomic<float> uiBpm_ { 120.0f }, uiSpeed_ { 1.0f };
    std::atomic<float> uiIn_[2], uiOut_[2];
};

} // namespace sl
