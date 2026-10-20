#pragma once

#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters.h"
#include "SingerLoopEngine.h"

class SingerLoopProcessor : public juce::AudioProcessor
{
public:
    SingerLoopProcessor();
    ~SingerLoopProcessor() override;

    // --- AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Singer Loop"; }
    bool acceptsMidi() const override;
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- acceso para la interfaz
    sl::Engine& engine() { return engine_; }
    juce::AudioProcessorValueTreeState apvts;

    // Botón de la interfaz (índice = sl::Command). Cambia el parámetro del botón, igual que lo haría un pad mapeado en el DAW.
    void pressTrigger (int index, bool down);

    // --- MIDI aprendido dentro del plugin (sólo en hosts que mandan MIDI a efectos)
    void startMidiLearn (int command);                  // -1 = cancelar
    int midiLearnIndex() const { return learnIndex_.load(); }
    void clearMidiMapping (int command);
    juce::String midiMappingText (int command) const;
    juce::String lastMidiText() const;

    // --- uso interno de pruebas
    static constexpr int kStateMagic = 0x534c5031;      // 'SLP1'

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    sl::HostInfo readHost();
    void applyPendingRestore();

    sl::Engine engine_;

    std::atomic<float>* pBars = nullptr;
    std::atomic<float>* pRecSlot = nullptr;
    std::atomic<float>* pAutoFade = nullptr;
    std::atomic<float>* pStretch = nullptr;
    std::atomic<float>* pStopMode = nullptr;
    std::atomic<float>* pTone = nullptr;
    std::atomic<float>* pVolume = nullptr;
    std::atomic<float>* pTrigMode = nullptr;
    std::atomic<float>* pTrig[sl::kNumCommands] = {};

    // botones mapeados desde el host
    float lastTrig_[sl::kNumCommands] = {};
    int64_t sinceTrig_[sl::kNumCommands] = {};
    bool primed_ = false;
    bool lastDownUi_[sl::kNumCommands] = {};

    // MIDI
    std::array<std::atomic<int>, sl::kNumCommands> midiMap_;     // 0 = nada; 1000+n = nota n; 2000+n = CC n
    std::atomic<int> learnIndex_ { -1 };
    int64_t sinceMidi_[sl::kNumCommands] = {};
    std::atomic<int> lastMidiKind_ { 0 }, lastMidiNum_ { 0 }, lastMidiVal_ { 0 };

    // estado pendiente (set llegó antes de prepareToPlay)
    struct PendingSlot
    {
        bool valid = false;
        sl::SlotMeta meta;
        std::vector<float> L, R;
    };
    juce::CriticalSection restoreLock_;
    PendingSlot pending_[sl::kSlots];
    int pendingActive_ = -1;
    bool havePending_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SingerLoopProcessor)
};
