#include "PluginEditor.h"

#include <BinaryData.h>

using namespace sl_ui;

namespace {
juce::String T (const char* s) { return juce::String::fromUTF8 (s); }
}

// ================================================================================================ contenido (en coordenadas de diseño)

class SingerLoopEditor::Content : public juce::Component
{
public:
    explicit Content (SingerLoopProcessor& p)
        : proc (p),
          waveA (p.engine(), 0), waveB (p.engine(), 1), waveC (p.engine(), 2)
    {
        logo = juce::ImageCache::getFromMemory (BinaryData::blackpanda_logo_png, BinaryData::blackpanda_logo_pngSize);

        // --- botones principales
        configureButton (capture, "CAPTURE", 13.0f, 6.0f);
        configureButton (playStop, "PLAY", 13.0f, 6.0f);
        configureButton (nextBar, "NEXT BAR", 11.0f, 6.0f);
        nextBar.setColours (Palette::btnIdle(), juce::Colours::white);
        for (int i = 0; i < 3; ++i)
        {
            configureButton (slotBtn[(size_t) i], juce::String::charToString ((juce::juce_wchar) ('A' + i)), 20.0f, 8.0f);
            slotBtn[(size_t) i].setColours (Palette::slotEmpty(), juce::Colours::white);
        }
        configureButton (midiBtn, "MIDI", 10.0f, 4.0f);

        attachTrigger (capture, (int) sl::Command::Capture);
        attachTrigger (playStop, (int) sl::Command::PlayStop);
        attachTrigger (nextBar, (int) sl::Command::NextBar);
        attachTrigger (slotBtn[0], (int) sl::Command::SlotA);
        attachTrigger (slotBtn[1], (int) sl::Command::SlotB);
        attachTrigger (slotBtn[2], (int) sl::Command::SlotC);

        midiBtn.onClick = [this]
        {
            auto panel = std::make_unique<MidiPanel> (proc);
            juce::CallOutBox::launchAsynchronously (std::move (panel), midiBtn.getScreenBounds(), nullptr);
        };

        capture.setTooltip (T ("CAPTURE: pre-roll hasta el siguiente compás y graba LOOP LENGTH compases en REC SLOT. Púlsalo otra vez para cancelar."));
        playStop.setTooltip (T ("PLAY / STOP: para o arranca el loop activo, sin depender del transport del DAW."));
        nextBar.setTooltip (T ("NEXT BAR: cambia ya (en el siguiente compás) al loop que está en cola."));
        for (int i = 0; i < 3; ++i)
            slotBtn[(size_t) i].setTooltip (juce::String ("Slot ") + (char) ('A' + i) + T (": el loop entra en cola y cambia al acabar el ciclo actual. Pulsar el que suena cancela el cambio."));
        midiBtn.setTooltip (T ("MIDI: asigna notas o CC a las órdenes. En Ableton Live usa Cmd/Ctrl+M sobre los botones del plugin."));

        // --- AL PARAR
        stopMode.setClickingTogglesState (true);
        stopMode.setFontSize (10.0f);
        stopMode.setRadius (4.0f);
        stopMode.setTooltip (T ("AL PARAR: qué oye el cantante al pulsar STOP: SILENCIO (nada) o MAIN (la mezcla del proyecto)."));
        stopAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, sl::ids::stopMode, stopMode);
        stopMode.onStateChange = [this] { refreshStopLabel(); };
        addAndMakeVisible (stopMode);
        refreshStopLabel();

        // --- selectores
        barsBox.addItemList (juce::StringArray { "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" }, 1);
        slotBox.addItemList (juce::StringArray { "Slot A", "Slot B", "Slot C" }, 1);
        for (auto* cb : { &barsBox, &slotBox })
        {
            cb->setColour (juce::ComboBox::backgroundColourId, Palette::btnIdle());
            cb->setColour (juce::ComboBox::outlineColourId, juce::Colours::black.withAlpha (0.55f));
            cb->setColour (juce::ComboBox::textColourId, juce::Colours::white);
            cb->setColour (juce::ComboBox::arrowColourId, Palette::label());
            cb->setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (*cb);
        }
        barsBox.setTooltip (T ("LOOP LENGTH: compases que dura la próxima captura (1, 2, 4, 8, 16 o 32)."));
        slotBox.setTooltip (T ("REC SLOT: slot donde se graba la próxima captura. El loop que suena está protegido contra sobrescritura."));
        barsAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, sl::ids::bars, barsBox);
        slotAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, sl::ids::recSlot, slotBox);

        // --- interruptores
        for (auto* t : { &autoFade, &stretch, &tone })
            addAndMakeVisible (*t);
        autoFade.setTooltip (T ("AUTO FADE: rampa de 8 ms al entrar, salir y cambiar de loop (evita clics en el empalme)."));
        stretch.setTooltip (T ("TIME STRETCH: los loops siguen el tempo del proyecto sin cambiar el tono. Apagado: suenan a su velocidad original."));
        tone.setTooltip (T ("TONO: seno de 220 Hz a -14 dB para probar la entrada, la salida y la grabación."));
        fadeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, sl::ids::autoFade, autoFade);
        stretchAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, sl::ids::stretch, stretch);
        toneAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, sl::ids::tone, tone);

        // --- volumen
        volume.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        volume.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 58, 14);
        volume.setTextValueSuffix (" dB");
        volume.setNumDecimalPlacesToDisplay (1);
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.setColour (juce::Slider::rotarySliderFillColourId, Palette::statusOk());
        volume.setColour (juce::Slider::rotarySliderOutlineColourId, Palette::btnIdle());
        volume.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        volume.setColour (juce::Slider::textBoxTextColourId, Palette::label());
        volume.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        volume.setTooltip ("Volumen de la salida (-60 a +6 dB). Doble clic: 0 dB.");
        volAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, sl::ids::volume, volume);
        addAndMakeVisible (volume);

        for (auto* c : { (juce::Component*) &status, (juce::Component*) &inMeter, (juce::Component*) &outMeter,
                         (juce::Component*) &waveA, (juce::Component*) &waveB, (juce::Component*) &waveC })
            addAndMakeVisible (*c);
        status.setTooltip (T ("STATUS: verde = normal, naranja = aviso (no se pierde nada), rojo = error."));
        inMeter.setTooltip (T ("ENTRADA: lo que recibe el plugin (audio de la pista)."));
        outMeter.setTooltip (T ("SALIDA: lo que oye el cantante."));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Palette::background());

        auto label = [&] (const juce::String& t, int x, int y, int w, int h, float size, juce::Colour c, juce::Justification j = juce::Justification::centredLeft, int style = juce::Font::bold)
        {
            g.setColour (c);
            g.setFont (juce::Font (juce::FontOptions (size, style)));
            g.drawFittedText (t, x, y, w, h, j, 1);
        };
        const auto lab = Palette::label();

        label ("powered by:", 9, 2, 100, 13, 9.0f, lab, juce::Justification::centredLeft, juce::Font::plain);
        if (logo.isValid()) g.drawImage (logo, juce::Rectangle<float> (8.0f, 15.0f, 176.0f, 19.5f), juce::RectanglePlacement::centred);
        label ("SINGER LOOP", 208, 1, 150, 24, 20.0f, juce::Colours::white);
        label (T ("VST3 1.0  \xe2\x80\xa2  loops A B C"), 210, 26, 190, 14, 10.0f, lab, juce::Justification::centredLeft, juce::Font::plain);

        label ("GRABAR  /  REPRODUCIR", 8, 41, 200, 13, 9.0f, lab);
        label (T ("LOOPS  A \xc2\xb7 B \xc2\xb7 C"), 284, 41, 190, 13, 9.0f, lab);
        label ("STATUS", 490, 41, 80, 13, 9.0f, lab);

        label ("LOOP LENGTH", 8, 99, 86, 13, 9.0f, lab);
        label ("REC SLOT", 100, 99, 70, 13, 9.0f, lab);
        label ("AUTO FADE", 190, 99, 66, 13, 9.0f, lab);
        label ("TIME STRETCH", 262, 99, 86, 13, 9.0f, lab);
        label ("BPM", 362, 99, 40, 13, 9.0f, lab);
        label ("VOLUMEN", 430, 99, 58, 13, 9.0f, lab, juce::Justification::centred);
        label ("ENTRADA  L / R", 506, 99, 100, 13, 9.0f, lab);
        label ("TONO", 622, 99, 36, 13, 9.0f, lab);
        label ("SALIDA  L / R", 662, 99, 98, 13, 9.0f, lab);

        // BPM
        {
            const juce::Rectangle<float> r (356.0f, 114.0f, 60.0f, 24.0f);
            g.setColour (Palette::statusBg());
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (haveTempo ? juce::Colours::white : Palette::statusWarn());
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.drawFittedText (juce::String (bpm, 1), r.toNearestInt(), juce::Justification::centred, 1);
        }
        label (stretchInfo, 319, 118, 36, 16, 10.0f, lab, juce::Justification::centredLeft, juce::Font::plain);

        // letra y longitud de cada slot
        static const int ys[3] = { 6, 58, 110 };
        for (int i = 0; i < 3; ++i)
        {
            const auto c = Palette::slotColour (i);
            label (juce::String::charToString ((juce::juce_wchar) ('A' + i)), 768, ys[i] + 13, 16, 22, 16.0f, c, juce::Justification::centred);
            label (lengthText[(size_t) i], 786, ys[i] + 4, 52, 26, 20.0f, c, juce::Justification::centred);
            label ("COMP.", 786, ys[i] + 30, 52, 14, 9.0f, lab, juce::Justification::centred);
        }

        label (T ("Pasa el ratón por un control para ver su ayuda  \xe2\x80\xa2  MIDI: botón MIDI, o mapea los botones en tu DAW"), 8, 150, 700, 16, 10.0f,
               lab.withAlpha (0.75f), juce::Justification::centredLeft, juce::Font::plain);
    }

    void resized() override
    {
        capture.setBounds (8, 55, 100, 38);
        playStop.setBounds (112, 55, 70, 38);
        nextBar.setBounds (186, 55, 80, 38);
        slotBtn[0].setBounds (284, 55, 60, 38);
        slotBtn[1].setBounds (348, 55, 60, 38);
        slotBtn[2].setBounds (412, 55, 60, 38);
        status.setBounds (490, 55, 262, 38);
        stopMode.setBounds (438, 7, 132, 20);
        midiBtn.setBounds (368, 7, 58, 20);

        barsBox.setBounds (8, 113, 86, 26);
        slotBox.setBounds (100, 113, 78, 26);
        autoFade.setBounds (211, 115, 24, 24);
        stretch.setBounds (293, 115, 24, 24);
        volume.setBounds (430, 112, 58, 54);
        inMeter.setBounds (506, 115, 100, 26);
        tone.setBounds (624, 115, 22, 22);
        outMeter.setBounds (662, 115, 98, 26);

        waveA.setBounds (842, 6, 320, 48);
        waveB.setBounds (842, 58, 320, 48);
        waveC.setBounds (842, 110, 320, 48);
    }

    void refresh (const sl::Snapshot& s, bool blink)
    {
        // CAPTURE: gris en reposo, rojo parpadeante en el pre-roll, rojo fijo grabando
        const bool lit = (s.captureMode == 2) || (s.captureMode == 1 && blink);
        capture.setColours (lit ? Palette::btnRec() : Palette::btnIdle(), juce::Colours::white);
        capture.setLabel (s.captureMode != 0 ? "REC" : "CAPTURE");

        // PLAY / STOP: verde con STOP mientras suena o espera al compas
        playStop.setColours (s.playOn ? Palette::btnPlay() : Palette::btnIdle(), juce::Colours::white);
        playStop.setLabel (s.playOn ? "STOP" : "PLAY");

        for (int i = 0; i < 3; ++i)
        {
            juce::Colour c = Palette::slotReady();
            if (s.recording == i) c = Palette::slotRec();
            else if (! s.hasLoop[i]) c = Palette::slotEmpty();
            else if (s.loopPlaying && s.active == i) c = Palette::slotPlaying();
            else if (s.pending == i) c = blink ? Palette::slotQueueOn() : Palette::slotQueueOff();
            else if (! s.loopPlaying && s.active == i) c = Palette::slotSelected();
            slotBtn[(size_t) i].setColours (c, juce::Colours::white);
        }

        const auto kindColour = s.kind == sl::StatusKind::Error ? Palette::statusErr()
                              : (s.kind == sl::StatusKind::Warn ? Palette::statusWarn() : Palette::statusOk());
        status.setText (sl::Engine::statusText (s), kindColour);

        // texto junto a TIME STRETCH y BPM
        juce::String info = "OFF";
        if (s.stretchOn) info = "x" + juce::String (s.speed, 2);
        bool dirty = false;
        if (info != stretchInfo) { stretchInfo = info; dirty = true; }
        if (std::abs (s.bpm - bpm) > 0.004 || s.haveTempo != haveTempo) { bpm = s.bpm; haveTempo = s.haveTempo; dirty = true; }
        for (int i = 0; i < 3; ++i)
        {
            const juce::String t = (s.recording == i) ? "REC" : (s.hasLoop[i] && s.bars[i] > 0 ? juce::String (s.bars[i]) : "-");
            if (t != lengthText[(size_t) i]) { lengthText[(size_t) i] = t; dirty = true; }
        }
        if (dirty) repaint();

        inMeter.setLevels (s.inPeak[0], s.inPeak[1]);
        outMeter.setLevels (s.outPeak[0], s.outPeak[1]);

        waveA.update (s.bars[0], s.hasLoop[0], s.recording == 0, s.loopPlaying && s.active == 0, s.phase[0]);
        waveB.update (s.bars[1], s.hasLoop[1], s.recording == 1, s.loopPlaying && s.active == 1, s.phase[1]);
        waveC.update (s.bars[2], s.hasLoop[2], s.recording == 2, s.loopPlaying && s.active == 2, s.phase[2]);
    }

private:
    void configureButton (FlatButton& b, const juce::String& text, float size, float radius)
    {
        b.setLabel (text);
        b.setFontSize (size);
        b.setRadius (radius);
        addAndMakeVisible (b);
    }

    void attachTrigger (FlatButton& b, int index)
    {
        b.onStateChange = [this, &b, index] { proc.pressTrigger (index, b.isDown()); };
    }

    void refreshStopLabel()
    {
        const bool main = stopMode.getToggleState();
        stopMode.setLabel (main ? "AL PARAR: MAIN" : "AL PARAR: SILENCIO");
        stopMode.setColours (main ? Palette::stopOn() : Palette::btnIdle(), juce::Colours::white);
    }

    SingerLoopProcessor& proc;
    juce::Image logo;

    FlatButton capture, playStop, nextBar, midiBtn;
    std::array<FlatButton, 3> slotBtn;
    FlatButton stopMode;
    juce::ComboBox barsBox, slotBox;
    FlatToggle autoFade, stretch, tone;
    juce::Slider volume;
    MeterBar inMeter, outMeter;
    StatusDisplay status;
    WaveView waveA, waveB, waveC;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> stopAttach, fadeAttach, stretchAttach, toneAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> barsAttach, slotAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volAttach;

    juce::String stretchInfo = "OFF";
    std::array<juce::String, 3> lengthText { juce::String ("-"), juce::String ("-"), juce::String ("-") };
    double bpm = 120.0;
    bool haveTempo = false;
};

// ================================================================================================ editor

SingerLoopEditor::SingerLoopEditor (SingerLoopProcessor& p)
    : juce::AudioProcessorEditor (&p), processor_ (p)
{
    content_ = std::make_unique<Content> (p);
    addAndMakeVisible (*content_);
    content_->setBounds (0, 0, kDesignW, kDesignH);

    setResizable (true, true);
    setResizeLimits (kDesignW / 2, kDesignH / 2, kDesignW * 2, kDesignH * 2);
    getConstrainer()->setFixedAspectRatio ((double) kDesignW / (double) kDesignH);
    setSize (kDesignW, kDesignH);
    startTimerHz (30);
}

SingerLoopEditor::~SingerLoopEditor()
{
    stopTimer();
}

void SingerLoopEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background());
}

void SingerLoopEditor::resized()
{
    const float scale = (float) getWidth() / (float) kDesignW;
    content_->setTransform (juce::AffineTransform::scale (scale));
}

void SingerLoopEditor::timerCallback()
{
    if (++tick_ % 5 == 0) blink_ = ! blink_;
    content_->refresh (processor_.engine().getSnapshot(), blink_);
}

// ================================================================================================ panel MIDI

sl_ui::MidiPanel::MidiPanel (SingerLoopProcessor& p) : proc_ (p)
{
    setSize (400, 292);
    for (int i = 0; i < sl::kNumCommands; ++i)
    {
        auto& n = names_[(size_t) i];
        n.setText (sl::ids::triggerNames[i], juce::dontSendNotification);
        n.setColour (juce::Label::textColourId, juce::Colours::white);
        n.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        addAndMakeVisible (n);

        auto& m = maps_[(size_t) i];
        m.setColour (juce::Label::textColourId, Palette::statusOk());
        m.setFont (juce::Font (juce::FontOptions (12.0f)));
        addAndMakeVisible (m);

        auto& l = learn_[(size_t) i];
        l.setLabel ("APRENDER");
        l.setFontSize (10.0f);
        l.setRadius (4.0f);
        l.onClick = [this, i]
        {
            proc_.startMidiLearn (proc_.midiLearnIndex() == i ? -1 : i);
        };
        l.setTooltip (T ("Pulsa y toca la tecla, el pad o el control que quieras asignar. Un segundo toque cancela."));
        addAndMakeVisible (l);

        auto& c = clear_[(size_t) i];
        c.setLabel (juce::String::fromUTF8 ("\xc3\x97"));
        c.setFontSize (14.0f);
        c.setRadius (4.0f);
        c.onClick = [this, i] { proc_.clearMidiMapping (i); };
        addAndMakeVisible (c);
    }
    lastMidi_.setColour (juce::Label::textColourId, Palette::label());
    lastMidi_.setFont (juce::Font (juce::FontOptions (12.0f)));
    addAndMakeVisible (lastMidi_);

    trigModeLabel_.setText (T ("Botones desde el DAW:"), juce::dontSendNotification);
    trigModeLabel_.setColour (juce::Label::textColourId, Palette::label());
    trigModeLabel_.setFont (juce::Font (juce::FontOptions (11.0f)));
    addAndMakeVisible (trigModeLabel_);
    trigMode_.addItemList (juce::StringArray { T ("Toggle (cada cambio = una pulsación)"), T ("Momentary (sólo al subir)") }, 1);
    trigMode_.setTooltip (T ("Cómo interpreta el plugin los botones que mapeas desde el DAW. Toggle: cada vez que el valor cambia cuenta una pulsación (ideal para teclas y pads en Live). Momentary: sólo cuenta al pasar de 0 a 1 (ideal para pedales que mandan 127 al pisar y 0 al soltar)."));
    addAndMakeVisible (trigMode_);
    trigModeAttach_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, sl::ids::trigMode, trigMode_);

    startTimerHz (10);
    timerCallback();
}

void sl_ui::MidiPanel::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background());
    g.setColour (Palette::label());
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawFittedText (T ("En Ableton Live los efectos de audio no reciben MIDI: allí mapea los botones del plugin con Cmd/Ctrl+M (o usa Configure)."),
                      12, 232, getWidth() - 24, 28, juce::Justification::topLeft, 2);
}

void sl_ui::MidiPanel::resized()
{
    int y = 12;
    for (int i = 0; i < sl::kNumCommands; ++i)
    {
        names_[(size_t) i].setBounds (12, y, 92, 24);
        maps_[(size_t) i].setBounds (106, y, 138, 24);
        learn_[(size_t) i].setBounds (250, y + 2, 80, 20);
        clear_[(size_t) i].setBounds (336, y + 2, 24, 20);
        y += 28;
    }
    lastMidi_.setBounds (12, 184, getWidth() - 24, 20);
    trigModeLabel_.setBounds (12, 262, 130, 20);
    trigMode_.setBounds (146, 262, getWidth() - 158, 22);
}

void sl_ui::MidiPanel::timerCallback()
{
    const int learning = proc_.midiLearnIndex();
    for (int i = 0; i < sl::kNumCommands; ++i)
    {
        maps_[(size_t) i].setText (learning == i ? juce::String (T ("toca una tecla...")) : proc_.midiMappingText (i), juce::dontSendNotification);
        learn_[(size_t) i].setColours (learning == i ? Palette::statusWarn() : Palette::btnIdle(), learning == i ? juce::Colours::black : juce::Colours::white);
        learn_[(size_t) i].setLabel (learning == i ? "CANCELAR" : "APRENDER");
    }
    lastMidi_.setText (T ("Último MIDI:  ") + proc_.lastMidiText(), juce::dontSendNotification);
}
