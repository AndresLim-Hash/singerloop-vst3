#pragma once

#include <array>
#include <atomic>
#include <limits>
#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters.h"
#include "SingerLoopEngine.h"
#include "../link/LiveInfo.h"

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
    // El loop suena sin que entre audio: sin una cola infinita, un DAW puede dejar de llamar al plugin en silencio y cortarlo.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- acceso para la interfaz
    sl::Engine& engine() { return engine_; }
    sl::LiveInfo& live() { return live_; }
    juce::AudioProcessorValueTreeState apvts;

    // Botón de la interfaz (índice = sl::Command). Cambia el parámetro del botón, igual que lo haría un pad mapeado en el DAW.
    void pressTrigger (int index, bool down);

    // --- MIDI aprendido dentro del plugin (sólo en hosts que mandan MIDI a efectos)
    void startMidiLearn (int command);                  // -1 = cancelar
    int midiLearnIndex() const { return learnIndex_.load(); }
    void clearMidiMapping (int command);
    juce::String midiMappingText (int command) const;
    juce::String lastMidiText() const;

    // --- ventana (se guardan con el proyecto)
    std::atomic<bool> tourShown { false };              // el tour ya se ha abierto solo en esta instancia
    std::atomic<int> editorWidth { 0 };                 // 0 = tamaño de serie

    // --- uso interno de pruebas
    static constexpr int kStateMagic = 0x534c5031;      // 'SLP1'

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    sl::HostInfo readHost (double& ppq);
    void applyPendingRestore();

    sl::Engine engine_;
    sl::LiveInfo live_ { engine_ };

    std::atomic<float>* pBars = nullptr;
    std::atomic<float>* pRecSlot = nullptr;
    std::atomic<float>* pAutoFade = nullptr;
    std::atomic<float>* pStretch = nullptr;
    std::atomic<float>* pStopMode = nullptr;
    std::atomic<float>* pTone = nullptr;
    std::atomic<float>* pVolume = nullptr;
    std::atomic<float>* pInput = nullptr;
    std::atomic<float>* pSection = nullptr;
    std::atomic<float>* pScene = nullptr;
    std::atomic<float>* pTrigMode = nullptr;
    std::atomic<float>* pTrig[sl::kNumCommands] = {};

    // botones mapeados desde el host
    float lastTrig_[sl::kNumCommands] = {};
    int64_t sinceTrig_[sl::kNumCommands] = {};
    bool primed_ = false;
    std::atomic<uint32_t> restoreCount_ { 0 };          // impar mientras se abre un proyecto: ningún botón puede dispararse por ello
    uint32_t seenRestore_ = 0;
    bool lastDownUi_[sl::kNumCommands] = {};
    std::array<std::atomic<uint32_t>, sl::kNumCommands> uiPress_ {};      // Momentary: pulsaciones hechas en la ventana
    uint32_t seenPress_[sl::kNumCommands] = {};
    bool firedByUi_[sl::kNumCommands] = {};

    // Audio de cada slot ya comprimido: guardar el proyecto otra vez sin haber grabado nada nuevo es inmediato.
    struct SavedSlot { bool valid = false; uint32_t version = 0; juce::MemoryBlock data; };
    SavedSlot saved_[sl::kSlots];
    juce::CriticalSection saveLock_;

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
