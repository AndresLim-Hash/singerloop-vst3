// Lo que Singer Loop aprende de Ableton Live con MASTER LINK: la sección, la tonalidad y los acordes de cada toma, y la tónica para el TONO.
#pragma once

#include <array>
#include <atomic>
#include <limits>
#include <juce_events/juce_events.h>

#include "MasterLink.h"
#include "SingerLoopEngine.h"

namespace sl {

/** De dónde salió un loop. Todo puede faltar: sin MASTER LINK el loop es el de siempre. */
struct LoopInfo
{
    struct Chord { double beat = 0.0; juce::String name; };             // name vacío: sin acorde

    juce::String section, key;
    double beats = 0.0;                                                 // lo que dura el loop, en negras
    std::vector<Chord> chords;

    bool empty() const { return section.isEmpty() && key.isEmpty() && chords.empty(); }
    juce::String toText() const;                                        // para guardarlo con el proyecto
    static LoopInfo fromText (const juce::String&);
};

class LiveInfo : private juce::Timer
{
public:
    explicit LiveInfo (Engine&);
    ~LiveInfo() override { stopTimer(); }

    //== Audio
    /** Después de cada bloque del motor. `ppq` y `h`, los del principio del bloque; `bars`, los compases elegidos. */
    void afterBlock (const HostInfo& h, double ppq, int bars) noexcept;
    float toneHz() const noexcept { return toneHz_.load (std::memory_order_relaxed); }

    //== Interfaz y guardado
    LoopInfo loop (int slot) const;
    void setLoop (int slot, LoopInfo);
    juce::String projectKey() const;                                    // «Re dórica»; vacío sin MASTER LINK o con la escala de Live apagada
    juce::String tonic() const;                                         // «Re», con las mismas condiciones
    uint32_t version() const { return version_.load(); }                // cambia con cualquiera de los de arriba

    masterlink::Receiver& receiver() { return *link_; }
    /** Una vuelta del reloj. Público para las pruebas. */
    void poll();

private:
    void timerCallback() override { poll(); }
    void readProject();
    void readWhole (double to);
    void addChord (double beat, const masterlink::Event*);

    Engine& engine_;
    std::shared_ptr<masterlink::Receiver> link_ { masterlink::Receiver::shared() };

    static constexpr double nowhere = std::numeric_limits<double>::quiet_NaN();
    std::atomic<double> hostBeat_ { nowhere };                          // NaN: el DAW está parado o no da la posición
    std::atomic<double> takeStart_ { nowhere }, takeBeats_ { 4.0 };
    std::atomic<uint32_t> takes_ { 0 };
    std::atomic<float> toneHz_ { 220.0f };
    int wasRecording_ = -1;                                             // audio

    // sólo el reloj
    uint32_t seenTakes_ = 0;
    int slot_ = -1;
    bool settled_ = false;
    LoopInfo take_;

    mutable juce::CriticalSection lock_;
    std::array<LoopInfo, kSlots> loops_;
    juce::String key_, tonic_;
    std::atomic<uint32_t> version_ { 0 };
};

} // namespace sl
