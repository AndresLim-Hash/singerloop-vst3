#include "PluginProcessor.h"
#include "../UI/PluginEditor.h"

namespace {

constexpr int kBarsChoices[6] = { 1, 2, 4, 8, 16, 32 };
constexpr int kStateVersion = 1;
constexpr double kTriggerDebounceSeconds = 0.12;
constexpr double kMidiDebounceSeconds = 0.15;          // igual que el Singer Loop MIDI: una misma tecla no repite antes de 150 ms

void writeSlot (juce::MemoryOutputStream& out, const sl::SlotMeta& m, const std::vector<float>& L, const std::vector<float>& R)
{
    out.writeInt (m.bars);
    out.writeDouble (m.beats);
    out.writeDouble (m.tempo);
    out.writeDouble (m.sampleRate);
    out.writeInt64 (m.frames);

    juce::MemoryBlock raw ((size_t) m.frames * 2 * sizeof (float));
    std::memcpy (raw.getData(), L.data(), (size_t) m.frames * sizeof (float));
    std::memcpy (static_cast<char*> (raw.getData()) + (size_t) m.frames * sizeof (float), R.data(), (size_t) m.frames * sizeof (float));

    juce::MemoryBlock comp;
    {
        juce::MemoryOutputStream cs (comp, false);
        juce::GZIPCompressorOutputStream gz (cs, 6);
        gz.write (raw.getData(), raw.getSize());
        gz.flush();
    }
    out.writeInt64 ((juce::int64) raw.getSize());
    out.writeInt64 ((juce::int64) comp.getSize());
    out.write (comp.getData(), comp.getSize());
}

bool readSlot (juce::MemoryInputStream& in, sl::SlotMeta& m, std::vector<float>& L, std::vector<float>& R)
{
    m.bars = in.readInt();
    m.beats = in.readDouble();
    m.tempo = in.readDouble();
    m.sampleRate = in.readDouble();
    m.frames = in.readInt64();
    const juce::int64 rawSize = in.readInt64();
    const juce::int64 compSize = in.readInt64();
    // Pase lo que pase con este slot, la lectura sigue donde empieza el siguiente.
    struct SkipTo { juce::MemoryInputStream& s; juce::int64 end; ~SkipTo() { s.setPosition (end); } }
        skip { in, in.getPosition() + juce::jlimit<juce::int64> (0, in.getNumBytesRemaining(), compSize) };
    if (m.frames <= 0 || m.frames > 200000000 || m.sampleRate < 8000.0 || m.sampleRate > 400000.0
        || rawSize != m.frames * 2 * (juce::int64) sizeof (float) || compSize <= 0 || compSize > in.getNumBytesRemaining())
        return false;

    juce::MemoryBlock comp ((size_t) compSize);
    if (in.read (comp.getData(), (int) compSize) != (int) compSize) return false;

    juce::MemoryInputStream cin (comp, false);
    juce::GZIPDecompressorInputStream gz (cin);
    juce::MemoryBlock raw ((size_t) rawSize);
    size_t got = 0;
    while (got < (size_t) rawSize)
    {
        const int n = gz.read (static_cast<char*> (raw.getData()) + got, (int) std::min<size_t> ((size_t) rawSize - got, 1 << 20));
        if (n <= 0) break;
        got += (size_t) n;
    }
    if (got != (size_t) rawSize) return false;

    L.resize ((size_t) m.frames);
    R.resize ((size_t) m.frames);
    std::memcpy (L.data(), raw.getData(), (size_t) m.frames * sizeof (float));
    std::memcpy (R.data(), static_cast<const char*> (raw.getData()) + (size_t) m.frames * sizeof (float), (size_t) m.frames * sizeof (float));
    return true;
}

} // namespace

// ------------------------------------------------------------------------------------------------

juce::AudioProcessorValueTreeState::ParameterLayout SingerLoopProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { sl::ids::bars, 1 }, "Loop Length",
                                                        StringArray { "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { sl::ids::recSlot, 1 }, "Rec Slot",
                                                        StringArray { "Slot A", "Slot B", "Slot C" }, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { sl::ids::autoFade, 1 }, "Auto Fade", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { sl::ids::stretch, 1 }, "Time Stretch", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { sl::ids::stopMode, 1 }, "Al Parar",
                                                        StringArray { "SILENCIO", "MAIN" }, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { sl::ids::tone, 1 }, "Tono", false));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { sl::ids::volume, 1 }, "Volumen",
                                                       NormalisableRange<float> (-60.0f, 6.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { sl::ids::trigMode, 1 }, "Botones desde el host",
                                                        StringArray { "Toggle", "Momentary" }, 0));
    for (int i = 0; i < sl::kNumCommands; ++i)
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { sl::ids::triggers[i], 1 }, sl::ids::triggerNames[i], false));
    // Al final y con versión 2: así no se mueve la posición de los parámetros que ya usan los proyectos guardados
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { sl::ids::input, 2 }, "Volumen de entrada",
                                                       NormalisableRange<float> (-60.0f, 12.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { sl::ids::section, 3 }, "Hasta el localizador", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { sl::ids::scene, 3 }, "Seguir la escena", false));
    return layout;
}

SingerLoopProcessor::SingerLoopProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SINGERLOOP", createLayout())
{
    pBars = apvts.getRawParameterValue (sl::ids::bars);
    pRecSlot = apvts.getRawParameterValue (sl::ids::recSlot);
    pAutoFade = apvts.getRawParameterValue (sl::ids::autoFade);
    pStretch = apvts.getRawParameterValue (sl::ids::stretch);
    pStopMode = apvts.getRawParameterValue (sl::ids::stopMode);
    pTone = apvts.getRawParameterValue (sl::ids::tone);
    pVolume = apvts.getRawParameterValue (sl::ids::volume);
    pInput = apvts.getRawParameterValue (sl::ids::input);
    pTrigMode = apvts.getRawParameterValue (sl::ids::trigMode);
    pSection = apvts.getRawParameterValue (sl::ids::section);
    pScene = apvts.getRawParameterValue (sl::ids::scene);
    live_.setSwitches (pSection, pScene);
    for (int i = 0; i < sl::kNumCommands; ++i)
    {
        pTrig[i] = apvts.getRawParameterValue (sl::ids::triggers[i]);
        midiMap_[(size_t) i].store (0);
    }
}

SingerLoopProcessor::~SingerLoopProcessor() = default;

bool SingerLoopProcessor::acceptsMidi() const
{
#if JucePlugin_WantsMidiInput
    return true;
#else
    return false;
#endif
}

bool SingerLoopProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

juce::AudioProcessorEditor* SingerLoopProcessor::createEditor()
{
    return new SingerLoopEditor (*this);
}

void SingerLoopProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine_.prepare (sampleRate, samplesPerBlock);
    primed_ = false;
    for (auto& s : sinceMidi_) s = 1 << 30;
    for (auto& s : sinceTrig_) s = 1 << 30;
    applyPendingRestore();
}

sl::HostInfo SingerLoopProcessor::readHost (double& beat)
{
    beat = 0.0;
    sl::HostInfo h;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            h.playing = pos->getIsPlaying();
            if (auto bpm = pos->getBpm())
                if (*bpm > 0.0) { h.haveTempo = true; h.bpm = *bpm; }
            if (auto ts = pos->getTimeSignature())
                if (ts->numerator > 0 && ts->denominator > 0) { h.sigNum = ts->numerator; h.sigDen = ts->denominator; }
            if (auto ppq = pos->getPpqPosition())
            {
                const double bb = std::max (0.25, (double) h.sigNum * 4.0 / (double) h.sigDen);
                beat = *ppq;
                double into = *ppq;
                if (auto bs = pos->getPpqPositionOfLastBarStart()) into = *ppq - *bs;
                into = std::fmod (into, bb);
                if (into < 0.0) into += bb;
                h.beatsIntoBar = into;
                h.haveBarPos = true;
            }
        }
    }
    return h;
}

void SingerLoopProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || engine_.sampleRate() <= 0.0 || n <= 0)
    {
        midi.clear();
        return;
    }
    const double sr = engine_.sampleRate();

    // --- ajustes
    sl::Params p;
    p.bars = kBarsChoices[juce::jlimit (0, 5, (int) std::lround (pBars->load()))];
    p.recSlot = juce::jlimit (0, 2, (int) std::lround (pRecSlot->load()));
    p.autoFade = pAutoFade->load() >= 0.5f;
    p.stretch = pStretch->load() >= 0.5f;
    p.stopToMain = pStopMode->load() >= 0.5f;
    p.tone = pTone->load() >= 0.5f;
    p.volumeDb = pVolume->load();
    p.inputDb = pInput->load();
    p.toneHz = live_.toneHz();

    sl::Command cmds[32];
    int nc = 0;

    // --- botones mapeados desde el host (o pulsados en la interfaz)
    {
        const uint32_t restores = restoreCount_.load();
        if (restores != seenRestore_ || (restores & 1u) != 0u) { seenRestore_ = restores; primed_ = false; }
        const bool momentary = pTrigMode->load() >= 0.5f;
        for (int i = 0; i < sl::kNumCommands; ++i)
        {
            sinceTrig_[i] = std::min<int64_t> (sinceTrig_[i] + n, (int64_t) 1 << 40);
            const float v = pTrig[i]->load();
            const uint32_t presses = uiPress_[(size_t) i].load();
            const bool pressed = presses != seenPress_[i];              // un clic más corto que el bloque de audio también cuenta
            seenPress_[i] = presses;
            if (primed_)
            {
                bool fire = momentary ? (lastTrig_[i] < 0.5f && v >= 0.5f) : (! juce::approximatelyEqual (v, lastTrig_[i]));
                if (fire && (! momentary || firedByUi_[i]) && (double) sinceTrig_[i] < kTriggerDebounceSeconds * sr) fire = false;
                if (momentary && pressed) fire = true;
                if (fire && nc < 32) { cmds[nc++] = (sl::Command) i; sinceTrig_[i] = 0; firedByUi_[i] = pressed; }
            }
            lastTrig_[i] = v;
        }
        primed_ = true;
    }

    // --- MIDI (notas y CC): aprender y disparar
    for (auto& s : sinceMidi_) s = std::min<int64_t> (s + n, (int64_t) 1 << 40);
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        int code = 0, val = 0;
        if (msg.isNoteOn()) { code = 1000 + msg.getNoteNumber(); val = msg.getVelocity(); }
        else if (msg.isController()) { code = 2000 + msg.getControllerNumber(); val = msg.getControllerValue(); }
        else continue;

        lastMidiKind_.store (code >= 2000 ? 2 : 1);
        lastMidiNum_.store (code % 1000);
        lastMidiVal_.store (val);

        const int learn = learnIndex_.load();
        if (learn >= 0 && learn < sl::kNumCommands)
        {
            if (code >= 2000 && val == 0) continue;                     // soltar un CC no cuenta como "tecla"
            for (int i = 0; i < sl::kNumCommands; ++i)
                if (midiMap_[(size_t) i].load() == code) midiMap_[(size_t) i].store (0);   // la misma tecla sólo dispara una orden
            midiMap_[(size_t) learn].store (code);
            learnIndex_.store (-1);
            continue;                                                   // aprender no dispara la orden
        }
        if (val <= 0) continue;                                         // notas: sólo note-on; CC: cualquier valor > 0
        for (int i = 0; i < sl::kNumCommands; ++i)
            if (midiMap_[(size_t) i].load() == code && (double) sinceMidi_[i] >= kMidiDebounceSeconds * sr && nc < 32)
            {
                cmds[nc++] = (sl::Command) i;
                sinceMidi_[i] = 0;
            }
    }
    midi.clear();

    double beat = 0.0;
    const auto host = readHost (beat);
    live_.beforeBlock (host, beat, n, sr, p);
    engine_.processBlock (buffer.getReadPointer (0), buffer.getReadPointer (1),
                          buffer.getWritePointer (0), buffer.getWritePointer (1),
                          n, host, p, cmds, nc);
    live_.afterBlock (host, beat, p.sectionBars > 0 ? p.sectionBars : p.bars);
}

// ------------------------------------------------------------------------------------------------ interfaz -> parámetros

void SingerLoopProcessor::pressTrigger (int index, bool down)
{
    if (index < 0 || index >= sl::kNumCommands) return;
    if (lastDownUi_[index] == down) return;
    lastDownUi_[index] = down;

    auto* param = apvts.getParameter (sl::ids::triggers[index]);
    if (param == nullptr) return;
    const bool momentary = pTrigMode->load() >= 0.5f;
    if (momentary)
    {
        if (down) { uiPress_[(size_t) index].fetch_add (1); param->beginChangeGesture(); }
        param->setValueNotifyingHost (down ? 1.0f : 0.0f);
        if (! down) param->endChangeGesture();
    }
    else if (down)
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->getValue() >= 0.5f ? 0.0f : 1.0f);
        param->endChangeGesture();
    }
}

// ------------------------------------------------------------------------------------------------ MIDI

void SingerLoopProcessor::startMidiLearn (int command)
{
    learnIndex_.store (command >= 0 && command < sl::kNumCommands ? command : -1);
}

void SingerLoopProcessor::clearMidiMapping (int command)
{
    if (command >= 0 && command < sl::kNumCommands) midiMap_[(size_t) command].store (0);
}

juce::String SingerLoopProcessor::midiMappingText (int command) const
{
    if (command < 0 || command >= sl::kNumCommands) return {};
    const int code = midiMap_[(size_t) command].load();
    if (code == 0) return juce::String::fromUTF8 ("\xe2\x80\x94");
    if (code >= 2000) return "CC " + juce::String (code - 2000);
    const int note = code - 1000;
    return "Nota " + juce::String (note) + " (" + juce::MidiMessage::getMidiNoteName (note, true, true, 3) + ")";
}

juce::String SingerLoopProcessor::lastMidiText() const
{
    const int kind = lastMidiKind_.load(), num = lastMidiNum_.load(), val = lastMidiVal_.load();
    if (kind == 1) return "Nota " + juce::String (num) + " (" + juce::MidiMessage::getMidiNoteName (num, true, true, 3) + ") vel " + juce::String (val);
    if (kind == 2) return "CC " + juce::String (num) + " = " + juce::String (val);
    return juce::String::fromUTF8 ("\xe2\x80\x94");
}

// ------------------------------------------------------------------------------------------------ estado del proyecto

void SingerLoopProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream out (destData, false);
    out.writeInt (kStateMagic);
    out.writeInt (kStateVersion);

    // ajustes. Los botones también van, para que el DAW vea los mismos valores; abrir un proyecto nunca los dispara (restoreCount_)
    auto state = apvts.copyState();
    state.setProperty ("tourShown", tourShown.load(), nullptr);
    state.setProperty ("editorWidth", editorWidth.load(), nullptr);
    for (int i = 0; i < sl::kSlots; ++i)
        state.setProperty ("loop" + juce::String (i), live_.loop (i).toText(), nullptr);
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    out.writeString (xml != nullptr ? xml->toString (juce::XmlElement::TextFormat().singleLine()) : juce::String());

    for (int i = 0; i < sl::kNumCommands; ++i) out.writeInt (midiMap_[(size_t) i].load());

    const auto snap = engine_.getSnapshot();
    out.writeInt (snap.active);

    const juce::ScopedLock saving (saveLock_);
    for (int i = 0; i < sl::kSlots; ++i)
    {
        auto& saved = saved_[i];
        const uint32_t version = engine_.slotVersion (i);
        if (saved.valid && saved.version == version)
        {
            out.writeBool (true);
            out.write (saved.data.getData(), saved.data.getSize());
            continue;
        }
        saved = {};
        std::vector<float> L, R;
        sl::SlotMeta meta;
        if (engine_.exportSlot (i, L, R, meta))
        {
            {
                juce::MemoryOutputStream block (saved.data, false);
                writeSlot (block, meta, L, R);
            }
            out.writeBool (true);
            out.write (saved.data.getData(), saved.data.getSize());
            saved.version = version;
            saved.valid = engine_.slotVersion (i) == version;           // si se ha regrabado mientras tanto, no vale para la próxima
        }
        else
        {
            // Si se acaba de restaurar y el motor aún no ha arrancado, se vuelve a guardar lo que estaba pendiente.
            const juce::ScopedLock lock (restoreLock_);
            if (havePending_ && pending_[i].valid)
            {
                out.writeBool (true);
                writeSlot (out, pending_[i].meta, pending_[i].L, pending_[i].R);
            }
            else
            {
                out.writeBool (false);
            }
        }
    }
}

void SingerLoopProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes < 8) return;
    juce::MemoryInputStream in (data, (size_t) sizeInBytes, false);
    if (in.readInt() != kStateMagic) return;
    if (in.readInt() != kStateVersion) return;

    const juce::String xmlText = in.readString();
    restoreCount_.fetch_add (1);
    if (auto xml = juce::parseXML (xmlText))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            const auto state = juce::ValueTree::fromXml (*xml);
            tourShown = (bool) state.getProperty ("tourShown", true);   // sin la propiedad: proyecto de la 1.0, ya sabe usarlo
            editorWidth = (int) state.getProperty ("editorWidth", 0);
            for (int i = 0; i < sl::kSlots; ++i)
                live_.setLoop (i, sl::LoopInfo::fromText (state.getProperty ("loop" + juce::String (i), {}).toString()));
            apvts.replaceState (state);
        }
    }
    if (auto* tone = apvts.getParameter (sl::ids::tone)) tone->setValueNotifyingHost (0.0f);     // el TONO siempre arranca apagado
    restoreCount_.fetch_add (1);

    for (int i = 0; i < sl::kNumCommands; ++i) midiMap_[(size_t) i].store (in.readInt());
    const int active = in.readInt();

    PendingSlot tmp[sl::kSlots];
    for (int i = 0; i < sl::kSlots; ++i)
    {
        if (in.readBool())
            tmp[i].valid = readSlot (in, tmp[i].meta, tmp[i].L, tmp[i].R);
    }
    {
        const juce::ScopedLock lock (restoreLock_);
        for (int i = 0; i < sl::kSlots; ++i) pending_[i] = std::move (tmp[i]);
        pendingActive_ = active;
        havePending_ = true;
    }
    applyPendingRestore();
}

void SingerLoopProcessor::applyPendingRestore()
{
    if (engine_.sampleRate() <= 0.0) return;                            // todavía sin prepareToPlay: se aplicará allí
    const juce::ScopedLock lock (restoreLock_);
    if (! havePending_) return;

    int mask = 0;
    for (int i = 0; i < sl::kSlots; ++i)
    {
        if (pending_[i].valid)
        {
            if (engine_.loadSlot (i, pending_[i].L.data(), pending_[i].R.data(), pending_[i].meta)) mask |= (1 << i);
        }
        else
        {
            engine_.clearSlot (i);
        }
        pending_[i] = PendingSlot();
    }
    engine_.restoreSelection (pendingActive_, mask);
    havePending_ = false;
}

// Punto de entrada que JUCE pide a todo plugin
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SingerLoopProcessor();
}
