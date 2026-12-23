// Pruebas del plugin entero (procesador + ventana) y capturas.   SingerLoopUiPreview <carpeta>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include "PluginEditor.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (! (c)) { ++failed; std::printf ("[FAIL] linea %d: %s\n", __LINE__, #c); } } while (0)

struct Host : juce::AudioPlayHead
{
    bool playing = true;
    double bpm = 100.0, beat = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setBpm (bpm);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setPpqPosition (beat);
        p.setPpqPositionOfLastBarStart (std::floor (beat / 4.0) * 4.0);
        return p;
    }
};

struct Rig
{
    SingerLoopProcessor p;
    Host host;
    juce::AudioBuffer<float> buf { 2, 512 };
    juce::int64 pos = 0;
    int tune = 0;
    bool silent = false;
    float lastPeak = 0.0f;

    Rig() { p.setPlayHead (&host); p.setPlayConfigDetails (2, 2, 48000.0, 512); }
    void prepare() { p.prepareToPlay (48000.0, 512); }

    float music (juce::int64 i) const        // golpes y un acorde, para que la onda parezca música
    {
        const double t = (double) i / 48000.0, beatLen = 60.0 / host.bpm;
        const double b = std::fmod (t, beatLen), h = std::fmod (t, beatLen * (tune == 1 ? 0.5 : 0.75)), bar = std::fmod (t, beatLen * 4.0) / (beatLen * 4.0);
        const double f = 110.0 * (1.0 + tune * 0.25);
        return (float) (0.50 * std::exp (-b * 9.0) * std::sin (6.2832 * 55.0 * b)
                        + 0.22 * std::exp (-h * 5.0) * (std::sin (6.2832 * f * t) + 0.6 * std::sin (6.2832 * f * 2.5 * t))
                        + 0.14 * std::sin (3.1416 * bar) * std::sin (6.2832 * f * 1.5 * t));
    }

    void run (double seconds, juce::MidiMessage* m = nullptr)
    {
        for (int k = 0, n = (int) std::ceil (seconds * 48000.0 / 512.0); k < n; ++k)
        {
            for (int s = 0; s < 512; ++s) { const float v = silent ? 0.0f : music (pos + s); buf.setSample (0, s, v); buf.setSample (1, s, v * 0.86f); }
            juce::MidiBuffer midi;
            if (m != nullptr && k == 0) midi.addEvent (*m, 0);
            p.processBlock (buf, midi);
            lastPeak = buf.getMagnitude (0, 512);
            pos += 512;
            if (host.playing) host.beat += 512.0 / 48000.0 * host.bpm / 60.0;
        }
    }
    void click (sl::Command c) { p.pressTrigger ((int) c, true); p.pressTrigger ((int) c, false); }
    void set (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    std::string status() { return sl::Engine::statusText (p.engine().getSnapshot()); }
};

static juce::File out;

static void save (SingerLoopEditor& e, const juce::String& name, float scale = 2.0f)
{
    e.refreshNow (true);
    auto img = e.createComponentSnapshot (e.getLocalBounds(), true, scale);
    const auto f = out.getChildFile (name + ".png");
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
}

static std::unique_ptr<SingerLoopEditor> open (Rig& r) { return std::unique_ptr<SingerLoopEditor> (static_cast<SingerLoopEditor*> (r.p.createEditor())); }

static void checkGuide (SingerLoopEditor& e, const juce::String& what)
{
    auto& g = e.guide();
    const auto window = g.getLocalBounds().toFloat();
    for (int i = 0; i < g.stepCount(); ++i)
    {
        g.showStep (i);
        const bool ok = window.contains (g.bubbleArea()) && (g.step (i).target == nullptr || (! g.targetArea().isEmpty() && ! g.bubbleArea().intersects (g.spotArea())));
        ++checks;
        if (! ok) { ++failed; std::printf ("[FAIL] %s, paso %d\n", what.toRawUTF8(), i + 1); }
    }
}

static juce::Component* byId (juce::Component& c, const juce::String& id)
{
    if (c.getComponentID() == id) return &c;
    for (auto* k : c.getChildren()) if (auto* f = byId (*k, id)) return f;
    return nullptr;
}

// Un toque de ratón de verdad, más corto que un repintado (trackpad, pantalla táctil). JUCE vuelve entonces a "pulsar" el botón
// un momento para que se vea: la orden tiene que salir una sola vez.
static void tap (SingerLoopEditor& e, const juce::String& id)
{
    auto* c = byId (e, id);
    CHECK (c != nullptr);
    if (c == nullptr) return;
    const auto at = c->getLocalBounds().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    auto event = [&] (int mods) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (mods), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, at, now, 1, false); };
    c->mouseDown (event (juce::ModifierKeys::leftButtonModifier));
    c->mouseUp (event (juce::ModifierKeys::leftButtonModifier));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    SingerLoopEditor::allowAutomaticTour = false;
    out = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? juce::String::fromUTF8 (argv[1]) : juce::String ("."));
    out.createDirectory();

    Rig r;
    r.prepare();
    r.run (0.05);
    CHECK (std::isinf (r.p.getTailLengthSeconds()));
    CHECK (! r.p.tourShown);
    { auto e = open (r); save (*e, "vacio"); }

    // tres loops: A 4 compases, B 2, C 1
    r.set (sl::ids::bars, 2); r.set (sl::ids::recSlot, 0);
    r.click (sl::Command::Capture); r.run (0.6);
    { auto e = open (r); save (*e, "esperando"); }
    r.run (2.4 + 4.0);
    CHECK (r.status().rfind ("CAPTURING-A", 0) == 0);
    { auto e = open (r); save (*e, "grabando"); }
    r.run (8.0);
    CHECK (r.status() == "LOOPING-A");
    r.tune = 1; r.set (sl::ids::bars, 1); r.set (sl::ids::recSlot, 1);
    r.click (sl::Command::Capture); r.run (2.4 + 4.8 + 0.3);
    CHECK (r.status() == "TAKE-READY" || r.status() == "LOOPING-B");
    r.run (10.0);
    CHECK (r.status() == "LOOPING-B");
    r.tune = 2; r.set (sl::ids::bars, 0); r.set (sl::ids::recSlot, 2);
    r.click (sl::Command::Capture); r.run (2.4 + 2.4 + 0.2);
    r.run (5.0);
    CHECK (r.status() == "LOOPING-C");
    r.click (sl::Command::SlotA); r.run (2.6);
    CHECK (r.status() == "LOOPING-A");
    r.run (3.2);
    { auto e = open (r); save (*e, "sonando"); save (*e, "sonando_60", 0.6f); }
    r.click (sl::Command::SlotB); r.run (0.05);
    CHECK (r.status() == "SWITCH-QUEUED");
    { auto e = open (r); save (*e, "en_cola"); }
    r.click (sl::Command::NextBar); r.run (2.5);
    CHECK (r.status() == "LOOPING-B");

    // el loop sigue sonando con la entrada en silencio y el transporte parado
    r.host.playing = false; r.silent = true; r.run (1.0);
    CHECK (r.lastPeak > 0.01f || (r.run (0.3), r.lastPeak > 0.01f));

    // Momentary: un clic entero entre dos bloques de audio cuenta una vez (y sólo una)
    r.set (sl::ids::trigMode, 1); r.run (0.05);
    r.click (sl::Command::PlayStop); r.run (0.05);
    CHECK (r.status() == "STOPPED-B");
    r.run (0.3); CHECK (r.status() == "STOPPED-B");
    r.p.pressTrigger ((int) sl::Command::PlayStop, true); r.run (0.05); r.p.pressTrigger ((int) sl::Command::PlayStop, false); r.run (0.3);
    CHECK (r.status() == "LOOPING-B");
    r.set (sl::ids::trigMode, 0); r.run (0.2);

    // los mismos botones, tocados con el ratón, en los dos modos
    for (int mode = 0; mode < 2; ++mode)
    {
        r.set (sl::ids::trigMode, (float) mode); r.run (0.3);
        auto e = open (r);
        for (int k = 0; k < 3; ++k)
        {
            tap (*e, "playstop"); r.run (0.3); CHECK (r.status() == "STOPPED-B");
            tap (*e, "playstop"); r.run (0.3); CHECK (r.status() == "LOOPING-B");
        }
        tap (*e, "slot0"); r.run (0.05); CHECK (r.status() == "SWITCH-QUEUED");
        tap (*e, "slot1"); r.run (0.3); CHECK (r.status() == "QUEUE-CLEARED");
        tap (*e, "playstop"); r.run (0.3); tap (*e, "playstop"); r.run (0.3); CHECK (r.status() == "LOOPING-B");
    }
    r.set (sl::ids::trigMode, 0); r.run (0.3);

    // aprender una nota y usarla
    r.p.startMidiLearn ((int) sl::Command::PlayStop);
    auto note = juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100);
    r.run (0.3, &note); CHECK (r.p.midiLearnIndex() == -1 && r.status() == "LOOPING-B");
    r.run (0.3, &note); CHECK (r.status() == "STOPPED-B");
    { auto e = open (r); e->showMidiPanel (true); save (*e, "midi"); }

    // guardar y abrir; la segunda vez sale del guardado anterior y es idéntica
    r.p.tourShown = true;
    { auto e = open (r); e->setSize (800, 480); }
    juce::MemoryBlock one, two;
    auto t0 = juce::Time::getMillisecondCounterHiRes(); r.p.getStateInformation (one);
    auto t1 = juce::Time::getMillisecondCounterHiRes(); r.p.getStateInformation (two);
    auto t2 = juce::Time::getMillisecondCounterHiRes();
    std::printf ("guardar: %.0f ms la primera vez, %.1f ms la segunda; %.1f MB\n", t1 - t0, t2 - t1, (double) one.getSize() / 1048576.0);
    CHECK (one == two);
    Rig q;
    q.p.setStateInformation (one.getData(), (int) one.getSize());
    q.prepare(); q.silent = true; q.host.playing = false; q.run (0.05);
    CHECK (q.status() == "RESTORED:ABC");
    CHECK (q.p.tourShown && q.p.editorWidth == 800 && q.p.midiMappingText (1).startsWith ("Nota 60"));
    std::vector<float> a, b, c, d; sl::SlotMeta m, n;
    for (int s = 0; s < sl::kSlots; ++s)
    {
        CHECK (r.p.engine().exportSlot (s, a, b, m) && q.p.engine().exportSlot (s, c, d, n));
        CHECK (a == c && b == d && m.bars == n.bars && juce::approximatelyEqual (m.tempo, n.tempo));
    }
    q.click (sl::Command::PlayStop); q.run (0.5);
    CHECK (q.lastPeak > 0.001f);
    // abrir un proyecto con el plugin en marcha no pulsa ningún botón, tenga el valor que tenga cada uno
    for (int mode = 0; mode < 2; ++mode)
    {
        Rig z; z.prepare(); z.set (sl::ids::trigMode, (float) mode); z.run (0.3);
        Rig src; src.prepare(); src.set (sl::ids::trigMode, (float) mode);
        for (auto* id : sl::ids::triggers) src.set (id, 1.0f);
        juce::MemoryBlock st; src.p.getStateInformation (st);
        z.p.setStateInformation (st.getData(), (int) st.getSize()); z.run (0.3);
        CHECK (z.status() == "READY");
    }
    // un proyecto cortado a la mitad no rompe nada
    { Rig z; z.prepare(); z.p.setStateInformation (one.getData(), (int) one.getSize() / 2); z.run (0.05); CHECK (z.status().rfind ("RESTORED", 0) == 0 || z.status() == "READY"); }
    // un estado de la 1.0 instalada, si se da
    if (argc > 2)
    {
        juce::MemoryBlock old; juce::File (juce::String::fromUTF8 (argv[2])).loadFileAsData (old);
        Rig z; z.p.setStateInformation (old.getData(), (int) old.getSize()); z.prepare(); z.run (0.05);
        std::printf ("estado de la 1.0: %s\n", z.status().c_str());
        CHECK (z.status().rfind ("RESTORED", 0) == 0 && z.p.tourShown);
    }

    // tour y guías: cada paso señala algo visible y el bocadillo no lo tapa ni se sale
    {
        auto e = open (r);
        e->setSize (1000, 600);
        e->startTour (true);
        checkGuide (*e, "tour");
        for (int i : { 0, 3, 4, 9 }) { e->guide().showStep (i); save (*e, "tour_" + juce::String (i + 1)); }
        for (int s = 0; s < SingerLoopEditor::numSections; ++s) { e->startSectionGuide (s); checkGuide (*e, "seccion " + juce::String (s)); }
        e->startSectionGuide (SingerLoopEditor::secMidi); save (*e, "guia_midi");
        e->guide().stop();

        // posiciones de los controles, para las marcas de los manuales
        auto* o = new juce::DynamicObject();
        for (auto* k : e->canvas().getChildren())
            if (k->getComponentID().isNotEmpty()) { const auto z = k->getBounds(); o->setProperty (k->getComponentID(), juce::Array<juce::var> { z.getX(), z.getY(), z.getWidth(), z.getHeight() }); }
        out.getChildFile ("controles.json").replaceWithText (juce::JSON::toString (juce::var (o)));
    }
    std::printf ("%d comprobaciones, %d fallos\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
