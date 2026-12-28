// Controles propios de Singer Loop, con los colores de la familia.
#pragma once

#include "../Plugin/PluginProcessor.h"
#include "Look.h"

namespace sl_ui {

using Theme::u8;

/** Cada loop tiene su color: A azul, B verde, C naranja (los mismos en botones, ondas y guías). */
inline juce::Colour slotColour (int i) { return i <= 0 ? Theme::accent : i == 1 ? Theme::good : Theme::accent2; }
inline juce::String slotLetter (int i) { return juce::String::charToString ((juce::juce_wchar) ('A' + i)); }

/** Botón de orden: apagado es un pozo oscuro; encendido toma su color, y lleno del todo si es lo que está pasando ahora. */
class BigButton : public juce::Button
{
public:
    enum Mode { off, on, full };
    BigButton() : juce::Button ({}) {}

    void set (const juce::String& text, juce::Colour colour, Mode mode)
    {
        if (text == text_ && colour == colour_ && mode == mode_) return;
        text_ = text; colour_ = colour; mode_ = mode;
        setTitle (text);
        repaint();
    }
    void setFontSize (float size) { size_ = size; }

    // true al pulsar y false al soltar, una vez por pulsación. No sirve onStateChange: con un toque más corto que un repintado,
    // JUCE vuelve a poner el botón en "pulsado" para que se vea, y la orden saldría dos veces (en Toggle, 0-1-0: ninguna).
    std::function<void (bool)> onPress;

    void mouseDown (const juce::MouseEvent& e) override { juce::Button::mouseDown (e); press (isEnabled()); }
    void mouseUp (const juce::MouseEvent& e) override { juce::Button::mouseUp (e); press (false); }
    void clicked() override                                 // sin ratón: lector de pantalla
    {
        if (pressed_) return;
        press (true);
        press (false);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        auto fill = mode_ == full ? colour_ : mode_ == on ? Theme::well.interpolatedWith (colour_, 0.20f) : Theme::well;
        if (over) fill = fill.brighter (0.12f);
        if (down) fill = fill.brighter (0.25f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (mode_ == off ? (over ? Theme::dim : Theme::panelEdge) : colour_);
        g.drawRoundedRectangle (r, 6.0f, mode_ == off ? 1.0f : 1.4f);
        g.setColour (mode_ == full ? Theme::bg : mode_ == on ? colour_ : Theme::text);
        g.setFont (Theme::caps (size_));
        g.drawFittedText (text_, getLocalBounds().reduced (4, 2), juce::Justification::centred, 1, 0.75f);
    }

private:
    void press (bool down)
    {
        if (down == pressed_) return;
        pressed_ = down;
        if (onPress) onPress (down);
    }

    bool pressed_ = false;
    juce::String text_;
    juce::Colour colour_ = Theme::accent;
    Mode mode_ = off;
    float size_ = 14.0f;
};

/** Un parámetro de lista como fila de botones: se ven todas las opciones y basta un clic. */
class Segments : public juce::Component
{
public:
    Segments (juce::AudioProcessorValueTreeState& state, const juce::String& id, juce::StringArray texts, juce::Array<juce::Colour> colours, const juce::String& tooltip)
        : attachment_ (*state.getParameter (id), [this] (float v) { select ((int) std::lround (v)); })
    {
        setComponentID (id);
        for (int i = 0; i < texts.size(); ++i)
        {
            auto* b = buttons_.add (new juce::TextButton (texts[i]));
            const auto c = colours[juce::jmin (i, colours.size() - 1)];
            b->setColour (juce::TextButton::buttonOnColourId, c.withAlpha (0.20f));
            b->setColour (juce::TextButton::textColourOnId, c);
            b->setTooltip (tooltip);
            b->onClick = [this, i] { attachment_.setValueAsCompleteGesture ((float) i); };
            addAndMakeVisible (b);
        }
        attachment_.sendInitialUpdate();
    }

    void resized() override
    {
        const int n = buttons_.size(), gap = 4;
        const float w = (float) (getWidth() - gap * (n - 1)) / (float) n;
        for (int i = 0; i < n; ++i)
            buttons_[i]->setBounds (juce::Rectangle<float> ((float) i * (w + (float) gap), 0.0f, w, (float) getHeight()).toNearestInt());
    }

private:
    void select (int index)
    {
        for (int i = 0; i < buttons_.size(); ++i)
            buttons_[i]->setToggleState (i == index, juce::dontSendNotification);
    }

    juce::OwnedArray<juce::TextButton> buttons_;
    juce::ParameterAttachment attachment_;
};

/** Medidor estéreo de la cabecera, con el pico en dB. */
class MeterBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MeterBar (juce::Colour colour) : colour_ (colour) {}

    void setLevels (float l, float r)
    {
        const float a = std::max (l, lv_[0] * 0.86f), b = std::max (r, lv_[1] * 0.86f);
        if (a < 1.0e-5f && b < 1.0e-5f && lv_[0] < 1.0e-5f && lv_[1] < 1.0e-5f) return;
        lv_[0] = a; lv_[1] = b;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        const auto readout = area.removeFromRight (56.0f);
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto r = area.withHeight (5.0f).translated (0.0f, (area.getHeight() - 12.0f) * 0.5f + (float) ch * 7.0f);
            g.setColour (Theme::well);
            g.fillRoundedRectangle (r, 2.5f);
            const float db = juce::Decibels::gainToDecibels (lv_[ch], -60.0f);
            const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 63.0f);
            if (frac <= 0.0f) continue;
            g.setColour (db > -0.1f ? Theme::danger : db > -6.0f ? Theme::warning : colour_);
            g.fillRoundedRectangle (r.withWidth (std::max (4.0f, r.getWidth() * frac)), 2.5f);
        }
        const float peak = juce::Decibels::gainToDecibels (std::max (lv_[0], lv_[1]), -60.0f);
        g.setColour (peak > -0.1f ? Theme::danger : Theme::text);
        g.setFont (Theme::font (11.0f, true));
        g.drawText (peak <= -59.9f ? u8 ("-\xe2\x88\x9e dB") : juce::String (peak, 1) + " dB", readout, juce::Justification::centredRight);
    }

private:
    juce::Colour colour_;
    float lv_[2] = { 0.0f, 0.0f };
};

/** STATUS: el mensaje corto de siempre (el mismo que en Max for Live) y, al lado, qué significa. */
class StatusDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    void set (const juce::String& code, const juce::String& meaning, juce::Colour c)
    {
        if (code != code_ || c != colour_ || meaning != meaning_) { code_ = code; meaning_ = meaning; colour_ = c; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (Theme::panelEdge);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (colour_);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ 18.0f, r.getCentreY() }));
        g.setFont (Theme::caps (14.0f));
        const float w = juce::GlyphArrangement::getStringWidth (Theme::caps (14.0f), code_);
        g.drawText (code_, juce::Rectangle<float> (32.0f, 0.0f, w + 4.0f, r.getHeight()), juce::Justification::centredLeft, false);
        g.setColour (Theme::dim);
        g.setFont (Theme::font (13.5f));
        g.drawText (meaning_, r.withTrimmedLeft (32.0f + w + 16.0f).withTrimmedRight (10.0f), juce::Justification::centredLeft);
    }

private:
    juce::String code_, meaning_;
    juce::Colour colour_ = Theme::good;
};

/** La onda de un slot, con sus líneas de compás y el cursor. */
class WaveView : public juce::Component, public juce::SettableTooltipClient
{
public:
    WaveView (sl::Engine& e, int slot) : engine_ (e), slot_ (slot) {}

    /** Lo que contó MASTER LINK al grabarlo: los acordes, sobre la onda, y la tonalidad, en naranja si el proyecto ya está en otra. */
    void setInfo (sl::LoopInfo info, bool otherKey) { info_ = std::move (info); otherKey_ = otherKey; repaint(); }

    void update (const sl::Snapshot& s)
    {
        const int bars = s.bars[slot_];
        const bool has = s.hasLoop[slot_], rec = s.recording == slot_, sel = s.active == slot_ || s.pending == slot_;
        const float ph = s.loopPlaying && s.active == slot_ ? s.phase[slot_] : -1.0f;
        const auto version = engine_.slotVersion (slot_);
        if (rec || bars != bars_ || has != has_ || rec != rec_ || sel != selected_ || version != version_ || ! juce::approximatelyEqual (ph, phase_))
        {
            bars_ = bars; has_ = has; rec_ = rec; selected_ = sel; version_ = version; phase_ = ph;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 5.0f);
        const auto colour = rec_ ? Theme::danger : slotColour (slot_);

        const auto plot = r.reduced (6.0f, 4.0f);
        if (has_ && bars_ > 0)
        {
            // 1 y 2 compases: cada compás en 4 partes; el resto, una línea por compás. Cada cuarta, amarilla.
            const int div = bars_ == 1 ? 4 : bars_ == 2 ? 8 : bars_;
            for (int k = 1; k < div; ++k)
            {
                g.setColour (k % 4 == 0 ? Theme::warning.withAlpha (0.55f) : Theme::panelEdge);
                g.fillRect (plot.getX() + plot.getWidth() * (float) k / (float) div - 0.5f, r.getY() + 1.0f, 1.0f, r.getHeight() - 2.0f);
            }
        }
        if (has_ || rec_)
        {
            float mn[sl::kWaveBins], mx[sl::kWaveBins];
            engine_.getWave (slot_, mn, mx);
            const float mid = plot.getCentreY(), amp = plot.getHeight() * 0.5f;
            const int px = (int) plot.getWidth();
            juce::RectangleList<float> played, rest;
            for (int x = 0; x < px; ++x)
            {
                const int a = x * sl::kWaveBins / px, e = std::max (a + 1, (x + 1) * sl::kWaveBins / px);
                float lo = 0.0f, hi = 0.0f;
                for (int b = a; b < e && b < sl::kWaveBins; ++b) { lo = std::min (lo, mn[b]); hi = std::max (hi, mx[b]); }
                const float top = mid - juce::jlimit (0.0f, 1.0f, hi) * amp, bottom = mid - juce::jlimit (-1.0f, 0.0f, lo) * amp;
                auto& list = phase_ >= 0.0f && (float) x > phase_ * (float) px ? rest : played;
                list.addWithoutMerging ({ plot.getX() + (float) x, top, 1.0f, std::max (1.0f, bottom - top) });
            }
            const bool bright = rec_ || selected_;
            g.setColour (colour.withAlpha (bright ? 0.95f : 0.50f));
            g.fillRectList (played);
            g.setColour (colour.withAlpha (0.50f));
            g.fillRectList (rest);
        }
        else
        {
            g.setColour (Theme::dim.withAlpha (0.8f));
            g.setFont (Theme::font (12.5f));
            g.drawText (u8 ("Slot vacío: elígelo en REC SLOT y pulsa CAPTURE"), r, juce::Justification::centred);
        }
        if (has_ && ! rec_) paintInfo (g, plot);
        if (phase_ >= 0.0f)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (plot.getX() + phase_ * (plot.getWidth() - 2.0f), r.getY() + 1.0f, 2.0f, r.getHeight() - 2.0f);
        }
        g.setColour (rec_ ? Theme::danger : selected_ ? colour.withAlpha (0.7f) : Theme::panelEdge);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

private:
    void paintInfo (juce::Graphics& g, juce::Rectangle<float> plot)
    {
        const auto tag = [&g] (const juce::String& t, float x, float y, float room, juce::Colour c)
        {
            const auto font = Theme::font (11.5f, true);
            const float full = juce::GlyphArrangement::getStringWidth (font, t) + 9.0f, w = std::min (room, full);
            if (w < std::min (full, 26.0f)) return;                     // no cabe: se lee en la ayuda de la onda
            const juce::Rectangle<float> r (x, y, w, 16.0f);
            g.setColour (Theme::well.withAlpha (0.82f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (c);
            g.setFont (font);
            g.drawText (t, r.reduced (4.0f, 0.0f), juce::Justification::centredLeft);
        };
        if (info_.beats > 0.0)
            for (size_t i = 0; i < info_.chords.size(); ++i)
            {
                if (info_.chords[i].name.isEmpty()) continue;
                const auto x = [&] (double beat) { return plot.getX() + plot.getWidth() * (float) juce::jlimit (0.0, 1.0, beat / info_.beats); };
                const float from = x (info_.chords[i].beat), to = i + 1 < info_.chords.size() ? x (info_.chords[i + 1].beat) : plot.getRight();
                tag (info_.chords[i].name, from + 1.0f, plot.getY() - 1.0f, to - from - 3.0f, Theme::text);
            }
        if (info_.key.isNotEmpty())
            tag (info_.key, plot.getX() + 1.0f, plot.getBottom() - 15.0f, plot.getWidth(), otherKey_ ? Theme::accent2 : Theme::dim);
    }

    sl::LoopInfo info_;
    bool otherKey_ = false;
    sl::Engine& engine_;
    int slot_, bars_ = 0;
    bool has_ = false, rec_ = false, selected_ = false;
    uint32_t version_ = 0;
    float phase_ = -1.0f;
};

/** Panel MIDI: aprender notas y CC, y cómo leer los botones que mapeas en el DAW. Tapa la ventana mientras está abierto. */
class MidiPanel : public juce::Component, private juce::Timer
{
public:
    explicit MidiPanel (SingerLoopProcessor& p) : proc_ (p),
        mode_ (p.apvts, sl::ids::trigMode, { "Toggle", "Momentary" }, { Theme::violet },
               u8 ("Cómo lee el plugin los botones mapeados desde el DAW. Toggle: cada cambio de valor es una pulsación (teclas y pads en Live). "
                   "Momentary: sólo cuenta al subir de 0 a 1 (pedales que mandan 127 al pisar y 0 al soltar)."))
    {
        for (int i = 0; i < sl::kNumCommands; ++i)
        {
            auto& l = learn_[(size_t) i];
            l.setComponentID ("learn-" + juce::String (i));
            l.setTooltip (u8 ("Púlsalo y toca la nota, el pad o el CC que quieras asignar. Otro clic cancela."));
            l.onClick = [this, i] { proc_.startMidiLearn (proc_.midiLearnIndex() == i ? -1 : i); timerCallback(); };
            l.setColour (juce::TextButton::buttonOnColourId, Theme::violet.withAlpha (0.2f));
            l.setColour (juce::TextButton::textColourOnId, Theme::violet);
            addAndMakeVisible (l);
            auto& c = clear_[(size_t) i];
            c.setButtonText (u8 ("\xc3\x97"));
            c.setTooltip (u8 ("Quita la asignación de esta orden."));
            c.onClick = [this, i] { proc_.clearMidiMapping (i); timerCallback(); };
            addAndMakeVisible (c);
        }
        close_.setButtonText ("Cerrar");
        close_.setColour (juce::TextButton::textColourOffId, Theme::text);
        close_.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (close_);
        addAndMakeVisible (mode_);
    }
    ~MidiPanel() override { stopTimer(); }

    std::function<void()> onClose;

    void visibilityChanged() override
    {
        if (isVisible()) { startTimerHz (10); timerCallback(); }
        else { stopTimer(); proc_.startMidiLearn (-1); }
    }

    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (520, 396); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! box().contains (e.getPosition()) && onClose) onClose();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.72f));
        const auto b = box();
        g.setGradientFill (juce::ColourGradient (Theme::panelTop, 0.0f, (float) b.getY(), Theme::panel, 0.0f, (float) b.getY() + 140.0f, false));
        g.fillRoundedRectangle (b.toFloat(), 9.0f);
        g.setColour (Theme::violet.withAlpha (0.8f));
        g.drawRoundedRectangle (b.toFloat().reduced (0.5f), 9.0f, 1.2f);
        g.setFont (Theme::caps (13.0f));
        g.drawText (u8 ("MIDI: UNA TECLA PARA CADA ORDEN"), b.getX() + 18, b.getY() + 12, 400, 20, juce::Justification::centredLeft);

        for (int i = 0; i < sl::kNumCommands; ++i)
        {
            const int y = rowY (i);
            g.setColour (Theme::text);
            g.setFont (Theme::font (13.0f, true));
            g.drawText (sl::ids::triggerNames[i], b.getX() + 18, y, 110, 26, juce::Justification::centredLeft);
            g.setColour (Theme::well);
            g.fillRoundedRectangle ((float) b.getX() + 136.0f, (float) y, 190.0f, 26.0f, 4.0f);
            const bool learning = proc_.midiLearnIndex() == i;
            g.setColour (learning ? Theme::warning : Theme::text);
            g.setFont (Theme::font (12.5f));
            g.drawText (learning ? u8 ("toca una tecla, pad o CC…") : proc_.midiMappingText (i), b.getX() + 146, y, 174, 26, juce::Justification::centredLeft);
        }
        const int y = rowY (sl::kNumCommands) + 4;
        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.5f));
        g.drawText (u8 ("Último MIDI:  ") + proc_.lastMidiText(), b.getX() + 18, y, 300, 20, juce::Justification::centredLeft);
        g.drawText (u8 ("Botones mapeados en el DAW"), b.getX() + 18, y + 26, 200, 26, juce::Justification::centredLeft);
        g.drawFittedText (u8 ("En Ableton Live: crea una pista MIDI, ármala y pon MIDI To en la pista de Singer Loop. Después, Aprender."),
                          b.getX() + 18, y + 58, 372, 40, juce::Justification::centredLeft, 2, 1.0f);
    }

    void resized() override
    {
        const auto b = box();
        for (int i = 0; i < sl::kNumCommands; ++i)
        {
            learn_[(size_t) i].setBounds (b.getX() + 336, rowY (i), 122, 26);
            clear_[(size_t) i].setBounds (b.getX() + 464, rowY (i), 38, 26);
        }
        const int y = rowY (sl::kNumCommands) + 4;
        mode_.setBounds (b.getX() + 226, y + 26, 276, 26);
        close_.setBounds (b.getRight() - 118, b.getBottom() - 46, 100, 30);
    }

private:
    int rowY (int i) const { return box().getY() + 46 + i * 34; }

    void timerCallback() override
    {
        const int learning = proc_.midiLearnIndex();
        for (int i = 0; i < sl::kNumCommands; ++i)
        {
            learn_[(size_t) i].setToggleState (learning == i, juce::dontSendNotification);
            learn_[(size_t) i].setButtonText (learning == i ? "Cancelar" : "Aprender");
        }
        repaint (box());
    }

    SingerLoopProcessor& proc_;
    std::array<juce::TextButton, sl::kNumCommands> learn_, clear_;
    juce::TextButton close_;
    Segments mode_;
};

} // namespace sl_ui
