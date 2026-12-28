#include "PluginEditor.h"
#include "Widgets.h"

using namespace sl_ui;

bool SingerLoopEditor::allowAutomaticTour = true;

namespace {

using R = juce::Rectangle<int>;

constexpr const char* kVersion = JucePlugin_VersionString;

// Paneles del lienzo
const R rStatus (12, 64, 976, 38), rLoops (12, 110, 976, 290), rRecord (12, 408, 376, 180), rPlay (396, 408, 250, 180),
        rLoop (654, 408, 150, 180), rOutput (812, 408, 176, 180);

juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Blackpanda/Singer Loop/ajustes.xml");
}

juce::File manualFile (bool complete)
{
    const auto base = juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Blackpanda/Singer Loop/Manual");
    return base.getChildFile (complete ? u8 ("Singer Loop — Guía completa.pdf") : u8 ("Singer Loop — Guía rápida.pdf"));
}

juce::String sectionName (int s)
{
    static const char* const names[] = { "Cabecera", "Loops", "Grabar", "Reproducir", "Ajustes del loop", "Niveles", "MIDI", "Montaje en tu DAW" };
    return u8 (names[juce::jlimit (0, SingerLoopEditor::numSections - 1, s)]);
}

juce::Colour sectionColour (int s)
{
    switch (s)
    {
        case SingerLoopEditor::secRecord: return Theme::accent2;
        case SingerLoopEditor::secPlay:   return Theme::good;
        case SingerLoopEditor::secLoop:
        case SingerLoopEditor::secMidi:   return Theme::violet;
        default:                          return Theme::accent;
    }
}

/** Qué significa el mensaje de STATUS y qué se puede hacer ahora. */
juce::String meaningOf (const sl::Snapshot& s)
{
    using C = sl::StatusCode;
    const auto letter = slotLetter (juce::jlimit (0, 2, s.statusSlot));
    switch (s.status)
    {
        case C::Ready:         return u8 ("Listo. Elige compases y slot, y pulsa CAPTURE.");
        case C::Preroll:       return u8 ("Esperando al próximo compás para grabar. CAPTURE otra vez lo cancela.");
        case C::Capturing:     return u8 ("Grabando en el slot ") + letter + u8 (". Al terminar suena solo.");
        case C::Looping:       return "Suena el loop " + letter + u8 (", con independencia del transporte.");
        case C::Stopped:       return "Loop " + letter + u8 (" parado. PLAY lo vuelve a arrancar.");
        case C::Selected:      return "Loop " + letter + u8 (" elegido. Pulsa PLAY para que suene.");
        case C::TakeReady:     return u8 ("Toma nueva en cola: entra al acabar el ciclo, o antes con NEXT BAR.");
        case C::SwitchQueued:  return u8 ("Cambio en cola: entra al acabar el ciclo, o antes con NEXT BAR.");
        case C::SwapNextBar:   return u8 ("El cambio entra en el próximo compás.");
        case C::Waiting:       return u8 ("Espera al próximo compás para empezar a sonar.");
        case C::QueueCleared:  return u8 ("Cambio cancelado: sigue el loop que sonaba.");
        case C::Restored:      return u8 ("Loops recuperados del proyecto, parados. Pulsa PLAY.");
        case C::EmptySlot:     return "El slot " + letter + u8 (" está vacío: graba algo en él primero.");
        case C::RecSlot:       return "El slot " + letter + u8 (" se está grabando ahora.");
        case C::ActiveSlot:    return u8 ("Ese loop está sonando: elige otro REC SLOT o páralo antes.");
        case C::NoLoop:        return u8 ("Todavía no hay ningún loop grabado.");
        case C::NoPendingLoop: return u8 ("No hay ningún cambio en cola.");
        case C::NoOtherLoop:   return u8 ("No hay otro loop al que cambiar.");
        case C::Aborted:       return u8 ("Captura cancelada: ese slot queda vacío.");
        case C::TooLong:       return u8 ("No caben tantos compases a este tempo (máximo 118 s). Baja LOOP LENGTH o apaga SECCIÓN.");
        case C::SceneQueued:   return u8 ("El loop ") + letter + u8 (" entra con la escena lanzada en Live. NEXT BAR lo adelanta.");
        case C::SilentTake:    return u8 ("La toma no tiene audio: revisa la entrada de la pista (Audio From).");
    }
    return {};
}

} // namespace

// ================================================================================================ contenido

class SingerLoopEditor::Content : public juce::Component
{
public:
    explicit Content (SingerLoopProcessor& p)
        : proc (p),
          bars (p.apvts, sl::ids::bars, { "1", "2", "4", "8", "16", "32" }, { Theme::accent2 },
                u8 ("LOOP LENGTH: compases que dura la próxima captura.")),
          toLocator (p.apvts, sl::ids::section, u8 ("SECCIÓN"),
                   u8 ("SECCIÓN: la captura dura hasta el localizador siguiente de Live, redondeando a compases enteros. Necesita MASTER LINK y el Arrangement en marcha. "
                       "Si no hay localizador delante, vale el número elegido."), Theme::accent2),
          recSlot (p.apvts, sl::ids::recSlot, { "A", "B", "C" }, { slotColour (0), slotColour (1), slotColour (2) },
                   u8 ("REC SLOT: dónde se graba la próxima captura. El loop que está sonando no se puede pisar.")),
          stopMode (p.apvts, sl::ids::stopMode, { "SILENCIO", "MAIN" }, { Theme::good },
                    u8 ("AL PARAR: qué oye el cantante al pulsar STOP. SILENCIO: nada. MAIN: la mezcla que entra en la pista.")),
          autoFade (p.apvts, sl::ids::autoFade, "AUTO FADE",
                    u8 ("AUTO FADE: fundido de 8 ms al entrar, al salir y en cada vuelta del loop. Evita clics en el empalme."), Theme::violet),
          stretch (p.apvts, sl::ids::stretch, "TIME STRETCH",
                   u8 ("TIME STRETCH: el loop sigue el tempo del proyecto sin cambiar de tono. Apagado, suena a su velocidad original."), Theme::violet),
          followScene (p.apvts, sl::ids::scene, "SEGUIR ESCENA",
                 u8 ("SEGUIR ESCENA: al lanzar una escena en Live, entra con ella el loop que grabaste en esa escena. Si no hay ninguno, sigue el que suena. "
                     "Con el loop parado, solo lo elige. Necesita MASTER LINK."), Theme::violet),
          tone (p.apvts, sl::ids::tone, "TONO",
                u8 ("TONO de prueba: seno de 220 Hz a -14 dB. Sirve para comprobar los auriculares y la grabación. Con MASTER LINK en Live, da la tónica del proyecto. Al abrir el proyecto siempre está apagado."), Theme::warning),
          input (p.apvts, sl::ids::input, "Entrada", u8 ("Volumen de lo que entra, de -60 a +12 dB. Cambia lo que se graba. Los loops ya grabados no cambian. Doble clic: 0 dB."), Theme::accent),
          volume (p.apvts, sl::ids::volume, "Salida", u8 ("Volumen de todo lo que sale del plugin, de -60 a +6 dB. Doble clic: 0 dB."), Theme::accent),
          waves { WaveView (p.engine(), 0), WaveView (p.engine(), 1), WaveView (p.engine(), 2) },
          midiPanel (p)
    {
        addPanel (secLoops, rLoops, "LOOPS", Theme::accent);
        addPanel (secRecord, rRecord, "GRABAR", Theme::accent2);
        addPanel (secPlay, rPlay, "REPRODUCIR", Theme::good);
        addPanel (secLoop, rLoop, "LOOP", Theme::violet);
        addPanel (secOutput, rOutput, "NIVELES", Theme::accent);

        put (status, "status", rStatus);
        status.setTooltip (u8 ("STATUS. Verde: todo normal. Naranja: aviso, no se ha perdido nada."));

        // cabecera
        midiButton.setButtonText ("MIDI");
        midiButton.setTooltip (u8 ("Asigna notas, pads o CC a cada orden."));
        midiButton.setColour (juce::TextButton::textColourOffId, Theme::text);
        midiButton.onClick = [this] { showMidi (true); };
        put (midiButton, "midi", R (470, 14, 64, 28));
        helpButton.setButtonText ("?");
        helpButton.setTooltip (u8 ("Ayuda: el tour, la guía de cada sección y los manuales en PDF."));
        helpButton.setColour (juce::TextButton::buttonColourId, Theme::accent.withAlpha (0.28f));
        helpButton.setColour (juce::TextButton::textColourOffId, Theme::text);
        helpButton.onClick = [this] { showHelpMenu(); };
        put (helpButton, "help", R (542, 14, 28, 28));
        put (inMeter, "inMeter", R (672, 8, 316, 18));
        put (outMeter, "outMeter", R (672, 30, 316, 18));
        inMeter.setTooltip (u8 ("ENTRADA: lo que llega a la pista, ya con el volumen de entrada. Es lo que se graba."));
        outMeter.setTooltip (u8 ("SALIDA: lo que oye el cantante."));

        // loops
        for (int i = 0; i < sl::kSlots; ++i)
        {
            const int y = rowY (i);
            auto& b = slotButton[(size_t) i];
            b.setFontSize (26.0f);
            b.setTooltip ("Loop " + slotLetter (i) + u8 (". Con otro sonando, entra en cola y cambia al acabar el ciclo; con todo parado, lo elige para PLAY. "
                                                         "Pulsar el que ya suena cancela el cambio en cola."));
            trigger (b, (int) sl::Command::SlotA + i);
            put (b, "slot" + juce::String (i), R (rLoops.getX() + 12, y, 74, 78));
            put (waves[(size_t) i], "wave" + juce::String (i), R (rLoops.getX() + 206, y, rLoops.getWidth() - 218, 78));
            waves[(size_t) i].setTooltip (waveTip ({}, false));
        }

        // grabar
        const int rx = rRecord.getX() + 12;
        put (bars, sl::ids::bars, R (rx, 458, 152, 28));
        put (toLocator, sl::ids::section, R (rx + 156, 458, 72, 28));
        put (recSlot, sl::ids::recSlot, R (rx + 240, 458, 112, 28));
        capture.setFontSize (19.0f);
        capture.setTooltip (u8 ("CAPTURE: espera al próximo compás y graba. Púlsalo otra vez para cancelar."));
        trigger (capture, (int) sl::Command::Capture);
        put (capture, "capture", R (rx, 498, 352, 78));

        // reproducir
        const int px = rPlay.getX() + 12;
        playStop.setFontSize (17.0f);
        playStop.setTooltip (u8 ("PLAY / STOP: arranca o para el loop elegido. Con el DAW en marcha entra en el próximo compás."));
        trigger (playStop, (int) sl::Command::PlayStop);
        put (playStop, "playstop", R (px, 442, 128, 72));
        nextBar.setFontSize (12.5f);
        nextBar.setTooltip (u8 ("NEXT BAR: el loop en cola entra en el próximo compás, sin esperar al final del ciclo."));
        trigger (nextBar, (int) sl::Command::NextBar);
        put (nextBar, "nextbar", R (px + 136, 442, 90, 72));
        put (stopMode, sl::ids::stopMode, R (px, 546, 226, 30));

        // loop
        put (autoFade, sl::ids::autoFade, R (rLoop.getX() + 12, 440, 126, 27));
        put (stretch, sl::ids::stretch, R (rLoop.getX() + 12, 472, 126, 27));
        put (followScene, sl::ids::scene, R (rLoop.getX() + 12, 504, 126, 27));

        // niveles
        put (input, sl::ids::input, R (rOutput.getX() + 10, 440, 76, 98));
        put (volume, sl::ids::volume, R (rOutput.getX() + 90, 440, 76, 98));
        for (auto* k : { &input, &volume })
        {
            k->slider.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
            k->slider.updateText();
        }
        put (tone, sl::ids::tone, R (rOutput.getX() + 12, 546, 152, 30));

        for (auto [section, panel, title] : { std::tuple (secLoops, rLoops, "LOOPS"), { secRecord, rRecord, "GRABAR" }, { secPlay, rPlay, "REPRODUCIR" },
                                              { secLoop, rLoop, "LOOP" }, { secOutput, rOutput, "NIVELES" } })
        {
            auto* dot = dots.add (new HelpDot (sectionColour (section)));
            dot->setTooltip (u8 ("Guía de ") + sectionName (section) + u8 (", paso a paso. No cambia ningún ajuste."));
            dot->onClick = [this, s = (int) section] { startSection (s); };
            const int x = panel.getX() + 26 + (int) std::ceil (juce::GlyphArrangement::getStringWidth (Theme::caps (11.5f), title));
            put (*dot, "help-" + juce::String ((int) section), R (x, panel.getY() + 7, 18, 18));
        }

        midiPanel.onClose = [this] { showMidi (false); };
        addChildComponent (midiPanel);
        addChildComponent (guide);
        setSize (kDesignW, kDesignH);
        refresh (proc.engine().getSnapshot(), false);
    }

    void resized() override
    {
        midiPanel.setBounds (getLocalBounds());
        guide.setBounds (getLocalBounds());
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bg);
        g.setGradientFill (juce::ColourGradient (Theme::panelTop, 0.0f, 0.0f, Theme::panel, 0.0f, 56.0f, false));
        g.fillRect (0, 0, getWidth(), 56);
        g.setColour (Theme::panelEdge);
        g.fillRect (0, 55, getWidth(), 1);

        juce::AttributedString logo;
        logo.append ("Singer ", Theme::font (24.0f, true), Theme::text);
        logo.append ("Loop", Theme::font (24.0f, true), Theme::accent);
        logo.setJustification (juce::Justification::centredLeft);
        logo.draw (g, { 16.0f, 4.0f, 220.0f, 30.0f });
        text (g, u8 ("BLACKPANDA  \xc2\xb7  v") + kVersion, R (17, 34, 220, 14), Theme::caps (9.5f), Theme::dim);

        if (projectKey.isNotEmpty())                                   // sólo con MASTER LINK
        {
            text (g, "TONALIDAD", R (226, 10, 110, 14), Theme::caps (9.5f), Theme::dim);
            text (g, projectKey, R (226, 23, 118, 22), Theme::font (15.0f, true), Theme::text);
        }
        text (g, "TEMPO", R (352, 10, 50, 14), Theme::caps (9.5f), Theme::dim);
        text (g, juce::String (bpm, 1), R (352, 23, 70, 22), Theme::font (18.0f, true), haveTempo ? Theme::text : Theme::warning);
        text (g, haveTempo ? "BPM" : "sin host", R (402, 27, 56, 16), Theme::font (11.0f), Theme::dim);
        text (g, "ENTRADA", R (600, 8, 66, 18), Theme::caps (9.5f), Theme::dim);
        text (g, "SALIDA", R (600, 30, 66, 18), Theme::caps (9.5f), Theme::dim);
    }

    /** Los textos que van sobre los paneles (que son componentes hijos y taparían paint). */
    void paintOverPanels (juce::Graphics& g)
    {
        for (int i = 0; i < sl::kSlots; ++i)
        {
            const int x = rLoops.getX() + 98, y = rowY (i);
            const auto& info = slotInfo[(size_t) i];
            text (g, info.bars, R (x, y + 4, 100, 28), Theme::font (22.0f, true), info.colour);
            text (g, info.detail, R (x, y + 33, 104, 16), Theme::font (11.5f), Theme::dim);
            text (g, info.state, R (x, y + 53, 104, 16), Theme::caps (10.5f), info.stateColour);
        }
        text (g, lengthText, R (rRecord.getX() + 12, 440, 228, 15), Theme::font (11.5f), lengthColour);
        text (g, "REC SLOT", R (rRecord.getX() + 252, 440, 100, 15), Theme::font (11.5f), Theme::dim);
        text (g, "AL PARAR, el cantante oye", R (rPlay.getX() + 12, 526, 220, 15), Theme::font (11.5f), Theme::dim);
        text (g, "Velocidad", R (rLoop.getX() + 12, 537, 126, 15), Theme::font (11.5f), Theme::dim);
        text (g, speedText, R (rLoop.getX() + 12, 552, 126, 26), Theme::font (20.0f, true), stretching ? Theme::violet : Theme::dim);
    }

    void refresh (const sl::Snapshot& s, bool blink)
    {
        using B = BigButton;
        if (const auto v = proc.live().version(); v != liveVersion)
        {
            liveVersion = v;
            projectKey = proc.live().projectKey();
            plan = proc.live().sectionPlan();
            const auto tonic = proc.live().tonic();
            tone.setButtonText (tonic.isEmpty() ? juce::String ("TONO") : u8 ("TONO \xc2\xb7 ") + tonic);
            for (int i = 0; i < sl::kSlots; ++i)
            {
                const auto info = proc.live().loop (i);
                liveSection[(size_t) i] = info.section;
                const bool other = info.key.isNotEmpty() && projectKey.isNotEmpty() && info.key != projectKey;
                waves[(size_t) i].setInfo (info, other);
                waves[(size_t) i].setTooltip (waveTip (info, other));
            }
            repaint (0, 0, 470, 56);
        }
        // CAPTURE: parpadea en rojo mientras espera al compás y se queda rojo grabando
        if (s.captureMode == 2)      capture.set ("GRABANDO", Theme::danger, B::full);
        else if (s.captureMode == 1) capture.set (u8 ("ESPERANDO AL COMPÁS"), Theme::danger, blink ? B::full : B::on);
        else                         capture.set ("CAPTURE", Theme::accent2, B::on);

        playStop.set (s.playOn ? "STOP" : "PLAY", Theme::good, s.playOn ? (s.loopPlaying || blink ? B::full : B::on) : B::on);
        nextBar.set ("NEXT BAR", Theme::warning, s.pending >= 0 ? (blink ? B::full : B::on) : B::off);

        std::array<SlotInfo, 3> next;
        for (int i = 0; i < sl::kSlots; ++i)
        {
            auto& n = next[(size_t) i];
            const auto c = slotColour (i);
            const bool playing = s.loopPlaying && s.active == i, queued = s.pending == i, rec = s.recording == i;
            slotButton[(size_t) i].set (slotLetter (i), rec ? Theme::danger : c,
                                        rec || playing || (queued && blink) ? B::full : s.hasLoop[i] ? B::on : B::off);
            n.colour = rec ? Theme::danger : s.hasLoop[i] ? c : Theme::dim;
            n.stateColour = rec ? Theme::danger : playing ? c : queued ? Theme::warning : Theme::dim;
            n.state = rec ? "GRABANDO" : playing ? "SONANDO" : queued ? "EN COLA" : ! s.hasLoop[i] ? u8 ("VACÍO") : s.active == i ? "ELEGIDO" : "LISTO";
            n.bars = rec ? "REC" : s.hasLoop[i] ? juce::String (s.bars[i]) + (s.bars[i] == 1 ? u8 (" compás") : juce::String (" comp.")) : u8 ("\xe2\x80\x94");
            if (s.hasLoop[i] && ! rec && liveSection[(size_t) i].isNotEmpty())
            {
                n.detail = n.bars + u8 (" \xc2\xb7 ") + juce::String (s.tempo[i], 1) + " BPM";
                n.bars = liveSection[(size_t) i];                             // el nombre de la escena o del localizador
            }
            else if (s.hasLoop[i] && ! rec) n.detail = juce::String (s.seconds[i], 1) + u8 (" s \xc2\xb7 ") + juce::String (s.tempo[i], 1) + " BPM";
            waves[(size_t) i].update (s);
        }

        status.set (sl::Engine::statusText (s), meaningOf (s), s.kind == sl::StatusKind::Error ? Theme::danger : s.kind == sl::StatusKind::Warn ? Theme::accent2 : Theme::good);
        inMeter.setLevels (s.inPeak[0], s.inPeak[1]);
        outMeter.setLevels (s.outPeak[0], s.outPeak[1]);

        if (const auto [t, c] = describe (plan, s); t != lengthText || c != lengthColour)
        {
            lengthText = t; lengthColour = c;
            repaint (rRecord);
        }
        const auto speed = s.stretchOn ? u8 ("\xc3\x97") + juce::String (s.speed, 2) : juce::String ("Original");
        if (next != slotInfo || speed != speedText || std::abs (s.bpm - bpm) > 0.004 || s.haveTempo != haveTempo)
        {
            slotInfo = next; speedText = speed; stretching = s.stretchOn; bpm = s.bpm; haveTempo = s.haveTempo;
            repaint (0, 0, 470, 56);
            repaint (rLoops.withWidth (206));
            repaint (rLoop);
        }
    }

    // ---------------------------------------------------------------------------------------- ayuda
    void showMidi (bool shouldShow)
    {
        midiPanel.setVisible (shouldShow);
        if (shouldShow) { midiPanel.toFront (true); guide.toFront (false); }
    }

    void showHelpMenu()
    {
        if (guide.isRunning()) { guide.stop(); return; }
        juce::PopupMenu menu;
        menu.addItem (1, "Tour de Singer Loop");
        menu.addSectionHeader (u8 ("Guía de cada sección"));
        for (int s = 0; s < numSections; ++s) menu.addItem (10 + s, sectionName (s));
        menu.addSeparator();
        const auto quick = manualFile (false), full = manualFile (true);
        const auto missing = u8 (": lo pone el instalador");
        menu.addItem (2, u8 ("Guía rápida (PDF)") + (quick.existsAsFile() ? juce::String() : missing), quick.existsAsFile());
        menu.addItem (3, u8 ("Guía completa (PDF)") + (full.existsAsFile() ? juce::String() : missing), full.existsAsFile());
        menu.setLookAndFeel (&getLookAndFeel());
        juce::Component::SafePointer<Content> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (helpButton), [safe, quick, full] (int result)
        {
            if (safe == nullptr) return;
            if (result == 1) safe->startTour (false);
            else if (result == 2) quick.startAsProcess();
            else if (result == 3) full.startAsProcess();
            else if (result >= 10) safe->startSection (result - 10);
        });
    }

    static bool tourDisabledEverywhere()
    {
        juce::PropertiesFile settings (settingsFile(), {});
        return settings.getBoolValue ("tourNever", false);
    }

    void startTour (bool automatic)
    {
        proc.tourShown = true;
        showMidi (false);
        std::vector<Guide::Step> s;
        s.push_back ({ "Bienvenida a Singer Loop", u8 ("Graba unos compases de tu proyecto y se los deja sonando en bucle al cantante, aunque pares el DAW. "
                       "Este tour dura un minuto, no cambia ningún ajuste y puedes cerrarlo cuando quieras."), {}, {}, {}, {} });
        s.push_back (dawStep());
        s.push_back ({ u8 ("1. Cuánto y dónde grabar"), u8 ("LOOP LENGTH son los compases que se van a grabar. REC SLOT es el hueco: A azul, B verde o C naranja."),
                       areas ({ sl::ids::bars, sl::ids::recSlot }), u8 ("elige 4 compases y el slot A."), {}, {} });
        s.push_back ({ u8 ("2. CAPTURE"), u8 ("Espera a que empiece el próximo compás y graba justo los compases elegidos. Al terminar, el loop suena solo. "
                       "Otro clic mientras espera o graba lo cancela."), areas ({ "capture" }), u8 ("pon tu proyecto en marcha y pulsa CAPTURE."), {}, {} });
        s.push_back ({ "3. Tres loops a mano", u8 ("Cada slot guarda su loop. Pulsa A, B o C para cambiar: el nuevo entra en cola y cambia al acabar el ciclo, sin cortes."),
                       fixed (rLoops.withWidth (208)), {}, u8 ("graba la estrofa en A y el estribillo en B."), areas3 ({ "slot0", "slot1", "slot2" }) });
        s.push_back ({ "4. PLAY, STOP y NEXT BAR", u8 ("PLAY / STOP manda sobre el loop, no sobre el DAW. NEXT BAR hace que el loop en cola entre en el próximo compás."),
                       areas ({ "playstop", "nextbar" }), {}, {}, {} });
        s.push_back ({ u8 ("5. Qué se oye al parar"), u8 ("SILENCIO: el cantante no oye nada tras STOP. MAIN: vuelve a oír la mezcla."), areas ({ sl::ids::stopMode }), {}, {}, {} });
        s.push_back ({ "6. Ajustes del loop", u8 ("AUTO FADE quita los clics del empalme. TIME STRETCH hace que el loop siga el tempo del proyecto sin cambiar de tono."),
                       areas ({ sl::ids::autoFade, sl::ids::stretch }), {}, u8 ("deja AUTO FADE encendido."), {} });
        s.push_back ({ "7. Niveles", u8 ("Entrada: el volumen con el que se graba. Salida: el que llega a los auriculares. TONO manda un pitido para comprobar que el cantante oye."),
                       fixed (rOutput), {}, {}, areas3 ({ sl::ids::input, sl::ids::volume, sl::ids::tone }) });
        s.push_back ({ "8. STATUS", u8 ("Aquí lees siempre qué está pasando y qué hacer. Verde es normal; naranja, un aviso."), areas ({ "status" }), {}, {}, {} });
        s.push_back ({ "9. Manos libres", u8 ("Asigna una tecla, un pad o un pedal a cada orden con el botón MIDI. En Ableton Live, usa una pista MIDI armada con MIDI To = la pista de Singer Loop."),
                       areas ({ "midi" }), {}, {}, {} });
        s.push_back ({ "En Ableton Live, con MASTER LINK", u8 ("Pon el dispositivo MASTER LINK en una pista MIDI. Cada loop llevará el nombre de su escena o localizador, su tonalidad "
                       "y sus acordes, y TONO dará la tónica del proyecto. Hace falta Max for Live."),
                       areas ({ "wave0" }), {}, {}, {} });
        s.push_back ({ u8 ("Grabar una sección entera"), u8 ("Con MASTER LINK, SECCIÓN hace que la captura dure hasta el localizador siguiente del Arrangement, en compases enteros. Viene apagado."),
                       areas ({ sl::ids::section }), {}, u8 ("pon un localizador donde empieza cada parte."), {} });
        s.push_back ({ "El loop sigue a la escena", u8 ("Con MASTER LINK, SEGUIR ESCENA hace que, al lanzar una escena en Live, entre con ella el loop que grabaste ahí. Viene apagado."),
                       areas ({ sl::ids::scene }), {}, u8 ("graba un loop en cada escena."), {} });
        s.push_back ({ "Todo listo", u8 ("Los tres loops se guardan dentro de tu proyecto. Este botón vuelve a abrir el tour, las guías y los manuales en PDF."),
                       areas ({ "help" }), {}, {}, {} });
        guide.start (std::move (s), "Tour de Singer Loop", Theme::accent, automatic);
        guide.onFinished = [] (bool never)
        {
            if (! never) return;
            settingsFile().getParentDirectory().createDirectory();
            juce::PropertiesFile settings (settingsFile(), {});
            settings.setValue ("tourNever", true);
            settings.saveIfNeeded();
        };
    }

    void startSection (int section)
    {
        std::vector<Guide::Step> s;
        const auto add = [&] (const char* title, const char* body, std::function<R()> area, const char* tryIt = "", const char* tip = "")
        { s.push_back ({ u8 (title), u8 (body), std::move (area), u8 (tryIt), u8 (tip), {} }); };

        showMidi (section == secMidi);
        switch (section)
        {
            case secHeader:
                add ("Tempo", "El tempo que da tu DAW. En naranja, el DAW no lo está dando y se usan 120 BPM.", fixed (R (344, 6, 116, 44)));
                add ("Entrada y salida", "ENTRADA es lo que llega a la pista, con el volumen de entrada, y lo que se graba. SALIDA es lo que oye el cantante. En rojo, está saturando.", fixed (R (594, 4, 398, 48)),
                     "pon tu proyecto en marcha: ENTRADA debe moverse.");
                add ("STATUS", "El mensaje corto y, al lado, qué significa.", areas ({ "status" }));
                break;
            case secLoops:
                add ("Los botones A, B y C", "Relleno: suena. Parpadeando: en cola. Con borde de color: tiene un loop listo. Gris: vacío.", areas ({ "slot0", "slot1", "slot2" }),
                     "con un loop sonando, pulsa otro slot con audio y mira cómo entra al acabar el ciclo.");
                add ("Cambiar de idea", "Pulsa el loop que está sonando y el cambio en cola se cancela.", areas ({ "slot0" }));
                add ("La onda", "Las líneas marcan los compases; la línea blanca, por dónde va el loop. A la izquierda ves su duración y el tempo al que se grabó.", areas ({ "wave0", "wave1", "wave2" }));
                add ("Sección, tonalidad y acordes", "Con MASTER LINK en tu proyecto de Live, cada toma guarda el nombre de su escena o localizador, su tonalidad y los acordes de tu pista MIDI. "
                     "La tonalidad sale en naranja si el proyecto ya está en otra.", areas ({ "wave0", "wave1", "wave2" }), "", "en MASTER LINK, elige la pista de ACORDES.");
                break;
            case secRecord:
                add ("LOOP LENGTH", "De 1 a 32 compases, con un máximo de 118 segundos.", areas ({ sl::ids::bars }), "", "4 u 8 compases.");
                add ("SECCIÓN", "Con MASTER LINK y el Arrangement en marcha, graba hasta el localizador siguiente, en compases enteros. Encima lees cuántos serían ahora. "
                     "Si no hay localizador delante, vale el número.", areas ({ sl::ids::section }), "", "pon un localizador donde empieza cada parte.");
                add ("REC SLOT", "Dónde se graba. El loop que suena está protegido: para grabar encima, páralo antes.", areas ({ sl::ids::recSlot }));
                add ("CAPTURE", "Parpadea mientras espera al compás y se queda rojo grabando. Con el DAW parado cuenta un compás de espera. "
                     "Si ya sonaba otro loop, la toma nueva queda en cola.", areas ({ "capture" }));
                break;
            case secPlay:
                add ("PLAY / STOP", "Arranca o para el loop elegido. Con el DAW en marcha entra en el próximo compás; parado, al momento.", areas ({ "playstop" }));
                add ("NEXT BAR", "Se enciende cuando hay un loop en cola. Lo hace entrar en el próximo compás.", areas ({ "nextbar" }));
                add ("AL PARAR", "SILENCIO deja los auriculares en silencio tras STOP. MAIN devuelve la mezcla que entra en la pista.", areas ({ sl::ids::stopMode }));
                break;
            case secLoop:
                add ("AUTO FADE", "Un fundido de 8 ms en cada vuelta. Apágalo solo si el loop empalma perfecto y notas el fundido.", areas ({ sl::ids::autoFade }), "", "encendido.");
                add ("TIME STRETCH", "Estira o encoge el loop para seguir el tempo actual, sin cambiar el tono. Debajo ves la velocidad.", areas ({ sl::ids::stretch }), "",
                     "enciéndelo solo si cambias el tempo después de grabar.");
                add ("SEGUIR ESCENA", "Con MASTER LINK, al lanzar una escena en Live entra con ella el loop que grabaste en esa escena. Si no tiene loop, sigue el que suena. "
                     "Pulsa A, B o C para elegir tú: manda lo último que pidas.", areas ({ sl::ids::scene }), "graba un loop en cada escena y lánzalas.");
                break;
            case secOutput:
                add ("Entrada", "Sube o baja lo que entra antes de grabarlo. Los loops ya grabados no cambian. Doble clic vuelve a 0 dB.", areas ({ sl::ids::input }),
                     "con el proyecto en marcha, ajústala hasta que ENTRADA no llegue al rojo.");
                add ("Salida", "Afecta a todo lo que sale: la mezcla y los loops. No cambia lo que se graba. Doble clic vuelve a 0 dB.", areas ({ sl::ids::volume }));
                add ("TONO", "Un seno de 220 Hz para comprobar la salida. Con MASTER LINK da la tónica del proyecto, para que el cantante coja el tono. También se graba, así que apágalo antes de capturar.", areas ({ sl::ids::tone }));
                break;
            case secMidi:
                add ("Aprender", "Pulsa Aprender en la fila de una orden y toca la tecla, el pad o el CC. La misma tecla solo puede dar una orden.",
                     [this] { const auto b = midiPanel.box(); return b.withTrimmedTop (42).withHeight (208); });
                add ("Toggle o Momentary", "Solo para botones mapeados desde el DAW. Toggle: cada cambio de valor es una pulsación. Momentary: solo cuenta al pisar, ideal para pedales.",
                     [this] { const auto b = midiPanel.box(); return R (b.getX() + 14, b.getY() + 278, 492, 36); });
                break;
            default:
                s.push_back (dawStep());
                add ("Comprueba que llega audio", "Con el proyecto en marcha, ENTRADA debe moverse. Si no se mueve, revisa Audio From y Monitor.", areas ({ "inMeter" }));
                add ("Comprueba los auriculares", "Enciende TONO un momento: el cantante debe oír un pitido.", areas ({ sl::ids::tone }));
                break;
        }
        guide.start (std::move (s), u8 ("Guía: ") + sectionName (section), sectionColour (section));
        if (section == secMidi) guide.onFinished = [this] (bool) { showMidi (false); };
    }

    Guide guide;

private:
    struct SlotInfo
    {
        juce::String bars, detail, state;
        juce::Colour colour, stateColour;
        bool operator== (const SlotInfo& o) const { return bars == o.bars && detail == o.detail && state == o.state && colour == o.colour && stateColour == o.stateColour; }
        bool operator!= (const SlotInfo& o) const { return ! (*this == o); }
    };

    static Guide::Step dawStep()
    {
        return { u8 ("Dónde se pone"), u8 ("En una pista de audio propia. En Ableton Live: Audio From = Main, Monitor = In y Audio To = la salida de los auriculares del cantante. "
                 "No la mandes al Main: el plugin se grabaría a sí mismo."), {}, {}, {}, {} };
    }

    /** El rótulo de LOOP LENGTH: con SECCIÓN, lo que se grabaría ahora y por qué. */
    static std::pair<juce::String, juce::Colour> describe (const sl::SectionPlan& p, const sl::Snapshot& s)
    {
        using P = sl::SectionPlan;
        switch (p.why)
        {
            case P::off:       break;
            case P::noLink:    return { u8 ("Sin MASTER LINK: vale el número"), Theme::warning };
            case P::stopped:   return { u8 ("Con Live parado: vale el número"), Theme::warning };
            case P::session:   return { u8 ("Suena Session: vale el número"), Theme::warning };
            case P::noLocator: return { u8 ("Sin localizador delante: vale el número"), Theme::warning };
            case P::ok:
            {
                const auto n = juce::String (p.bars) + (p.bars == 1 ? u8 (" compás") : juce::String (" compases"));
                if (p.beats * 60.0 / std::max (20.0, s.bpm) > sl::kMaxCaptureSeconds) return { n + u8 (": no caben (máx. 118 s)"), Theme::warning };
                return { n + (p.until.isEmpty() ? juce::String (", hasta el localizador") : ", hasta " + p.until), Theme::accent2 };
            }
        }
        return { "LOOP LENGTH (compases)", Theme::dim };
    }

    static juce::String waveTip (const sl::LoopInfo& info, bool otherKey)
    {
        auto t = u8 ("La onda del loop, con sus compases y el cursor de reproducción.");
        if (info.section.isNotEmpty()) t << u8 ("\nSección: ") << info.section;
        if (info.key.isNotEmpty()) t << "\nTonalidad: " << info.key << (otherKey ? u8 (". El proyecto está ahora en otra.") : juce::String());
        juce::StringArray names;
        for (const auto& c : info.chords) if (c.name.isNotEmpty()) names.add (c.name);
        if (! names.isEmpty()) t << "\nAcordes: " << names.joinIntoString (" - ");
        return t;
    }

    static int rowY (int i) { return rLoops.getY() + 32 + i * 84; }

    static void text (juce::Graphics& g, const juce::String& t, R r, juce::Font f, juce::Colour c)
    {
        g.setColour (c);
        g.setFont (f);
        g.drawFittedText (t, r, juce::Justification::centredLeft, 1, 0.75f);
    }

    template <typename C> void put (C& c, const juce::String& id, R bounds)
    {
        c.setComponentID (id);
        c.setBounds (bounds);
        addAndMakeVisible (c);
    }

    void addPanel (int, R bounds, const juce::String& title, juce::Colour colour)
    {
        struct Backed : Panel
        {
            Backed (Content& o, juce::String t, juce::Colour c) : Panel (std::move (t), c), owner (o) {}
            void paint (juce::Graphics& g) override { Panel::paint (g); g.setOrigin (-getX(), -getY()); owner.paintOverPanels (g); }
            Content& owner;
        };
        auto* p = panels.add (new Backed (*this, title, colour));
        p->setInterceptsMouseClicks (false, false);
        p->setBounds (bounds);
        addAndMakeVisible (p);
    }

    void trigger (BigButton& b, int command)
    {
        b.onPress = [this, command] (bool down) { proc.pressTrigger (command, down); };
    }

    std::function<R()> fixed (R r) { return [r] { return r; }; }

    R areaOf (const juce::String& id) const
    {
        for (auto* c : getChildren())
            if (c->isVisible() && c->getComponentID() == id) return c->getBounds();
        return {};
    }

    std::function<R()> areas (juce::StringArray ids)
    {
        return [this, ids]
        {
            R all;
            for (const auto& id : ids) { const auto r = areaOf (id); all = all.isEmpty() ? r : all.getUnion (r); }
            return all;
        };
    }

    std::function<std::vector<R>()> areas3 (juce::StringArray ids)
    {
        return [this, ids] { std::vector<R> v; for (const auto& id : ids) v.push_back (areaOf (id)); return v; };
    }

    SingerLoopProcessor& proc;
    juce::OwnedArray<Panel> panels;
    juce::OwnedArray<HelpDot> dots;
    juce::TextButton midiButton, helpButton;
    MeterBar inMeter { Theme::dim }, outMeter { Theme::good };
    StatusDisplay status;
    Segments bars;
    ParamButton toLocator;
    Segments recSlot, stopMode;
    ParamButton autoFade, stretch, followScene, tone;
    Knob input, volume;
    std::array<WaveView, 3> waves;
    std::array<BigButton, 3> slotButton;
    BigButton capture, playStop, nextBar;
    MidiPanel midiPanel;

    std::array<SlotInfo, 3> slotInfo;
    std::array<juce::String, 3> liveSection;
    juce::String projectKey, lengthText { "LOOP LENGTH (compases)" };
    juce::Colour lengthColour = Theme::dim;
    sl::SectionPlan plan;
    uint32_t liveVersion = 0;
    juce::String speedText = "Original";
    bool stretching = false, haveTempo = false;
    double bpm = 120.0;
};

// ================================================================================================ editor

SingerLoopEditor::SingerLoopEditor (SingerLoopProcessor& p)
    : juce::AudioProcessorEditor (&p), processor_ (p)
{
    setLookAndFeel (&look_);
    content_ = std::make_unique<Content> (p);
    addAndMakeVisible (*content_);

    setResizable (true, true);
    setResizeLimits (kDesignW * 6 / 10, kDesignH * 6 / 10, kDesignW * 2, kDesignH * 2);
    getConstrainer()->setFixedAspectRatio ((double) kDesignW / (double) kDesignH);
    const int saved = p.editorWidth.load();
    const int width = saved > 0 ? juce::jlimit (kDesignW * 6 / 10, kDesignW * 2, saved) : kDesignW;
    setSize (width, juce::roundToInt ((double) width * kDesignH / kDesignW));
    startTimerHz (30);

    // La primera vez que se abre una instancia nueva: el tour, cuando la ventana ya está en pantalla.
    if (allowAutomaticTour && ! p.tourShown && ! Content::tourDisabledEverywhere())
    {
        juce::Component::SafePointer<SingerLoopEditor> safe (this);
        juce::Timer::callAfterDelay (500, [safe]
        {
            if (safe != nullptr && ! safe->guide().isRunning() && ! safe->processor_.tourShown)
                safe->startTour (true);
        });
    }
}

SingerLoopEditor::~SingerLoopEditor()
{
    stopTimer();
    content_.reset();
    setLookAndFeel (nullptr);
}

void SingerLoopEditor::startTour (bool automatic)       { content_->startTour (automatic); }
void SingerLoopEditor::startSectionGuide (int section)  { content_->startSection (section); }
void SingerLoopEditor::showMidiPanel (bool shouldShow)  { content_->showMidi (shouldShow); }
void SingerLoopEditor::refreshNow (bool blink)          { content_->refresh (processor_.engine().getSnapshot(), blink); }
Guide& SingerLoopEditor::guide()                        { return content_->guide; }
juce::Component& SingerLoopEditor::canvas()             { return *content_; }

void SingerLoopEditor::paint (juce::Graphics& g) { g.fillAll (Theme::bg); }

void SingerLoopEditor::resized()
{
    if (content_ == nullptr) return;
    content_->setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kDesignW));
    processor_.editorWidth = getWidth();
}

void SingerLoopEditor::timerCallback()
{
    if (++tick_ % 8 == 0) blink_ = ! blink_;
    refreshNow (blink_);
}
