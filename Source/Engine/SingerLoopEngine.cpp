#include "SingerLoopEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace sl {

namespace {

constexpr float kToneLevel = 0.19952623f;          // -14 dB, como el dispositivo Max for Live
constexpr double kSilentPeak = 0.0005;              // por debajo, la toma se considera sin audio
constexpr double kMinWaitSeconds = 0.080;           // si faltan menos de 80 ms para el compás, se espera al siguiente

inline double clampd (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Remuestreo cúbico (Hermite) de un canal. ratio = fotogramas de origen por fotograma de destino.
void resampleChannel (const float* src, int64_t n, float* dst, int64_t m, double ratio)
{
    auto at = [&] (int64_t i) { return src[i < 0 ? 0 : (i >= n ? n - 1 : i)]; };
    for (int64_t j = 0; j < m; ++j)
    {
        const double x = (double) j * ratio;
        const int64_t i = (int64_t) x;
        const float f = (float) (x - (double) i);
        const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        dst[j] = ((c3 * f + c2) * f + c1) * f + y1;
    }
}

} // namespace

// ------------------------------------------------------------------------------------------------ Ramp

void Engine::Ramp::set (float t, int frames)
{
    target = t;
    if (frames <= 0 || t == cur) { cur = t; step = 0.0f; return; }
    step = (t - cur) / (float) frames;
}

float Engine::Ramp::next()
{
    if (step != 0.0f)
    {
        cur += step;
        if ((step > 0.0f && cur >= target) || (step < 0.0f && cur <= target))
        {
            cur = target;
            step = 0.0f;
        }
    }
    return cur;
}

// ------------------------------------------------------------------------------------------------ vida

Engine::Engine()
{
    for (auto& s : slots_)
        for (int b = 0; b < kWaveBins; ++b) { s.waveMin[b].store (0.0f); s.waveMax[b].store (0.0f); }
    for (auto& a : uiPhase_) a.store (0.0f);
    for (auto& a : uiIn_) a.store (0.0f);
    for (auto& a : uiOut_) a.store (0.0f);
    for (auto& q : queue_) q.store (0);
    dry_.snap (1.0f);
    loop_.snap (0.0f);
    vol_.snap (1.0f);
    inGain_.snap (1.0f);
    toneGain_.snap (0.0f);
    setStatus (StatusCode::Ready);
}

Engine::~Engine() = default;

void Engine::allocateSlots (double newSr)
{
    const int64_t newCap = std::min<int64_t> ((int64_t) std::llround (kMaxCaptureSeconds * newSr), kMaxSlotFrames);
    for (auto& s : slots_)
    {
        std::unique_ptr<float[]> nl (new float[(size_t) newCap]);       // sin inicializar: el sistema reparte las páginas al usarlas
        std::unique_ptr<float[]> nr (new float[(size_t) newCap]);
        int64_t newFrames = 0;
        const int st = s.state.load();
        if (st == Ready && s.frames > 0 && sr_ > 0.0 && s.data[0] && s.data[1])
        {
            if (sr_ == newSr)
            {
                newFrames = std::min<int64_t> (s.frames, newCap);
                std::memcpy (nl.get(), s.data[0].get(), (size_t) newFrames * sizeof (float));
                std::memcpy (nr.get(), s.data[1].get(), (size_t) newFrames * sizeof (float));
            }
            else
            {
                const double ratio = sr_ / newSr;
                newFrames = std::min<int64_t> ((int64_t) std::llround ((double) s.frames / ratio), newCap);
                resampleChannel (s.data[0].get(), s.frames, nl.get(), newFrames, ratio);
                resampleChannel (s.data[1].get(), s.frames, nr.get(), newFrames, ratio);
            }
        }
        s.data[0] = std::move (nl);
        s.data[1] = std::move (nr);
        s.capacity = newCap;
        s.frames = newFrames;
        s.gen.fetch_add ((s.gen.load() & 1u) != 0u ? 1u : 2u);           // otro contenido (y par: nadie lo está escribiendo)
        s.state.store (newFrames > 0 ? Ready : Empty);
        if (newFrames <= 0)
        {
            s.bars = 0;
            for (int b = 0; b < kWaveBins; ++b) { s.waveMin[b].store (0.0f); s.waveMax[b].store (0.0f); }
        }
    }
}

void Engine::prepare (double sampleRate, int maxBlockSize)
{
    maxBlock_ = maxBlockSize;
    if (sampleRate == sr_ && slots_[0].capacity > 0)
        return;                                                         // misma frecuencia: no se toca nada

    const bool wasPrepared = sr_ > 0.0;
    allocateSlots (sampleRate);
    sr_ = sampleRate;
    tenMs_ = std::max (1, (int) std::lround (0.010 * sr_));
    fadeMs8_ = std::max (1, (int) std::lround (0.008 * sr_));
    fadeMs12_ = std::max (1, (int) std::lround (0.012 * sr_));
    toneMs_ = std::max (1, (int) std::lround (0.030 * sr_));
    volMs_ = std::max (1, (int) std::lround (0.020 * sr_));

    for (auto& v : voices_) { v.active = false; v.fadeLeft = v.fadeTotal = 0; v.st.prepare (sr_); }
    if (wasPrepared)
    {
        // la frecuencia ha cambiado con el plugin en marcha: se para todo (los loops ya están remuestreados)
        capturing_ = false; recordingBank_ = -1; waitingCapture_ = waitingPlay_ = forcedSwapRequested_ = false;
        waitArmed_ = false; loopPlaying_ = false; playOn_ = false; pendingBank_ = -1; captureMode_ = 0;
        dry_.snap (1.0f);
        loop_.snap (0.0f);
    }
    havePrevParams_ = false;
    lastVolDb_ = 1000.0f;
    for (int i = 0; i < kSlots; ++i)
    {
        readyAtBlock_[i] = slots_[i].state.load() == Ready;
        if (readyAtBlock_[i] && slots_[i].frames > 0) computeOverview (i);
    }
    if (activeBank_ >= 0 && ! readyAtBlock_[activeBank_]) activeBank_ = -1;
}

// ------------------------------------------------------------------------------------------------ utilidades

double Engine::barBeats() const
{
    const int num = std::max (1, host_.sigNum), den = std::max (1, host_.sigDen);
    return std::max (0.25, (double) num * 4.0 / (double) den);
}

double Engine::tempo() const
{
    return host_.haveTempo ? std::max (20.0, host_.bpm) : 120.0;
}

double Engine::speedFor (int slot) const
{
    if (! params_.stretch || slot < 0 || slot >= kSlots) return 1.0;
    return clampd (tempo() / std::max (20.0, slots_[slot].tempo), 0.25, 4.0);
}

StatusKind Engine::statusKindOf (StatusCode c)
{
    switch (c)
    {
        case StatusCode::EmptySlot: case StatusCode::RecSlot: case StatusCode::ActiveSlot: case StatusCode::NoLoop:
        case StatusCode::NoPendingLoop: case StatusCode::NoOtherLoop: case StatusCode::Aborted: case StatusCode::TooLong:
        case StatusCode::SilentTake:
            return StatusKind::Warn;
        default:
            return StatusKind::Ok;
    }
}

void Engine::setStatus (StatusCode c, int slot, int value)
{
    const uint32_t packed = (uint32_t) c | ((uint32_t) (slot & 0xff) << 8) | ((uint32_t) (value & 0xffff) << 16);
    uiStatus_.store (packed, std::memory_order_relaxed);
}

std::string Engine::statusText (const Snapshot& s)
{
    char buf[64];
    const char letter = (char) ('A' + std::max (0, std::min (2, s.statusSlot)));
    switch (s.status)
    {
        case StatusCode::Ready:         return "READY";
        case StatusCode::Preroll:       std::snprintf (buf, sizeof buf, "PREROLL:%.1fs", (double) s.statusValue / 10.0); return buf;
        case StatusCode::Capturing:     std::snprintf (buf, sizeof buf, "CAPTURING-%c:%d%%", letter, s.statusValue); return buf;
        case StatusCode::Looping:       std::snprintf (buf, sizeof buf, "LOOPING-%c", letter); return buf;
        case StatusCode::Stopped:       std::snprintf (buf, sizeof buf, "STOPPED-%c", letter); return buf;
        case StatusCode::Selected:      std::snprintf (buf, sizeof buf, "SELECTED-%c", letter); return buf;
        case StatusCode::TakeReady:     return "TAKE-READY";
        case StatusCode::SwitchQueued:  return "SWITCH-QUEUED";
        case StatusCode::SwapNextBar:   return "SWAP-NEXT-BAR";
        case StatusCode::Waiting:       return "WAITING";
        case StatusCode::QueueCleared:  return "QUEUE-CLEARED";
        case StatusCode::Restored:
        {
            std::string t = "RESTORED:";
            for (int i = 0; i < kSlots; ++i) if (s.statusValue & (1 << i)) t += (char) ('A' + i);
            return t;
        }
        case StatusCode::EmptySlot:     std::snprintf (buf, sizeof buf, "EMPTY-%c", letter); return buf;
        case StatusCode::RecSlot:       std::snprintf (buf, sizeof buf, "REC-%c", letter); return buf;
        case StatusCode::ActiveSlot:    return "ACTIVE-SLOT";
        case StatusCode::NoLoop:        return "NO-LOOP";
        case StatusCode::NoPendingLoop: return "NO-PENDING-LOOP";
        case StatusCode::NoOtherLoop:   return "NO-OTHER-LOOP";
        case StatusCode::Aborted:       return "ABORTED";
        case StatusCode::TooLong:       return "TOO-LONG";
        case StatusCode::SilentTake:    return "AVISO:TOMA-SIN-AUDIO";
        case StatusCode::SceneQueued:   return "SCENE-QUEUED";
    }
    return "";
}

// ------------------------------------------------------------------------------------------------ interfaz

void Engine::postCommand (Command c)
{
    const uint32_t h = qHead_.load (std::memory_order_relaxed);
    const uint32_t t = qTail_.load (std::memory_order_acquire);
    if (h - t >= (uint32_t) kQueue) return;
    queue_[h % (uint32_t) kQueue].store ((int) c, std::memory_order_relaxed);
    qHead_.store (h + 1, std::memory_order_release);
}

Snapshot Engine::getSnapshot()
{
    Snapshot s;
    const uint32_t p = uiStatus_.load (std::memory_order_relaxed);
    s.status = (StatusCode) (p & 0xff);
    s.statusSlot = (int) ((p >> 8) & 0xff);
    s.statusValue = (int) ((p >> 16) & 0xffff);
    s.kind = statusKindOf (s.status);
    s.captureMode = uiCaptureMode_.load (std::memory_order_relaxed);
    s.playOn = uiPlayOn_.load (std::memory_order_relaxed);
    s.active = uiActive_.load (std::memory_order_relaxed);
    s.pending = uiPending_.load (std::memory_order_relaxed);
    s.recording = uiRecording_.load (std::memory_order_relaxed);
    s.loopPlaying = uiLoopPlaying_.load (std::memory_order_relaxed);
    s.bpm = (double) uiBpm_.load (std::memory_order_relaxed);
    s.haveTempo = uiHaveTempo_.load (std::memory_order_relaxed);
    s.stretchOn = uiStretch_.load (std::memory_order_relaxed);
    s.speed = uiSpeed_.load (std::memory_order_relaxed);
    for (int i = 0; i < kSlots; ++i)
    {
        const bool ready = slots_[i].state.load (std::memory_order_acquire) == Ready;
        s.hasLoop[i] = ready;
        s.bars[i] = ready ? slots_[i].bars : 0;
        s.seconds[i] = ready && sr_ > 0.0 ? (float) ((double) slots_[i].frames / sr_) : 0.0f;
        s.tempo[i] = ready ? (float) slots_[i].tempo : 0.0f;
        s.phase[i] = uiPhase_[i].load (std::memory_order_relaxed);
    }
    for (int c = 0; c < 2; ++c)
    {
        s.inPeak[c] = uiIn_[c].exchange (0.0f, std::memory_order_relaxed);     // pico acumulado desde la última lectura
        s.outPeak[c] = uiOut_[c].exchange (0.0f, std::memory_order_relaxed);
    }
    return s;
}

void Engine::getWave (int slot, float* minOut, float* maxOut) const
{
    if (slot < 0 || slot >= kSlots) return;
    for (int b = 0; b < kWaveBins; ++b)
    {
        minOut[b] = slots_[slot].waveMin[b].load (std::memory_order_relaxed);
        maxOut[b] = slots_[slot].waveMax[b].load (std::memory_order_relaxed);
    }
}

void Engine::computeOverview (int slot)
{
    Slot& s = slots_[slot];
    const int64_t N = s.frames;
    if (N <= 0 || ! s.data[0]) return;
    for (int b = 0; b < kWaveBins; ++b)
    {
        const int64_t a = (int64_t) b * N / kWaveBins;
        int64_t e = (int64_t) (b + 1) * N / kWaveBins;
        if (e <= a) e = a + 1;
        float mn = 0.0f, mx = 0.0f;
        for (int64_t i = a; i < e && i < N; ++i)
        {
            const float lo = std::min (s.data[0][i], s.data[1][i]);
            const float hi = std::max (s.data[0][i], s.data[1][i]);
            if (i == a) { mn = lo; mx = hi; }
            else { if (lo < mn) mn = lo; if (hi > mx) mx = hi; }
        }
        s.waveMin[b].store (mn, std::memory_order_relaxed);
        s.waveMax[b].store (mx, std::memory_order_relaxed);
    }
}

// ------------------------------------------------------------------------------------------------ estado (guardar / cargar)

bool Engine::exportSlot (int slot, std::vector<float>& L, std::vector<float>& R, SlotMeta& meta) const
{
    if (slot < 0 || slot >= kSlots) return false;
    const Slot& s = slots_[slot];
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        const uint32_t g1 = s.gen.load (std::memory_order_acquire);
        if ((g1 & 1u) != 0u || s.state.load (std::memory_order_acquire) != Ready) return false;
        const int64_t n = s.frames;
        if (n <= 0 || ! s.data[0]) return false;
        L.assign (s.data[0].get(), s.data[0].get() + n);
        R.assign (s.data[1].get(), s.data[1].get() + n);
        meta.bars = s.bars;
        meta.beats = s.beats;
        meta.tempo = s.tempo;
        meta.sampleRate = sr_;
        meta.frames = n;
        std::atomic_thread_fence (std::memory_order_acquire);
        if (s.gen.load (std::memory_order_acquire) == g1 && s.state.load (std::memory_order_acquire) == Ready)
            return true;
    }
    return false;
}

bool Engine::reserveSlot (Slot& s)
{
    // Se reserva el slot (Empty/Ready -> Loading). Si el audio lo está grabando o ya lo está cargando otro hilo, no se toca.
    int before = Empty;
    for (;;)
    {
        int expected = s.state.load();
        if (expected == Recording || expected == Loading) return false;
        before = expected;
        if (s.state.compare_exchange_strong (expected, Loading)) break;
    }
    // Espera a que el bloque de audio en curso (que pudo ver el slot como Ready) termine.
    const auto t0 = std::chrono::steady_clock::now();
    while (audioInside_.load() != 0)
    {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds (250))
        {
            s.state.store (before);
            return false;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
    return true;
}

void Engine::clearWave (Slot& s)
{
    for (int b = 0; b < kWaveBins; ++b) { s.waveMin[b].store (0.0f, std::memory_order_relaxed); s.waveMax[b].store (0.0f, std::memory_order_relaxed); }
}

bool Engine::loadSlot (int slot, const float* L, const float* R, const SlotMeta& meta)
{
    if (slot < 0 || slot >= kSlots || sr_ <= 0.0 || meta.frames <= 0 || meta.sampleRate <= 0.0) return false;
    Slot& s = slots_[slot];

    const double ratio = meta.sampleRate / sr_;                          // fotogramas de origen por fotograma de destino
    const int64_t frames = (ratio == 1.0) ? meta.frames : (int64_t) std::llround ((double) meta.frames / ratio);
    if (frames <= 0 || frames > s.capacity) return false;

    const int before = s.state.load();
    if (! reserveSlot (s)) return false;

    s.gen.fetch_add (1, std::memory_order_acq_rel);                      // impar: escribiendo
    if (ratio == 1.0)
    {
        std::memcpy (s.data[0].get(), L, (size_t) frames * sizeof (float));
        std::memcpy (s.data[1].get(), R, (size_t) frames * sizeof (float));
    }
    else
    {
        resampleChannel (L, meta.frames, s.data[0].get(), frames, ratio);
        resampleChannel (R, meta.frames, s.data[1].get(), frames, ratio);
    }
    (void) before;
    s.frames = frames;
    s.bars = meta.bars;
    s.beats = meta.beats;
    s.tempo = meta.tempo;
    computeOverview (slot);
    s.gen.fetch_add (1, std::memory_order_acq_rel);                      // par: listo
    s.state.store (Ready, std::memory_order_seq_cst);
    return true;
}

bool Engine::clearSlot (int slot)
{
    if (slot < 0 || slot >= kSlots || sr_ <= 0.0) return false;
    Slot& s = slots_[slot];
    if (s.state.load() == Empty) return true;
    if (! reserveSlot (s)) return false;
    s.gen.fetch_add (1, std::memory_order_acq_rel);
    s.frames = 0;
    s.bars = 0;
    clearWave (s);
    s.gen.fetch_add (1, std::memory_order_acq_rel);
    s.state.store (Empty, std::memory_order_seq_cst);
    return true;
}

void Engine::restoreSelection (int activeSlot, int loadedMask)
{
    restoreMask_.store (loadedMask);
    restoreActive_.store (activeSlot);
}

// ------------------------------------------------------------------------------------------------ órdenes

void Engine::execute (Command c)
{
    switch (c)
    {
        case Command::Capture:  doCapture(); break;
        case Command::PlayStop: doPlayStop(); break;
        case Command::SlotA:    doPressSlot (0); break;
        case Command::SlotB:    doPressSlot (1); break;
        case Command::SlotC:    doPressSlot (2); break;
        case Command::NextBar:  doNextBar(); break;
    }
}

// Programa el próximo inicio ALINEADO A COMPÁS.
//  - transport en marcha: espera al siguiente compás (si faltan menos de 80 ms, al siguiente)
//  - transport parado y countIn: cuenta de un compás completo (pre-roll) a partir de ahora
// Devuelve false si no hay nada que esperar (transport parado y sin cuenta).
bool Engine::scheduleBarWait (bool countIn)
{
    waitArmed_ = false;
    const double bb = barBeats();
    const double bpm = tempo();
    const double barFrames = bb * 60.0 / bpm * sr_;
    double frames = -1.0;

    if (host_.playing)
    {
        if (host_.haveBarPos)
        {
            double rem = bb - host_.beatsIntoBar;
            if (rem <= 0.0005 || rem > bb) rem = bb;
            frames = rem * 60.0 / bpm * sr_;
            if (frames < kMinWaitSeconds * sr_) frames += barFrames;
        }
        else
        {
            frames = barFrames;                                         // el host no da la posición de compás: se cuenta un compás
        }
    }
    else if (countIn)
    {
        frames = barFrames;
    }

    if (frames < 0.0) return false;
    waitFrames_ = (int64_t) std::llround (frames);
    waitArmed_ = true;
    return true;
}

// Mientras se espera al compás, el tempo puede cambiar, el transport puede arrancar o el usuario puede saltar a otro
// punto: la espera se recoloca sobre el compás real del host. Con el tempo fijo no toca nada (la cuenta ya es exacta).
void Engine::resyncBarWait()
{
    if (! waitArmed_ || ! host_.playing || ! host_.haveBarPos) return;
    const double bb = barBeats();
    const double framesPerBeat = 60.0 / tempo() * sr_;
    const double barFrames = bb * framesPerBeat;
    const double toBar = clampd (bb - host_.beatsIntoBar, 0.0, bb) * framesPerBeat;
    double delta = std::fmod ((double) waitFrames_ - toBar, barFrames);  // cuánto se aparta la espera de una línea de compás
    if (delta > barFrames * 0.5) delta -= barFrames;
    if (delta < -barFrames * 0.5) delta += barFrames;
    if (std::fabs (delta) <= 0.001 * sr_) return;
    double frames = (double) waitFrames_ - delta;
    if (frames < 0.0) frames += barFrames;
    waitFrames_ = (int64_t) std::llround (frames);
}

void Engine::onBarEvent()
{
    waitArmed_ = false;
    if (waitingCapture_)
    {
        waitingCapture_ = false;
        beginCapture();
    }
    if (waitingPlay_)
    {
        waitingPlay_ = false;
        if (activeBank_ >= 0 && readyAtBlock_[activeBank_]) activateBank (activeBank_, false);
        else playOn_ = false;
    }
    if (forcedSwapRequested_ && pendingBank_ >= 0)
        beginForcedSwap();
}

void Engine::doCapture()
{
    if (capturing_) { abortCapture(); return; }
    if (waitingCapture_) { cancelWaitingCapture(); return; }
    const int slot = params_.recSlot;
    if (loopPlaying_ && slot == activeBank_)
    {
        setCaptureMode (0);
        setStatus (StatusCode::ActiveSlot);
        return;
    }
    // La toma nueva queda pendiente; el loop actual no se toca.
    if (pendingBank_ == slot) pendingBank_ = -1;
    forcedSwapRequested_ = false;
    waitingPlay_ = false;
    setCaptureMode (1);
    if (! loopPlaying_) { setDry (1.0f); stoppedByUser_ = false; }
    // La grabación SIEMPRE empieza en la entrada de un compás: de ahí el pre-roll hasta que llegue.
    waitingCapture_ = true;
    setStatus (StatusCode::Preroll);
    scheduleBarWait (true);
}

void Engine::cancelWaitingCapture()
{
    setCaptureMode (0);
    waitingCapture_ = false;
    if (! anyWaiting()) waitArmed_ = false;
    if (loopPlaying_) setStatus (StatusCode::Looping, activeBank_);
    else if (activeBank_ >= 0) setStatus (StatusCode::Stopped, activeBank_);
    else setStatus (StatusCode::Ready);
}

void Engine::beginCapture()
{
    if (capturing_) return;
    waitingCapture_ = false;

    const int slot = std::max (0, std::min (kSlots - 1, params_.recSlot));
    Slot& s = slots_[slot];
    captureBars_ = params_.sectionBars > 0 ? params_.sectionBars : params_.bars;
    captureBeats_ = (double) captureBars_ * barBeats();
    captureTempo_ = tempo();
    const int64_t frames = (int64_t) std::llround (captureBeats_ * 60.0 / captureTempo_ * sr_);

    if (frames < 1 || frames > s.capacity || (double) frames > kMaxCaptureSeconds * sr_)
    {
        setCaptureMode (0);
        setStatus (StatusCode::TooLong);
        return;
    }
    if (loopPlaying_ && slot == activeBank_)
    {
        setCaptureMode (0);
        setStatus (StatusCode::ActiveSlot);
        return;
    }

    // Se reserva el slot (si otro hilo lo está cargando, la toma se aborta).
    int expected = s.state.load();
    if (expected == Loading || expected == Recording || ! s.state.compare_exchange_strong (expected, Recording))
    {
        setCaptureMode (0);
        setStatus (StatusCode::Aborted);
        return;
    }
    s.gen.fetch_add (1, std::memory_order_acq_rel);                      // impar: el contenido del slot ya no es válido
    for (auto& v : voices_) if (v.active && v.slot == slot) v.active = false;
    readyAtBlock_[slot] = false;
    if (pendingBank_ == slot) pendingBank_ = -1;

    for (int b = 0; b < kWaveBins; ++b) { s.waveMin[b].store (0.0f, std::memory_order_relaxed); s.waveMax[b].store (0.0f, std::memory_order_relaxed); }
    recordingBank_ = slot;
    captureFrames_ = frames;
    writePos_ = 0;
    capturePeak_ = 0.0f;
    curBin_ = -1;
    lastPct_ = -1;
    capturing_ = true;
    setCaptureMode (2);
    setStatus (StatusCode::Capturing, slot, 0);
}

void Engine::finishCapture()
{
    if (! capturing_ || recordingBank_ < 0) return;
    const int bank = recordingBank_;
    Slot& s = slots_[bank];

    if (curBin_ >= 0)
    {
        s.waveMin[curBin_].store (binMin_, std::memory_order_relaxed);
        s.waveMax[curBin_].store (binMax_, std::memory_order_relaxed);
    }
    s.frames = captureFrames_;
    s.bars = captureBars_;
    s.beats = captureBeats_;
    s.tempo = captureTempo_;
    s.state.store (Ready, std::memory_order_release);
    s.gen.fetch_add (1, std::memory_order_acq_rel);                      // par: contenido válido
    readyAtBlock_[bank] = true;

    const bool silent = capturePeak_ < (float) kSilentPeak;
    capturing_ = false;
    recordingBank_ = -1;
    setCaptureMode (0);

    if (activeBank_ >= 0 && loopPlaying_ && activeBank_ != bank)
    {
        pendingBank_ = bank;
        setStatus (StatusCode::TakeReady);
    }
    else
    {
        activateBank (bank, false);
    }
    if (silent) setStatus (StatusCode::SilentTake);
}

void Engine::abortCapture()
{
    if (! capturing_) return;
    setCaptureMode (0);
    if (recordingBank_ >= 0)
    {
        Slot& s = slots_[recordingBank_];
        s.frames = 0;
        s.bars = 0;
        for (int b = 0; b < kWaveBins; ++b) { s.waveMin[b].store (0.0f, std::memory_order_relaxed); s.waveMax[b].store (0.0f, std::memory_order_relaxed); }
        s.state.store (Empty, std::memory_order_release);
        s.gen.fetch_add (1, std::memory_order_acq_rel);
        readyAtBlock_[recordingBank_] = false;
    }
    capturing_ = false;
    recordingBank_ = -1;
    if (loopPlaying_ && activeBank_ >= 0)
    {
        loop_.set (1.0f, tenMs_);
        setDry (0.0f);
        setStatus (StatusCode::Looping, activeBank_);
    }
    else
    {
        loop_.set (0.0f, tenMs_);
        setDry (1.0f);
        stoppedByUser_ = false;
        setStatus (StatusCode::Aborted);
    }
}

void Engine::startVoice (Voice& v, int slot)
{
    v.active = true;
    v.slot = slot;
    v.pos = 0.0;
    v.stretching = false;
    v.fadeLeft = v.fadeTotal = v.inLeft = 0;
    v.st.reset();
}

void Engine::stopVoice (Voice& v, int fadeFrames)
{
    if (! v.active) return;
    if (fadeFrames <= 0) { v.active = false; return; }
    v.fadeTotal = v.fadeLeft = fadeFrames;
}

// crossfade = true: la voz anterior se desvanece 8 ms (NEXT BAR); false: se corta (el ciclo acaba de terminar)
void Engine::activateBank (int bank, bool crossfade)
{
    if (bank < 0 || bank >= kSlots || ! readyAtBlock_[bank])
    {
        setStatus (StatusCode::NoLoop);
        playOn_ = false;
        return;
    }
    const int prev = cur_;
    cur_ = 1 - cur_;
    stopVoice (voices_[prev], crossfade ? fadeMs8_ : 0);
    voices_[cur_].active = false;
    startVoice (voices_[cur_], bank);

    loop_.set (1.0f, tenMs_);
    setDry (0.0f);
    activeBank_ = bank;
    pendingBank_ = -1;
    loopPlaying_ = true;
    stoppedByUser_ = false;
    forcedSwapRequested_ = false;
    playOn_ = true;
    setStatus (StatusCode::Looping, bank);
}

void Engine::beginForcedSwap()
{
    if (pendingBank_ < 0) return;
    forcedSwapRequested_ = false;
    const int target = pendingBank_;
    pendingBank_ = -1;
    activateBank (target, true);
}

void Engine::doPlayStop()
{
    playState (! (playOn_ || waitingPlay_));
}

void Engine::playState (bool on)
{
    if (! on)
    {
        waitingPlay_ = false;
        if (loopPlaying_ && activeBank_ >= 0)
        {
            loop_.set (0.0f, fadeMs8_);
            stopVoice (voices_[cur_], fadeMs12_);
            loopPlaying_ = false;
            stoppedByUser_ = true;
            setDry (params_.stopToMain ? 1.0f : 0.0f);                 // AL PARAR: MAIN = vuelve el Main; SILENCIO = se queda sin Main
            if (pendingBank_ >= 0) { activeBank_ = pendingBank_; pendingBank_ = -1; }
        }
        forcedSwapRequested_ = false;
        playOn_ = false;
        if (! anyWaiting()) waitArmed_ = false;
        setStatus (activeBank_ >= 0 ? StatusCode::Stopped : StatusCode::Ready, activeBank_ >= 0 ? activeBank_ : 0);
        return;
    }

    if (pendingBank_ >= 0) { activeBank_ = pendingBank_; pendingBank_ = -1; }
    if (activeBank_ < 0 || ! readyAtBlock_[activeBank_])
    {
        activeBank_ = -1;
        const int rs = params_.recSlot;
        if (rs >= 0 && rs < kSlots && readyAtBlock_[rs]) activeBank_ = rs;
        else for (int i = 0; i < kSlots; ++i) if (readyAtBlock_[i]) { activeBank_ = i; break; }
    }
    if (activeBank_ < 0)
    {
        playOn_ = false;
        setStatus (StatusCode::NoLoop);
        return;
    }
    if (host_.playing)
    {
        waitingPlay_ = true;
        playOn_ = true;                                                // el botón pasa a STOP mientras espera: pulsarlo otra vez cancela la espera
        setStatus (StatusCode::Waiting);
        scheduleBarWait (false);
    }
    else
    {
        activateBank (activeBank_, false);
    }
}

void Engine::queueOrSelectBank (int bank)
{
    if (bank < 0 || bank >= kSlots || ! readyAtBlock_[bank])
    {
        setStatus (StatusCode::NoOtherLoop);
        return;
    }
    if (loopPlaying_ && activeBank_ >= 0)
    {
        pendingBank_ = bank;
        forcedSwapRequested_ = false;
        setStatus (StatusCode::SwitchQueued);
    }
    else
    {
        activeBank_ = bank;
        pendingBank_ = -1;
        setStatus (StatusCode::Selected, bank);
    }
}

void Engine::doPressSlot (int bank)
{
    if (bank < 0 || bank >= kSlots) return;
    if (capturing_ && recordingBank_ == bank) { setStatus (StatusCode::RecSlot, bank); return; }
    if (! readyAtBlock_[bank]) { setStatus (StatusCode::EmptySlot, bank); return; }
    if (followWaiting_ >= 0 && loopPlaying_)                            // el que elige es el usuario, no la escena
    {
        if (bank == followWaiting_) return;                             // ya está en cola
        dropFollow();
        if (bank == activeBank_ && pendingBank_ < 0) { setStatus (StatusCode::QueueCleared); return; }
    }
    if (loopPlaying_ && activeBank_ == bank)
    {
        // Pulsar el que suena cancela el cambio que estuviera en cola.
        if (pendingBank_ >= 0)
        {
            pendingBank_ = -1;
            forcedSwapRequested_ = false;
            if (! anyWaiting()) waitArmed_ = false;
            setStatus (StatusCode::QueueCleared);
        }
        return;
    }
    if (loopPlaying_ && pendingBank_ == bank) return;                   // ya está en cola
    queueOrSelectBank (bank);
}

void Engine::doNextBar()
{
    if (followWaiting_ >= 0 && loopPlaying_ && pendingBank_ < 0)        // sin esperar a la escena
    {
        pendingBank_ = followWaiting_;
        dropFollow();
    }
    if (pendingBank_ < 0) { setStatus (StatusCode::NoPendingLoop); return; }
    if (! host_.playing)
    {
        beginForcedSwap();
    }
    else
    {
        forcedSwapRequested_ = true;
        setStatus (StatusCode::SwapNextBar);
        scheduleBarWait (false);
    }
}

/** Entra la escena: suena su loop, si está grabado. Con todo parado sólo queda elegido para PLAY. */
void Engine::enterFollowed()
{
    const Follow f = params_.follow;
    dropFollow();
    if (! readyAtBlock_[f.slot] || (waitingCapture_ && params_.recSlot == f.slot)) return;     // se va a grabar encima
    if (! loopPlaying_)
    {
        activeBank_ = f.slot;
        pendingBank_ = -1;
        if (! waitingPlay_ && ! waitingCapture_ && ! capturing_) setStatus (StatusCode::Selected, f.slot);
        return;
    }
    if (activeBank_ == f.slot) return;
    if (f.queue) { queueOrSelectBank (f.slot); return; }

    pendingBank_ = f.slot;
    beginForcedSwap();
    Voice& v = voices_[cur_];
    if (f.late > 0.0 && v.active)
    {
        v.pos = std::fmod (f.late * speedFor (f.slot), (double) slots_[f.slot].frames);
        v.inLeft = fadeMs8_;
    }
}

// ------------------------------------------------------------------------------------------------ audio

void Engine::killVoicesOnNonReadySlots()
{
    for (auto& v : voices_)
        if (v.active && ! readyAtBlock_[v.slot])
            v.active = false;
}

bool Engine::readVoice (Voice& v, float& l, float& r, bool autoFade)
{
    Slot& s = slots_[v.slot];
    const int64_t N = s.frames;
    const float* L = s.data[0].get();
    const float* R = s.data[1].get();
    const double speed = speedFor (v.slot);
    const bool wantStretch = params_.stretch && std::fabs (speed - 1.0) > 1e-4 && N >= 2 * (int64_t) v.st.grainLength();
    if (wantStretch != v.stretching)
    {
        v.stretching = wantStretch;
        if (wantStretch) v.st.reset();
    }

    float sl, sr;
    if (v.stretching)
    {
        v.st.tick (L, R, N, v.pos, sl, sr);
    }
    else
    {
        int64_t i = (int64_t) v.pos;
        if (i >= N) i = N - 1;
        const double f = v.pos - (double) i;
        if (f < 1e-9)
        {
            sl = L[i];
            sr = R[i];
        }
        else
        {
            int64_t j = i + 1;
            if (j >= N) j -= N;
            sl = L[i] + (float) ((double) (L[j] - L[i]) * f);
            sr = R[i] + (float) ((double) (R[j] - R[i]) * f);
        }
    }

    float w = 1.0f;
    if (autoFade)
    {
        // Fundido de 8 ms en ambos extremos de cada ciclo (en el tiempo de salida, no en el de la toma).
        const double phi = v.pos / (double) N;
        const double frac = std::min (0.1, 0.008 * sr_ * speed / (double) N);
        const double up = clampd (phi / frac, 0.0, 1.0);
        const double down = clampd ((1.0 - phi) / frac, 0.0, 1.0);
        w = (float) std::min (up, down);
    }

    v.pos += params_.stretch ? speed : 1.0;
    bool wrapped = false;
    if (v.pos >= (double) N)
    {
        v.pos -= (double) N;
        wrapped = true;
    }

    if (v.inLeft > 0) w *= 1.0f - (float) v.inLeft-- / (float) fadeMs8_;
    if (v.fadeTotal > 0)
    {
        w *= (float) v.fadeLeft / (float) v.fadeTotal;
        if (--v.fadeLeft <= 0) { v.active = false; v.fadeTotal = 0; }
    }
    l = sl * w;
    r = sr * w;
    return wrapped;
}

void Engine::processBlock (const float* inL, const float* inR, float* outL, float* outR, int n,
                           const HostInfo& host, const Params& params, const Command* cmds, int numCmds)
{
    audioInside_.store (1);                                              // (seq_cst) antes de mirar el estado de los slots

    if (sr_ <= 0.0 || ! slots_[0].data[0])
    {
        for (int i = 0; i < n; ++i) { const float l = inL[i], r = inR[i]; outL[i] = l; outR[i] = r; }
        audioInside_.store (0);
        return;
    }

    for (int s = 0; s < kSlots; ++s) readyAtBlock_[s] = slots_[s].state.load() == Ready;
    host_ = host;
    params_ = params;
    params_.bars = (params_.bars == 1 || params_.bars == 2 || params_.bars == 4 || params_.bars == 8 || params_.bars == 16 || params_.bars == 32) ? params_.bars : 1;
    params_.recSlot = std::max (0, std::min (kSlots - 1, params_.recSlot));
    killVoicesOnNonReadySlots();

    // Ajustes
    if (havePrevParams_ && params_.stopToMain != lastStopToMain_)
        if (stoppedByUser_ && ! loopPlaying_ && ! capturing_ && ! waitingCapture_)
            setDry (params_.stopToMain ? 1.0f : 0.0f);                 // con el loop ya parado, el cambio se oye al momento
    lastStopToMain_ = params_.stopToMain;
    havePrevParams_ = true;
    if (params_.volumeDb != lastVolDb_)
    {
        lastVolDb_ = params_.volumeDb;
        const float g = (params_.volumeDb > -59.9f) ? std::pow (10.0f, params_.volumeDb / 20.0f) : 0.0f;
        vol_.set (g, volMs_);
    }
    if (params_.inputDb != lastInDb_)
    {
        lastInDb_ = params_.inputDb;
        const float g = (params_.inputDb > -59.9f) ? std::pow (10.0f, params_.inputDb / 20.0f) : 0.0f;
        inGain_.set (g, volMs_);
    }
    if (params_.tone != lastTone_)
    {
        lastTone_ = params_.tone;
        toneGain_.set (params_.tone ? kToneLevel : 0.0f, toneMs_);
    }

    // Selección que llega de un estado recuperado
    const int ra = restoreActive_.exchange (-2);
    if (ra != -2)
    {
        const int mask = restoreMask_.load();
        if (! capturing_ && ! loopPlaying_)
        {
            int a = (ra >= 0 && ra < kSlots && readyAtBlock_[ra]) ? ra : -1;
            if (a < 0) for (int i = 0; i < kSlots; ++i) if (readyAtBlock_[i]) { a = i; break; }
            activeBank_ = a;
            pendingBank_ = -1;
            playOn_ = false;
            if (mask != 0) setStatus (StatusCode::Restored, 0, mask);
        }
    }

    resyncBarWait();

    // La escena lanzada en Live: su loop espera a que entre (se ve en cola). Va antes que las órdenes, que pueden cambiarlo.
    {
        const Follow& f = params_.follow;
        const int before = followWaiting_;
        followWaiting_ = f.slot >= 0 && f.slot < kSlots && f.id != followDone_ && readyAtBlock_[f.slot] && f.slot != activeBank_ ? f.slot : -1;
        if (followWaiting_ != before && loopPlaying_ && ! capturing_ && ! waitingCapture_)
        {
            if (followWaiting_ >= 0) setStatus (StatusCode::SceneQueued, followWaiting_);
            else if (pendingBank_ < 0) setStatus (StatusCode::Looping, activeBank_);            // anulada
        }
    }

    // Órdenes: primero las de la interfaz, luego las del hilo de audio (MIDI / parámetros)
    {
        uint32_t t = qTail_.load (std::memory_order_relaxed);
        const uint32_t h = qHead_.load (std::memory_order_acquire);
        while (t != h)
        {
            const int c = queue_[t % (uint32_t) kQueue].load (std::memory_order_relaxed);
            ++t;
            execute ((Command) c);
        }
        qTail_.store (t, std::memory_order_release);
    }
    for (int i = 0; i < numCmds; ++i) execute (cmds[i]);
    if (params_.follow.slot >= 0 && followWaiting_ < 0 && (params_.follow.queue || params_.follow.frame >= 0))
        followDone_ = params_.follow.id;                                // entra y no hay nada que cambiar: no vale para después
    if (params_.follow.queue && followWaiting_ >= 0) enterFollowed();
    const int followAt = followWaiting_ >= 0 ? params_.follow.frame : -1;

    float blockInPk[2] = { 0, 0 }, blockOutPk[2] = { 0, 0 };
    const double toneInc = 6.283185307179586 * (double) params_.toneHz / sr_;

    for (int i = 0; i < n; ++i)
    {
        const float ig = inGain_.next();
        const float rawL = inL[i] * ig, rawR = inR[i] * ig;             // volumen de entrada: antes que nada

        if (i == followAt && followWaiting_ >= 0) enterFollowed();      // antes que el compás: un PLAY en espera arranca ya con él
        if (waitArmed_)
        {
            if (waitFrames_ <= 0) onBarEvent();
            else --waitFrames_;
        }

        // TONO de prueba: se suma a la entrada (se graba y se ve en el medidor) y a la salida
        const float tg = toneGain_.next();
        float tone = 0.0f;
        if (tg > 0.0f || toneGain_.target > 0.0f)
        {
            tone = (float) std::sin (tonePhase_) * tg;
            tonePhase_ += toneInc;
            if (tonePhase_ > 6.283185307179586) tonePhase_ -= 6.283185307179586;
        }
        const float inl = rawL + tone, inr = rawR + tone;
        blockInPk[0] = std::max (blockInPk[0], std::fabs (inl));
        blockInPk[1] = std::max (blockInPk[1], std::fabs (inr));

        bool captureDone = false, swapNow = false;

        // Captura
        if (capturing_)
        {
            Slot& s = slots_[recordingBank_];
            s.data[0][writePos_] = inl;
            s.data[1][writePos_] = inr;
            capturePeak_ = std::max (capturePeak_, std::max (std::fabs (inl), std::fabs (inr)));
            const int bin = (int) std::min<int64_t> (kWaveBins - 1, writePos_ * kWaveBins / captureFrames_);
            const float lo = std::min (inl, inr), hi = std::max (inl, inr);
            if (bin != curBin_)
            {
                if (curBin_ >= 0)
                {
                    s.waveMin[curBin_].store (binMin_, std::memory_order_relaxed);
                    s.waveMax[curBin_].store (binMax_, std::memory_order_relaxed);
                }
                curBin_ = bin;
                binMin_ = lo;
                binMax_ = hi;
            }
            else
            {
                if (lo < binMin_) binMin_ = lo;
                if (hi > binMax_) binMax_ = hi;
            }
            ++writePos_;
            const int pct = (int) std::min<int64_t> (99, writePos_ * 100 / captureFrames_);
            if (pct / 10 != lastPct_ / 10 || lastPct_ < 0)
            {
                lastPct_ = pct;
                setStatus (StatusCode::Capturing, recordingBank_, (pct / 10) * 10);
            }
            if (writePos_ >= captureFrames_) captureDone = true;       // se cierra al final de la muestra: el loop entra en la siguiente
        }

        // Loops
        float loopL = 0.0f, loopR = 0.0f;
        for (int vi = 0; vi < 2; ++vi)
        {
            Voice& v = voices_[vi];
            if (! v.active) continue;
            float vl, vr;
            const bool wrapped = readVoice (v, vl, vr, params_.autoFade);
            loopL += vl;
            loopR += vr;
            if (wrapped && vi == cur_ && v.fadeTotal == 0 && loopPlaying_ && pendingBank_ >= 0)
                swapNow = true;                                         // el ciclo acaba: entra el loop en cola
        }

        const float dg = dry_.next();
        const float lg = loop_.next();
        const float vg = vol_.next();
        const float ol = (rawL * dg + loopL * lg + tone) * vg;
        const float orr = (rawR * dg + loopR * lg + tone) * vg;
        outL[i] = ol;
        outR[i] = orr;
        blockOutPk[0] = std::max (blockOutPk[0], std::fabs (ol));
        blockOutPk[1] = std::max (blockOutPk[1], std::fabs (orr));

        if (captureDone) finishCapture();
        if (swapNow && pendingBank_ >= 0 && loopPlaying_) activateBank (pendingBank_, false);
    }

    // Estado para la interfaz
    if (waitingCapture_ && waitArmed_ && ! capturing_)
        setStatus (StatusCode::Preroll, 0, (int) std::lround ((double) waitFrames_ / sr_ * 10.0));

    uiCaptureMode_.store (captureMode_, std::memory_order_relaxed);
    uiPlayOn_.store (playOn_, std::memory_order_relaxed);
    uiActive_.store (activeBank_, std::memory_order_relaxed);
    uiPending_.store (pendingBank_ < 0 && loopPlaying_ ? followWaiting_ : pendingBank_, std::memory_order_relaxed);
    uiRecording_.store (capturing_ ? recordingBank_ : -1, std::memory_order_relaxed);
    uiLoopPlaying_.store (loopPlaying_, std::memory_order_relaxed);
    uiBpm_.store ((float) tempo(), std::memory_order_relaxed);
    uiHaveTempo_.store (host_.haveTempo, std::memory_order_relaxed);
    uiStretch_.store (params_.stretch, std::memory_order_relaxed);
    uiSpeed_.store ((float) speedFor (activeBank_), std::memory_order_relaxed);
    for (int s = 0; s < kSlots; ++s)
    {
        float ph = 0.0f;
        const Voice& v = voices_[cur_];
        if (loopPlaying_ && v.active && v.slot == s && slots_[s].frames > 0)
            ph = (float) (v.pos / (double) slots_[s].frames);
        uiPhase_[s].store (ph, std::memory_order_relaxed);
    }
    for (int c = 0; c < 2; ++c)
    {
        if (blockInPk[c] > uiIn_[c].load (std::memory_order_relaxed)) uiIn_[c].store (blockInPk[c], std::memory_order_relaxed);
        if (blockOutPk[c] > uiOut_[c].load (std::memory_order_relaxed)) uiOut_[c].store (blockOutPk[c], std::memory_order_relaxed);
    }

    audioInside_.store (0);
}

} // namespace sl
