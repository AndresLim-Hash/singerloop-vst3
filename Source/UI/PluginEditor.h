// Ventana de Singer Loop: lienzo de 1000 x 600 que se escala entero con la ventana.
#pragma once

#include "../Plugin/PluginProcessor.h"
#include "Guide.h"
#include "Look.h"

class SingerLoopEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SingerLoopEditor (SingerLoopProcessor&);
    ~SingerLoopEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kDesignW = 1000, kDesignH = 600;
    enum Section { secHeader = 0, secLoops, secRecord, secPlay, secLoop, secOutput, secMidi, secDaw, numSections };

    // También los usa Tools/UiPreview para las capturas y las comprobaciones.
    void startTour (bool automatic);
    void startSectionGuide (int section);
    void showMidiPanel (bool shouldShow);
    void refreshNow (bool blink);
    Guide& guide();
    juce::Component& canvas();
    static bool allowAutomaticTour;

private:
    class Content;
    void timerCallback() override;

    SingerLoopProcessor& processor_;
    SingerLook look_;
    std::unique_ptr<Content> content_;
    juce::TooltipWindow tooltip_ { this, 600 };
    int tick_ = 0;
    bool blink_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SingerLoopEditor)
};
