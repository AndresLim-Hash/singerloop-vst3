#pragma once

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace sl_ui {

// ------------------------------------------------------------------------------------------------ paleta (la del dispositivo Max for Live)
struct Palette
{
    static juce::Colour background()   { return juce::Colour::fromFloatRGBA (0.16f, 0.17f, 0.19f, 1.0f); }
    static juce::Colour label()        { return juce::Colour::fromFloatRGBA (0.78f, 0.82f, 0.85f, 1.0f); }
    static juce::Colour btnIdle()      { return juce::Colour::fromFloatRGBA (0.20f, 0.20f, 0.22f, 1.0f); }
    static juce::Colour btnRec()       { return juce::Colour::fromFloatRGBA (0.90f, 0.05f, 0.05f, 1.0f); }
    static juce::Colour btnPlay()      { return juce::Colour::fromFloatRGBA (0.10f, 0.62f, 0.30f, 1.0f); }
    static juce::Colour slotEmpty()    { return juce::Colour::fromFloatRGBA (0.15f, 0.15f, 0.17f, 1.0f); }
    static juce::Colour slotReady()    { return juce::Colour::fromFloatRGBA (0.30f, 0.31f, 0.34f, 1.0f); }
    static juce::Colour slotSelected() { return juce::Colour::fromFloatRGBA (0.13f, 0.40f, 0.24f, 1.0f); }
    static juce::Colour slotPlaying()  { return juce::Colour::fromFloatRGBA (0.10f, 0.72f, 0.32f, 1.0f); }
    static juce::Colour slotQueueOn()  { return juce::Colour::fromFloatRGBA (0.95f, 0.58f, 0.08f, 1.0f); }
    static juce::Colour slotQueueOff() { return juce::Colour::fromFloatRGBA (0.33f, 0.22f, 0.06f, 1.0f); }
    static juce::Colour slotRec()      { return juce::Colour::fromFloatRGBA (0.85f, 0.10f, 0.10f, 1.0f); }
    static juce::Colour statusBg()     { return juce::Colour::fromFloatRGBA (0.07f, 0.08f, 0.10f, 1.0f); }
    static juce::Colour statusOk()     { return juce::Colour::fromFloatRGBA (0.55f, 0.95f, 0.70f, 1.0f); }
    static juce::Colour statusWarn()   { return juce::Colour::fromFloatRGBA (1.00f, 0.62f, 0.10f, 1.0f); }
    static juce::Colour statusErr()    { return juce::Colour::fromFloatRGBA (1.00f, 0.27f, 0.27f, 1.0f); }
    static juce::Colour waveBg()       { return juce::Colour::fromFloatRGBA (0.055f, 0.07f, 0.085f, 1.0f); }
    static juce::Colour meterBg()      { return juce::Colour::fromFloatRGBA (0.06f, 0.07f, 0.08f, 1.0f); }
    static juce::Colour stopOn()       { return juce::Colour::fromFloatRGBA (0.12f, 0.42f, 0.66f, 1.0f); }
    static juce::Colour slotColour (int i)
    {
        static const juce::Colour c[3] = { juce::Colour::fromFloatRGBA (0.10f, 0.64f, 0.83f, 1.0f),     // A azul
                                           juce::Colour::fromFloatRGBA (0.39f, 0.76f, 0.61f, 1.0f),     // B verde
                                           juce::Colour::fromFloatRGBA (0.88f, 0.63f, 0.32f, 1.0f) };   // C naranja
        return c[juce::jlimit (0, 2, i)];
    }
};

// ------------------------------------------------------------------------------------------------ componentes
class FlatButton : public juce::Button
{
public:
    FlatButton() : juce::Button ({}) {}

    void setColours (juce::Colour bg, juce::Colour txt)
    {
        if (bg != bg_ || txt != text_) { bg_ = bg; text_ = txt; repaint(); }
    }
    void setLabel (const juce::String& s) { if (s != label_) { label_ = s; repaint(); } }
    void setFontSize (float f) { fontSize_ = f; }
    void setRadius (float r) { radius_ = r; }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        auto c = bg_;
        if (down) c = c.brighter (0.25f);
        else if (over) c = c.brighter (0.10f);
        g.setColour (c);
        g.fillRoundedRectangle (b, radius_);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (b, radius_, 1.0f);
        g.setColour (text_);
        g.setFont (juce::Font (juce::FontOptions (fontSize_, juce::Font::bold)));
        g.drawFittedText (label_, getLocalBounds().reduced (3, 1), juce::Justification::centred, 1);
    }

private:
    juce::Colour bg_ = Palette::btnIdle(), text_ = juce::Colours::white;
    juce::String label_;
    float fontSize_ = 13.0f, radius_ = 6.0f;
};

class FlatToggle : public juce::ToggleButton
{
public:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour::fromFloatRGBA (0.20f, 0.20f, 0.22f, 1.0f).brighter (down ? 0.2f : (over ? 0.1f : 0.0f)));
        g.fillRoundedRectangle (b, 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (b, 4.0f, 1.0f);
        if (getToggleState())
        {
            juce::Path p;
            p.startNewSubPath (b.getX() + b.getWidth() * 0.22f, b.getCentreY());
            p.lineTo (b.getX() + b.getWidth() * 0.43f, b.getBottom() - b.getHeight() * 0.25f);
            p.lineTo (b.getRight() - b.getWidth() * 0.20f, b.getY() + b.getHeight() * 0.25f);
            g.setColour (Palette::statusOk());
            g.strokePath (p, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
};

class MeterBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setLevels (float l, float r)
    {
        const float d = 0.80f;
        lv_[0] = std::max (l, lv_[0] * d);
        lv_[1] = std::max (r, lv_[1] * d);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const int h = (getHeight() - 2) / 2;
        for (int ch = 0; ch < 2; ++ch)
        {
            const juce::Rectangle<float> r (0.0f, (float) (ch * (h + 2)), (float) getWidth(), (float) h);
            g.setColour (Palette::meterBg());
            g.fillRoundedRectangle (r, 2.0f);
            const float db = juce::Decibels::gainToDecibels (lv_[ch], -60.0f);
            const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 63.0f);       // -60 .. +3 dB
            auto bar = r.withWidth (r.getWidth() * frac);
            juce::ColourGradient grad (juce::Colour::fromFloatRGBA (0.25f, 0.85f, 0.35f, 1.0f), r.getX(), 0.0f,
                                       juce::Colour::fromFloatRGBA (0.95f, 0.25f, 0.20f, 1.0f), r.getRight(), 0.0f, false);
            grad.addColour (0.70, juce::Colour::fromFloatRGBA (0.25f, 0.85f, 0.35f, 1.0f));
            grad.addColour (0.88, juce::Colour::fromFloatRGBA (0.95f, 0.85f, 0.20f, 1.0f));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar, 2.0f);
        }
    }

private:
    float lv_[2] = { 0.0f, 0.0f };
};

class StatusDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setText (const juce::String& t, juce::Colour c)
    {
        if (t != text_ || c != colour_) { text_ = t; colour_ = c; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (Palette::statusBg());
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (colour_);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawFittedText (text_, getLocalBounds().reduced (6, 2), juce::Justification::centred, 1);
    }
private:
    juce::String text_;
    juce::Colour colour_ = Palette::statusOk();
};

class WaveView : public juce::Component
{
public:
    WaveView (sl::Engine& e, int slot) : engine_ (e), slot_ (slot) {}

    // Devuelve true si hay que repintar
    void update (int bars, bool hasLoop, bool recording, bool playing, float phase)
    {
        const float ph = playing ? phase : -1.0f;
        if (bars != bars_ || hasLoop != has_ || recording != rec_ || ! juce::approximatelyEqual (ph, phase_) || recording || (++idle_ % 15) == 0)
        {
            bars_ = bars; has_ = hasLoop; rec_ = recording; phase_ = ph;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const float W = (float) getWidth();
        const float waveH = 40.0f;
        g.setColour (Palette::waveBg());
        g.fillRoundedRectangle (0.0f, 0.0f, W, waveH, 3.0f);

        float mn[sl::kWaveBins], mx[sl::kWaveBins];
        engine_.getWave (slot_, mn, mx);
        const auto colour = Palette::slotColour (slot_);
        g.setColour (colour);
        const float mid = waveH * 0.5f;
        const float amp = waveH * 0.5f - 1.5f;
        const int px = getWidth();
        for (int x = 0; x < px; ++x)
        {
            const int b = juce::jlimit (0, sl::kWaveBins - 1, x * sl::kWaveBins / std::max (1, px));
            float lo = juce::jlimit (-1.0f, 1.0f, mn[b]), hi = juce::jlimit (-1.0f, 1.0f, mx[b]);
            if (juce::approximatelyEqual (lo, 0.0f) && juce::approximatelyEqual (hi, 0.0f) && ! (has_ || rec_)) continue;
            const float y1 = mid - hi * amp, y2 = mid - lo * amp;
            g.fillRect ((float) x, y1, 1.0f, std::max (1.0f, y2 - y1));
        }

        // líneas de compás: 1 compás = 3 de pulso, 2 compases = 7 de pulso, el resto una por compás; cada cuarta, ámbar y más gruesa
        if (has_ && bars_ > 0)
        {
            const int div = bars_ <= 1 ? 4 : (bars_ == 2 ? 8 : bars_);
            const int count = std::min (31, div - 1);
            for (int k = 1; k <= count; ++k)
            {
                const float x = std::round ((float) k / (float) div * (W - 2.0f));
                const bool amber = (k % 4 == 0);
                g.setColour (amber ? juce::Colour::fromFloatRGBA (1.0f, 0.95f, 0.55f, 1.0f) : juce::Colour::fromFloatRGBA (0.8f, 0.86f, 0.92f, 0.55f));
                g.fillRect (x, 0.0f, amber ? 3.0f : 2.0f, (float) getHeight());
            }
        }
        if (phase_ >= 0.0f)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (std::round (phase_ * (W - 2.0f)), 0.0f, 2.0f, (float) getHeight());
        }
    }

private:
    sl::Engine& engine_;
    int slot_;
    int bars_ = 0;
    bool has_ = false, rec_ = false;
    float phase_ = -1.0f;
    int idle_ = 0;
};

// Panel de MIDI (se abre desde el botón MIDI)
class MidiPanel : public juce::Component, private juce::Timer
{
public:
    explicit MidiPanel (SingerLoopProcessor& p);
    ~MidiPanel() override { stopTimer(); }
    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;

    SingerLoopProcessor& proc_;
    std::array<juce::Label, sl::kNumCommands> names_, maps_;
    std::array<FlatButton, sl::kNumCommands> learn_, clear_;
    juce::Label lastMidi_, trigModeLabel_;
    juce::ComboBox trigMode_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> trigModeAttach_;
};

} // namespace sl_ui

// ------------------------------------------------------------------------------------------------ editor
class SingerLoopEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SingerLoopEditor (SingerLoopProcessor&);
    ~SingerLoopEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kDesignW = 1170;
    static constexpr int kDesignH = 172;

private:
    class Content;
    void timerCallback() override;

    SingerLoopProcessor& processor_;
    std::unique_ptr<Content> content_;
    juce::TooltipWindow tooltip_ { this, 600 };
    int tick_ = 0;
    bool blink_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SingerLoopEditor)
};
