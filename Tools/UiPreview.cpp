// Pruebas del plugin entero (procesador + ventana) y capturas.   SingerLoopUiPreview <carpeta>
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include <thread>
#include "PluginEditor.h"
#include "../Tests/FakeLive.h"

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
            if (k % 5 == 0) p.live().poll();           // el reloj de 50 ms, que aquí no corre solo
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

    // MASTER LINK: cada toma se queda con su sección, su tonalidad y sus acordes
    {
        Rig z; z.prepare();
        FakeLive live (z.p.live().receiver());
        const auto names = [] (const sl::LoopInfo& i) { juce::StringArray a; for (auto& c : i.chords) a.add (juce::String (c.beat, 1) + "=" + c.name); return a.joinIntoString (" "); };
        const auto label = [&] (const juce::String& id) { auto e = open (z); e->refreshNow (true); auto* c = byId (*e, id); return c != nullptr ? dynamic_cast<juce::Button*> (c)->getButtonText() : juce::String(); };
        const auto pitch = [&]                                    // cruces por cero del TONO en un segundo
        {
            z.set (sl::ids::tone, 1.0f); z.silent = true; z.run (0.2);
            int n = 0; float last = 0.0f;
            juce::MidiBuffer none;
            for (int k = 0; k < 94; ++k) { z.buf.clear(); z.p.processBlock (z.buf, none); for (int s = 0; s < 512; ++s) { const float v = z.buf.getSample (0, s); if (last < 0.0f && v >= 0.0f) ++n; last = v; } }
            z.set (sl::ids::tone, 0.0f); z.run (0.2); z.silent = false;
            return n / (94.0 * 512.0 / 48000.0);
        };
        z.run (0.1);
        CHECK (z.p.live().projectKey().isEmpty() && label (sl::ids::tone) == "TONO" && std::abs (pitch() - 220.0) < 1.5);
        live.key (2, 1709, "d\xc3\xb3rica"); z.run (0.1);
        CHECK (z.p.live().projectKey() == juce::String::fromUTF8 ("Re d\xc3\xb3rica") && label (sl::ids::tone).endsWith ("Re"));
        CHECK (std::abs (pitch() - 293.66) < 1.5);
        live.key (9, 1453, "menor", 432.0f); z.run (0.1); CHECK (std::abs (pitch() - 216.0) < 1.5);
        live.key (3, 2741, "mayor"); z.run (0.1); CHECK (std::abs (pitch() - 155.56) < 1.5);
        live.key (3, 0, "mayor"); z.run (0.1); CHECK (z.p.live().projectKey().isEmpty() && std::abs (pitch() - 220.0) < 1.5);

        // Session: la escena y sus acordes llegan un poco después del compás en que se lanza
        const std::vector<std::pair<float, const char*>> verse { { 0.0f, "Rem" }, { 4.0f, "Sol7" }, { 8.0f, "Do" }, { 12.0f, "La7" } }, chorus { { 0.0f, "Fa" }, { 8.0f, "Sol" } };
        live.key (2, 1709, "d\xc3\xb3rica"); live.scene (0, "Estrofa"); live.chords (verse, 16.0f, 0.0f);
        z.host.beat = 14.0; z.set (sl::ids::bars, 2); z.set (sl::ids::recSlot, 0); z.click (sl::Command::Capture); z.run (1.2 + 0.25);
        CHECK (z.status().rfind ("CAPTURING-A", 0) == 0);
        live.scene (1, "Estribillo"); live.chords (chorus, 16.0f, 16.0f);
        z.run (4.6); live.key (2, 1709, "d\xc3\xb3rica"); z.run (5.4);
        auto a = z.p.live().loop (0);
        CHECK (z.status() == "LOOPING-A" && a.section == "Estribillo" && a.key == juce::String::fromUTF8 ("Re d\xc3\xb3rica") && std::abs (a.beats - 16.0) < 0.01);
        CHECK (names (a) == "0.0=Fa 8.0=Sol");
        if (names (a) != "0.0=Fa 8.0=Sol") std::printf ("   %s\n", names (a).toRawUTF8());

        // cambio de escena a media toma, ya pasada la mitad: los acordes siguen lo que suena y el nombre es el del principio
        live.key (2, 1709, "d\xc3\xb3rica"); live.scene (0, "Estrofa"); live.chords (verse, 16.0f, 0.0f);
        z.host.beat = 30.0; z.tune = 1; z.set (sl::ids::recSlot, 1); z.click (sl::Command::Capture); z.run (1.2 + 7.0);
        live.scene (1, "Estribillo"); live.chords ({ { 0.0f, "Sib" } }, 4.0f, 32.0f); z.run (3.0);
        a = z.p.live().loop (1);
        CHECK (a.section == "Estrofa" && names (a).startsWith ("0.0=Rem 4.0=Sol7 8.0=Do") && names (a).endsWith ("=Sib"));

        // Arrangement: el localizador anterior; escena sin nombre; sin acordes
        live.key (2, 1709, "d\xc3\xb3rica"); live.scene (-1, ""); live.locators ({ { 0.0f, "Intro" }, { 32.0f, "Puente" }, { 64.0f, "Final" } }); live.chords ({ { 0.0f, "" } }, 4.0f, 0.0f);
        z.host.beat = 38.0; z.tune = 2; z.set (sl::ids::bars, 1); z.set (sl::ids::recSlot, 2); z.click (sl::Command::Capture); z.run (1.2 + 5.0);
        a = z.p.live().loop (2);
        CHECK (a.section == "Puente" && names (a).isEmpty() && a.key.isNotEmpty());
        z.run (10.0); z.click (sl::Command::SlotA); z.run (6.0); live.key (2, 1709, "d\xc3\xb3rica"); z.run (0.1);
        z.p.live().setLoop (1, [&] { auto i = z.p.live().loop (1); i.chords.back() = { 12.0, "La7" }; i.chords.resize (4); return i; }());
        {
            auto e = open (z); e->refreshNow (true);
            // el rótulo del primer acorde se dibuja aunque sea tan corto como «Fa»
            const auto img = byId (*e, "wave0")->createComponentSnapshot (byId (*e, "wave0")->getLocalBounds(), true, 2.0f);
            int white = 0;
            for (int y = 4; y < 44; ++y) for (int x = 8; x < 64; ++x) if (const auto c = img.getPixelAt (x, y); c.getBrightness() > 0.8f && c.getSaturation() < 0.2f) ++white;
            CHECK (white > 20);
            save (*e, "live");
        }

        // se guarda con el proyecto, y sin MASTER LINK se sigue leyendo
        juce::MemoryBlock st; z.p.getStateInformation (st);
        Rig y; y.p.setStateInformation (st.getData(), (int) st.getSize()); y.prepare(); y.run (0.1);
        for (int s = 0; s < sl::kSlots; ++s) CHECK (y.p.live().loop (s).toText() == z.p.live().loop (s).toText() && y.p.live().loop (s).section.isNotEmpty());
        y.p.setStateInformation (one.getData(), (int) one.getSize()); y.run (0.1);
        for (int s = 0; s < sl::kSlots; ++s) CHECK (y.p.live().loop (s).empty());

        // el proyecto pasa a otra tonalidad: la onda lo avisa
        live.key (5, 2741, "mayor"); z.run (0.1);
        { auto e = open (z); e->refreshNow (true); auto* w = dynamic_cast<juce::SettableTooltipClient*> (byId (*e, "wave0")); CHECK (w != nullptr && w->getTooltip().contains ("otra")); }

        // regrabar sin MASTER LINK (o con una escena sin nombre) no deja el rótulo antiguo
        live.key (5, 0, ""); live.scene (3, "4"); z.host.beat = 0.5; z.set (sl::ids::bars, 0); z.set (sl::ids::recSlot, 2); z.click (sl::Command::Capture); z.run (6.0);
        a = z.p.live().loop (2);
        CHECK (a.section == "Escena 4" && a.key.isEmpty());
        // parar el DAW a mitad y cancelar no rompe nada
        z.set (sl::ids::recSlot, 1); z.host.playing = false; z.click (sl::Command::Capture); z.run (3.0); z.click (sl::Command::Capture); z.run (0.3);
        CHECK (z.p.live().loop (1).section.isEmpty() && z.p.live().loop (1).chords.empty());
    }

    // SECCIÓN: hasta el localizador siguiente. 100 BPM: un compás son 2,4 s
    {
        Rig z; z.prepare();
        FakeLive live (z.p.live().receiver());
        using W = sl::SectionPlan;
        const auto keep = [&] { live.key (0, 0, ""); };                 // sigue ahí
        const auto run = [&] (double s) { while (s > 0.0) { keep(); z.run (std::min (s, 2.0)); s -= 2.0; } };
        const auto take = [&] (int slot, double from, double seconds)
        {
            z.host.beat = from; z.set (sl::ids::recSlot, (float) slot); z.click (sl::Command::Capture); run (seconds);
            std::vector<float> a, b; sl::SlotMeta m; return z.p.engine().exportSlot (slot, a, b, m) ? m.bars : -1;
        };
        z.set (sl::ids::bars, 1);
        live.scene (-1, ""); live.locators ({ { 40.0f, "Final" }, { 0.0f, "Intro" }, { 16.0f, "Estrofa" }, { 29.0f, "Puente" } });     // sin orden, y uno fuera del compás
        run (0.2);
        CHECK (z.p.live().sectionPlan().why == W::off && take (0, 2.0, 8.0) == 2);                  // apagado: el número
        z.set (sl::ids::section, 1.0f);
        z.host.beat = 2.0; run (0.2);
        auto plan = z.p.live().sectionPlan();
        CHECK (plan.why == W::ok && plan.bars == 3 && plan.until == "Estrofa");
        z.click (sl::Command::PlayStop); run (0.1);
        CHECK (take (0, 2.0, 1.2 + 7.2 + 0.5) == 3);
        CHECK (z.p.live().loop (0).section == "Intro" && std::abs (z.p.live().loop (0).beats - 12.0) < 0.01);
        CHECK (take (1, 14.0, 1.2 + 7.2 + 0.5) == 3);                                               // 29 cae en el compás 28; justo en el localizador, cuenta el siguiente
        CHECK (z.p.live().loop (1).section == "Estrofa");
        z.host.beat = 38.0; run (0.2);
        CHECK (z.p.live().sectionPlan().why == W::noLocator && take (2, 38.0, 1.2 + 4.8 + 0.5) == 2);    // nada delante: el número
        live.scene (0, "Tema"); run (0.2); CHECK (z.p.live().sectionPlan().why == W::session);
        live.scene (-1, ""); z.host.playing = false; run (0.2); CHECK (z.p.live().sectionPlan().why == W::stopped);
        z.host.playing = true; z.host.beat = 2.0; run (0.2);
        {
            auto e = open (z); e->refreshNow (true); save (*e, "seccion");
            CHECK (byId (*e, sl::ids::section) != nullptr);
        }
    }

    // SEGUIR ESCENA
    {
        Rig z; z.prepare();
        FakeLive live (z.p.live().receiver());
        const auto run = [&] (double s) { while (s > 0.0) { live.key (0, 0, ""); z.run (std::min (s, 2.0)); s -= 2.0; } };
        const auto to = [&] (double beat) { while (z.host.beat < beat - 1.0e-6) run (512.0 / 48000.0); };
        z.set (sl::ids::bars, 0);
        live.locators ({}); live.next(); run (0.1);
        const char* const scenes[] = { "Estrofa", "Estribillo", "" };
        for (int i = 0; i < 3; ++i)
        {
            live.scene (i, scenes[i]); z.tune = i;
            z.host.beat = 2.0; z.set (sl::ids::recSlot, (float) i); z.click (sl::Command::Capture); run (1.2 + 2.4 + 2.6);
        }
        CHECK (z.status() == "LOOPING-C" && z.p.live().loop (2).section == "Escena 3");
        // apagado: nada
        live.scene (0, "Estrofa"); run (3.0); CHECK (z.status() == "LOOPING-C");
        // al encenderlo, lo que suena se queda
        z.set (sl::ids::scene, 1.0f); run (3.0); CHECK (z.status() == "LOOPING-C");
        // anunciada: espera a su pulso, sin cambiar al acabar el ciclo, y entra en él
        z.host.beat = 0.5; live.next (1, "Estribillo", 12.0f); to (3.0);
        CHECK (z.status() == "SCENE-QUEUED");
        { auto e = open (z); e->refreshNow (true); save (*e, "escena"); }
        to (11.4); CHECK (z.p.engine().playingSlot() == 2);
        to (11.9); live.next(); run (0.02); CHECK (z.p.engine().playingSlot() == 2);                 // Live la da por lanzada un momento antes
        to (12.1); CHECK (z.status() == "LOOPING-B");
        live.scene (1, "Estribillo"); run (0.3); CHECK (z.status() == "LOOPING-B");
        // la fase: el loop empezó en el pulso 12
        to (13.0); { const float ph = z.p.engine().getSnapshot().phase[1]; CHECK (std::abs (ph - (float) ((z.host.beat - 12.0) / 4.0)) < 0.004f); }
        // anulada a tiempo
        live.next (0, "Estrofa", 24.0f); to (16.0); CHECK (z.status() == "SCENE-QUEUED"); live.next(); to (25.0); CHECK (z.status() == "LOOPING-B");
        // el usuario se queda con el que suena: la escena entra y no se lo quita
        live.next (0, "Estrofa", 32.0f); to (28.0); z.click (sl::Command::SlotB); to (32.1); live.next(); live.scene (0, "Estrofa"); run (6.0); CHECK (z.status() == "LOOPING-B" || z.status() == "QUEUE-CLEARED"); CHECK (z.p.engine().playingSlot() == 1);
        // sin aviso (dispositivo antiguo o cuantización apagada): a la cola
        live.scene (2, ""); run (0.15); CHECK (z.status() == "SWITCH-QUEUED"); run (2.6); CHECK (z.status() == "LOOPING-C");
        // escena sin loop: sigue el que suena
        live.scene (7, "Outro"); run (3.0); CHECK (z.status() == "LOOPING-C");
        // parado: lo elige sin sonar
        z.click (sl::Command::PlayStop); run (0.3); live.scene (0, "Estrofa"); run (0.3); CHECK (z.status() == "SELECTED-A" && z.p.engine().playingSlot() == -1);
        z.click (sl::Command::PlayStop); run (3.0); CHECK (z.status() == "LOOPING-A");
        // MASTER LINK desaparece con una escena en cola: no se queda esperando
        live.next (1, "Estribillo", (float) (std::floor (z.host.beat) + 400.0)); run (0.2); CHECK (z.status() == "SCENE-QUEUED");
        std::this_thread::sleep_for (std::chrono::milliseconds (3100)); z.run (0.2); CHECK (z.status() == "LOOPING-A");
        // los dos interruptores se guardan con el proyecto
        z.set (sl::ids::section, 1.0f);
        juce::MemoryBlock st; z.p.getStateInformation (st);
        Rig y; y.p.setStateInformation (st.getData(), (int) st.getSize());
        CHECK (y.p.apvts.getRawParameterValue (sl::ids::scene)->load() > 0.5f && y.p.apvts.getRawParameterValue (sl::ids::section)->load() > 0.5f);
        y.p.setStateInformation (one.getData(), (int) one.getSize());
    }

    // tour y guías: cada paso señala algo visible y el bocadillo no lo tapa ni se sale
    {
        auto e = open (r);
        e->setSize (1000, 600);
        e->startTour (true);
        checkGuide (*e, "tour");
        for (int i : { 0, 3, 4, 9, 12, 13 }) { e->guide().showStep (i); save (*e, "tour_" + juce::String (i + 1)); }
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
