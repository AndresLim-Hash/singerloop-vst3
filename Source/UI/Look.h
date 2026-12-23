// Estilo visual de Singer Loop: el de la familia Blackpanda (mismos colores que apeSCape y ReAnima) y controles básicos ligados a parámetros.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace Theme
{
const juce::Colour bg        { 0xff0c0e12 };
const juce::Colour panelTop  { 0xff1c2029 };
const juce::Colour panel     { 0xff151820 };
const juce::Colour panelEdge { 0xff2b313d };
const juce::Colour well      { 0xff08090c };
const juce::Colour text      { 0xffe6eaf1 };
const juce::Colour dim       { 0xff8b94a6 };
const juce::Colour accent    { 0xff3fc8ff };
const juce::Colour accent2   { 0xffff9a3c };
const juce::Colour good      { 0xff7be08a };
const juce::Colour violet    { 0xffb79bff };
const juce::Colour warning   { 0xffffd257 };
const juce::Colour danger    { 0xffff4d4d };

/** Un color por etapa: se repite en botones, curvas y bandas. */
inline juce::Colour stage (int index)
{
    static const juce::Colour colours[] = { accent, accent2, good, violet };
    return colours[juce::jlimit (0, 3, index)];
}

inline juce::Font font (float size, bool bold = false)
{
    const int style = bold ? juce::Font::bold : juce::Font::plain;
   #if JUCE_WINDOWS
    return juce::FontOptions ("Segoe UI", size, style);
   #else
    return juce::FontOptions (size, style);
   #endif
}

inline juce::Font caps (float size) { return font (size, true).withExtraKerningFactor (0.08f); }
inline juce::String u8 (const char* text) { return juce::String::fromUTF8 (text); }
}

class SingerLook : public juce::LookAndFeel_V4
{
public:
    SingerLook()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, Theme::bg);
        setColour (Label::textColourId, Theme::text);
        setColour (Slider::textBoxTextColourId, Theme::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, Theme::accent.withAlpha (0.4f));
        setColour (Slider::trackColourId, Theme::accent);
        setColour (ComboBox::backgroundColourId, Theme::well);
        setColour (ComboBox::outlineColourId, Theme::panelEdge);
        setColour (ComboBox::textColourId, Theme::text);
        setColour (ComboBox::arrowColourId, Theme::dim);
        setColour (PopupMenu::backgroundColourId, Theme::panel);
        setColour (PopupMenu::textColourId, Theme::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent.withAlpha (0.25f));
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
        setColour (TextButton::buttonColourId, Theme::well);
        setColour (TextButton::buttonOnColourId, Theme::accent.withAlpha (0.16f));
        setColour (TextButton::textColourOffId, Theme::dim);
        setColour (TextButton::textColourOnId, Theme::accent);
        setColour (TextEditor::backgroundColourId, Theme::well);
        setColour (TextEditor::textColourId, Theme::text);
        setColour (TextEditor::outlineColourId, Theme::panelEdge);
        setColour (TextEditor::highlightColourId, Theme::accent.withAlpha (0.4f));
        setColour (CaretComponent::caretColourId, Theme::accent);
        setColour (AlertWindow::backgroundColourId, Theme::panel);
        setColour (AlertWindow::textColourId, Theme::text);
        setColour (AlertWindow::outlineColourId, Theme::panelEdge);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float startAngle, float endAngle, juce::Slider& slider) override
    {
        using namespace juce;
        const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float track = std::max (2.5f, radius * 0.11f), arcRadius = radius - track * 0.5f;
        const auto stroke = [] (float width) { return PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded); };

        Path background;
        background.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (Theme::well);
        g.strokePath (background, stroke (track));

        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        const auto colour = slider.findColour (Slider::trackColourId).withMultipliedAlpha (slider.isEnabled() ? 1.0f : 0.35f);
        if (std::abs (angle - from) > 0.01f)
        {
            Path value;
            value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, std::min (from, angle), std::max (from, angle), true);
            g.setColour (colour.withMultipliedAlpha (0.16f));
            g.strokePath (value, stroke (track * 2.6f));
            g.setColour (colour);
            g.strokePath (value, stroke (track));
        }

        const float body = radius - track * 2.4f;
        const auto cap = Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (centre);
        g.setGradientFill (ColourGradient (Colour (slider.isMouseOverOrDragging() ? 0xff3a4252 : 0xff303744), centre.x, cap.getY(),
                                           Colour (0xff171a21), centre.x, cap.getBottom(), false));
        g.fillEllipse (cap);
        g.setColour (Colours::black.withAlpha (0.55f));
        g.drawEllipse (cap, 1.0f);
        g.setColour (Theme::text.withMultipliedAlpha (slider.isEnabled() ? 1.0f : 0.4f));
        g.drawLine ({ centre.getPointOnCircumference (body * 0.42f, angle), centre.getPointOnCircumference (body * 0.92f, angle) }, std::max (1.8f, radius * 0.06f));
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        using namespace juce;
        const auto colour = slider.findColour (Slider::trackColourId);
        const auto track = Rectangle<float> ((float) x, (float) y + ((float) h - 8.0f) * 0.5f, (float) w, 8.0f);
        g.setColour (Theme::well);
        g.fillRoundedRectangle (track, 4.0f);
        g.setColour (colour.withAlpha (0.25f));
        g.fillRoundedRectangle (track.withRight (pos).expanded (0.0f, 2.0f), 5.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (track.withRight (pos), 4.0f);
        g.setColour (Theme::text);
        g.fillEllipse (Rectangle<float> (15.0f, 15.0f).withCentre ({ pos, track.getCentreY() }));
    }

    juce::Label* createSliderTextBox (juce::Slider& slider) override
    {
        auto* label = LookAndFeel_V4::createSliderTextBox (slider);
        label->setFont (Theme::font (12.0f));
        return label;
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        auto c = b.findColour (on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
        if (highlighted) c = c.brighter (0.15f);
        if (down) c = c.brighter (0.3f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? b.findColour (juce::TextButton::textColourOnId).withAlpha (0.7f) : (highlighted ? Theme::dim : Theme::panelEdge));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return Theme::font (std::min (12.5f, (float) h * 0.58f), true); }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver (true) ? Theme::dim : box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path arrow;
        const float ax = (float) w - 12.0f, ay = (float) h * 0.5f;
        arrow.startNewSubPath (ax - 3.5f, ay - 1.5f);
        arrow.lineTo (ax, ay + 2.0f);
        arrow.lineTo (ax + 3.5f, ay - 1.5f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId));
        g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const auto box = juce::Rectangle<float> (15.0f, 15.0f).withCentre ({ 9.0f, (float) b.getHeight() * 0.5f });
        const bool on = b.getToggleState();
        g.setColour (on ? Theme::accent.withAlpha (0.25f) : Theme::well);
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (on ? Theme::accent : over ? Theme::text : Theme::dim);
        g.drawRoundedRectangle (box, 3.0f, 1.0f);
        if (on)
            g.fillRoundedRectangle (box.reduced (4.0f), 1.5f);
        g.setColour (b.findColour (juce::ToggleButton::textColourId));
        g.setFont (Theme::font (12.5f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (24), juce::Justification::centredLeft, 1);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return Theme::font (12.5f); }
    juce::Font getPopupMenuFont() override { return Theme::font (14.0f); }
    juce::Font getAlertWindowMessageFont() override { return Theme::font (14.0f); }
    juce::Font getAlertWindowTitleFont() override { return Theme::font (16.0f, true); }

    juce::Rectangle<int> getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        const auto layout = tooltipLayout (text);
        const int w = (int) std::ceil (layout.getWidth()) + 16, h = (int) std::ceil (layout.getHeight()) + 16;
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                     pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h).constrainedWithin (parent);
    }

    void drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h) override
    {
        const auto r = juce::Rectangle<float> ((float) w, (float) h);
        g.setColour (Theme::panelTop);
        g.fillRect (r);
        g.setColour (Theme::accent.withAlpha (0.6f));
        g.drawRect (r, 1.0f);
        tooltipLayout (text).draw (g, r.reduced (8.0f));
    }

private:
    static juce::TextLayout tooltipLayout (const juce::String& text)
    {
        juce::AttributedString s;
        s.append (text, Theme::font (13.5f), Theme::text);
        juce::TextLayout layout;
        layout.createLayoutWithBalancedLineLengths (s, 320.0f);
        return layout;
    }
};

//==============================================================================
/** Mando giratorio con su nombre encima y su valor debajo, ligado a un parámetro. El nombre y el valor
    muestran la misma explicación que el mando; las guías lo encuentran por su identificador (el del parámetro). */
class Knob : public juce::Component, public juce::SettableTooltipClient
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& labelText, const juce::String& tooltip,
          juce::Colour colour = Theme::accent)
    {
        setComponentID (paramId);
        setTooltip (tooltip);
        slider.setTooltip (tooltip);        // antes de crear la caja del valor: la copia al crearla
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 16);
        slider.setColour (juce::Slider::trackColourId, colour);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxTextColourId, Theme::text);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, slider);
        if (auto* param = state.getParameter (paramId))
            slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
        addAndMakeVisible (slider);

        label.setText (labelText, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (Theme::font (11.5f));
        label.setColour (juce::Label::textColourId, Theme::dim);
        label.setMinimumHorizontalScale (0.7f);
        label.setBorderSize ({});
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (14));
        slider.setBounds (r);
    }

    juce::Slider slider;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** Lista desplegable ligada a un parámetro, con nombre opcional encima. */
class ChoiceBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& labelText, const juce::String& tooltip)
    {
        setComponentID (paramId);
        setTooltip (tooltip);
        if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (paramId)))
            box.addItemList (param->choices, 1);
        box.setTooltip (tooltip);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, paramId, box);
        addAndMakeVisible (box);

        hasLabel = labelText.isNotEmpty();
        label.setText (labelText, juce::dontSendNotification);
        label.setFont (Theme::font (11.5f));
        label.setColour (juce::Label::textColourId, Theme::dim);
        label.setBorderSize ({});
        label.setInterceptsMouseClicks (false, false);
        addChildComponent (label);
        label.setVisible (hasLabel);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (hasLabel)
            label.setBounds (r.removeFromTop (14));
        box.setBounds (r.withSizeKeepingCentre (r.getWidth(), std::min (r.getHeight(), 24)));
    }

    juce::ComboBox box;

private:
    juce::Label label;
    bool hasLabel = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

/** Botón de encendido ligado a un parámetro. */
class ParamButton : public juce::TextButton
{
public:
    ParamButton (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, const juce::String& text, const juce::String& tooltip,
                 juce::Colour colour = Theme::accent)
        : juce::TextButton (text)
    {
        setComponentID (paramId);
        setClickingTogglesState (true);
        setTooltip (tooltip);
        setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.18f));
        setColour (juce::TextButton::textColourOnId, colour);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, paramId, *this);
    }

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

/** Panel redondeado con título. Sus hijos se colocan a mano dentro de content(). */
class Panel : public juce::Component
{
public:
    explicit Panel (juce::String titleText, juce::Colour colour = Theme::accent) : title (std::move (titleText)), accent (colour)
    {
        setInterceptsMouseClicks (false, true);
    }

    juce::Rectangle<int> content() const { return getLocalBounds().reduced (9, 0).withTrimmedTop (30).withTrimmedBottom (8); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (Theme::panelTop, 0.0f, 0.0f, Theme::panel, 0.0f, 120.0f, false));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (Theme::panelEdge);
        g.drawRoundedRectangle (r, 7.0f, 1.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (11.0f, 10.0f, 3.0f, 12.0f, 1.5f);
        g.setColour (Theme::text);
        g.setFont (Theme::caps (11.5f));
        g.drawText (title, 20, 7, getWidth() - 28, 18, juce::Justification::centredLeft);
    }

private:
    juce::String title;
    juce::Colour accent;
};
