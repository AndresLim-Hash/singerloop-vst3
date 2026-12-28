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

/** Lo que mediría ahora una captura con LOOP LENGTH en SECCIÓN. */
struct SectionPlan
{
    enum Why { off, ok, noLink, stopped, session, noLocator } why = off;    // sólo con `ok` hay compases; si no, manda el número elegido
    int bars = 0;
    double beats = 0.0;
    juce::String until;                                                 // el localizador donde acaba
    bool operator== (const SectionPlan& o) const { return why == o.why && bars == o.bars && juce::approximatelyEqual (beats, o.beats) && until == o.until; }
};

class LiveInfo : private juce::Timer
{
public:
    explicit LiveInfo (Engine&);
    ~LiveInfo() override { stopTimer(); }

    /** Los dos interruptores: grabar hasta el localizador siguiente y seguir a la escena. Antes de empezar. */
    void setSwitches (std::atomic<float>* section, std::atomic<float>* scene) { sectionOn_ = section; sceneOn_ = scene; }

    //== Audio
    /** Antes de cada bloque: los compases hasta el localizador siguiente y el loop de la escena lanzada. */
    void beforeBlock (const HostInfo& h, double ppq, int numSamples, double sampleRate, Params&) noexcept;
    /** Después de cada bloque del motor. `ppq` y `h`, los del principio del bloque; `bars`, los compases elegidos. */
    void afterBlock (const HostInfo& h, double ppq, int bars) noexcept;
    float toneHz() const noexcept { return toneHz_.load (std::memory_order_relaxed); }

    //== Interfaz y guardado
    LoopInfo loop (int slot) const;
    void setLoop (int slot, LoopInfo);
    juce::String projectKey() const;                                    // «Re dórica»; vacío sin MASTER LINK o con la escala de Live apagada
    juce::String tonic() const;                                         // «Re», con las mismas condiciones
    SectionPlan sectionPlan() const;
    uint32_t version() const { return version_.load(); }                // cambia con cualquiera de los de arriba

    masterlink::Receiver& receiver() { return *link_; }
    /** Una vuelta del reloj. Público para las pruebas. */
    void poll();

private:
    void timerCallback() override { poll(); }
    void readProject();
    void readWhole (double to);
    void addChord (double beat, const masterlink::Event*);
    void readLocators (const masterlink::Info*);
    void followScene (const masterlink::Info*);
    void ask (int slot, double beat);                                   // pide un loop al audio; slot -1: anula lo pedido
    int loopOf (const juce::String& section) const;
    static bool isOn (const std::atomic<float>* p) { return p != nullptr && p->load() >= 0.5f; }

    Engine& engine_;
    std::shared_ptr<masterlink::Receiver> link_ { masterlink::Receiver::shared() };

    static constexpr double nowhere = std::numeric_limits<double>::quiet_NaN();
    std::atomic<double> hostBeat_ { nowhere };                          // NaN: el DAW está parado o no da la posición
    std::atomic<double> takeStart_ { nowhere }, takeBeats_ { 4.0 };
    std::atomic<uint32_t> takes_ { 0 };
    std::atomic<float> toneHz_ { 220.0f };
    int wasRecording_ = -1;                                             // audio
    std::atomic<float>* sectionOn_ = nullptr;
    std::atomic<float>* sceneOn_ = nullptr;
    std::atomic<double> hostBar_ { 4.0 }, hostInto_ { 0.0 };

    juce::SpinLock shared_;                                             // el audio sólo lo intenta: si está ocupado, vale lo del bloque anterior
    std::vector<double> locators_;                                      // en orden; vacío: apagado o no se sabe
    uint32_t askedId_ = 0;
    int askedSlot_ = -1;
    double askedBeat_ = nowhere;                                        // NaN: no se sabe cuándo entra
    int sectionBars_ = 0;                                               // audio
    Follow follow_;                                                     // audio
    double followBeat_ = nowhere;                                       // audio

    // sólo el reloj
    uint32_t seenTakes_ = 0;
    int slot_ = -1;
    bool settled_ = false;
    LoopInfo take_;
    bool following_ = false;
    int scene_ = -1, nextScene_ = -1;                                   // la que suena y la última anunciada
    juce::String sceneName_;
    double nextBeat_ = nowhere;

    mutable juce::CriticalSection lock_;
    std::array<LoopInfo, kSlots> loops_;
    juce::String key_, tonic_;
    SectionPlan plan_;
    std::atomic<uint32_t> version_ { 0 };
};

} // namespace sl
