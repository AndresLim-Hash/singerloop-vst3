// Compatibilidad real: graba un loop con el VST3 antiguo, guarda su estado y lo abre con el nuevo.
//   SingerLoopCompat "<antiguo.vst3>" "<nuevo.vst3>"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

struct Head : juce::AudioPlayHead
{
    double beat = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setIsPlaying (true); p.setBpm (120.0); p.setTimeSignature (TimeSignature { 4, 4 });
        p.setPpqPosition (beat); p.setPpqPositionOfLastBarStart (std::floor (beat / 4.0) * 4.0); return p;
    }
};

static float run (juce::AudioPluginInstance& p, Head& h, double seconds, bool signal)
{
    juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; float peak = 0.0f; static juce::int64 pos = 0;
    for (int k = 0; k < (int) (seconds * 48000 / 512); ++k)
    {
        for (int s = 0; s < 512; ++s) for (int c = 0; c < 2; ++c) b.setSample (c, s, signal ? 0.4f * (float) std::sin (0.03 * (double) (pos + s)) : 0.0f);
        p.processBlock (b, m); peak = std::max (peak, b.getMagnitude (0, 512)); pos += 512; h.beat += 512.0 / 48000.0 * 2.0;
    }
    return peak;
}
static juce::AudioProcessorParameter* param (juce::AudioPluginInstance& p, const juce::String& n)
{
    for (auto* q : p.getParameters()) if (q->getName (64) == n) return q;
    return nullptr;
}

int main (int, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::VST3PluginFormat format;
    const auto load = [&] (const char* path)
    {
        juce::OwnedArray<juce::PluginDescription> d; format.findAllTypesForFile (d, juce::String::fromUTF8 (path));
        juce::String error;
        auto p = d.isEmpty() ? nullptr : format.createInstanceFromDescription (*d[0], 48000.0, 512, error);
        if (p == nullptr) std::printf ("[FAIL] no carga %s: %s\n", path, error.toRawUTF8());
        else std::printf ("%s %s, id %08x\n", p->getName().toRawUTF8(), d[0]->version.toRawUTF8(), d[0]->uniqueId);
        return p;
    };
    auto a = load (argv[1]), b = load (argv[2]);
    if (a == nullptr || b == nullptr) return 1;
    int bad = 0;
    for (auto* q : a->getParameters())
    {
        auto* o = dynamic_cast<juce::HostedAudioProcessorParameter*> (q); bool found = false;
        for (auto* w : b->getParameters()) if (auto* n = dynamic_cast<juce::HostedAudioProcessorParameter*> (w)) found = found || (n->getParameterID() == o->getParameterID() && n->getName (64) == o->getName (64));
        if (! found && ! q->getName (64).startsWith ("MIDI CC")) { ++bad; std::printf ("[FAIL] falta el parametro %s\n", q->getName (64).toRawUTF8()); }
    }
    Head ha, hb;
    a->setPlayHead (&ha); b->setPlayHead (&hb);
    a->prepareToPlay (48000.0, 512); b->prepareToPlay (48000.0, 512);
    param (*a, "Volumen")->setValue (0.5f);
    run (*a, ha, 0.3, true);
    param (*a, "CAPTURE")->setValue (1.0f);
    run (*a, ha, 5.0, true);
    juce::MemoryBlock state; a->getStateInformation (state);
    std::printf ("estado de la version antigua: %d bytes\n", (int) state.getSize());
    for (auto* n : { "Hasta el localizador", "Seguir la escena" }) if (auto* q = param (*b, n)) q->setValue (1.0f);
    param (*b, "Volumen de entrada")->setValue (0.2f);      // un proyecto antiguo no lo trae: debe volver a 0 dB
    run (*b, hb, 0.1, false);
    b->setStateInformation (state.getData(), (int) state.getSize());
    const float before = run (*b, hb, 0.5, false);
    for (auto* n : { "Hasta el localizador", "Seguir la escena" })
        if (param (*b, n) == nullptr || param (*b, n)->getValue() > 0.0f) { ++bad; std::printf ("[FAIL] %s no queda apagado\n", n); }
    if (std::abs (param (*b, "Volumen")->getValue() - 0.5f) > 0.01f) { ++bad; std::printf ("[FAIL] volumen\n"); }
    if (std::abs (param (*b, "Volumen de entrada")->getValue() - 60.0f / 72.0f) > 0.002f) { ++bad; std::printf ("[FAIL] volumen de entrada %f\n", param (*b, "Volumen de entrada")->getValue()); }
    param (*b, "Volumen")->setValue (0.909f);
    param (*b, "PLAY / STOP")->setValue (1.0f);
    const float after = run (*b, hb, 4.0, false);
    std::printf ("pico antes de PLAY %.4f, despues %.4f\n", before, after);
    if (before > 0.001f || after < 0.2f) { ++bad; std::printf ("[FAIL] el loop no ha vuelto\n"); }
    std::printf ("%s\n", bad == 0 ? "COMPATIBLE" : "INCOMPATIBLE");
    return bad;
}
