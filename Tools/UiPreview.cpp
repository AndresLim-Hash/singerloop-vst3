// Herramienta de desarrollo: dibuja la interfaz del plugin en un PNG y ejecuta una prueba de estado del proyecto.
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

static void render (SingerLoopProcessor& p, const juce::File& out)
{
    auto editor = std::unique_ptr<juce::AudioProcessorEditor> (p.createEditor());
    editor->setSize (1170, 172);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.5f);
    juce::PNGImageFormat png;
    out.deleteFile();
    juce::FileOutputStream os (out);
    png.writeImageToStream (img, os);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::File outDir (argc > 1 ? argv[1] : ".");

    SingerLoopProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    auto runBlocks = [&] (int count)
    {
        for (int i = 0; i < count; ++i)
        {
            for (int s = 0; s < 512; ++s) { const float v = 0.4f * std::sin (0.05f * (float) (s + i * 512)); buf.setSample (0, s, v); buf.setSample (1, s, 0.8f * v); }
            p.processBlock (buf, midi);
        }
    };
    runBlocks (4);                                   // el primer bloque fija el estado de partida de los botones
    render (p, outDir.getChildFile ("ui_idle.png"));

    // graba un loop de 1 compás a 120 BPM (96000 muestras): sin playhead el host está "parado": hay un compás de cuenta
    p.pressTrigger ((int) sl::Command::Capture, true); p.pressTrigger ((int) sl::Command::Capture, false);
    runBlocks (60);
    render (p, outDir.getChildFile ("ui_preroll.png"));
    runBlocks (200);
    render (p, outDir.getChildFile ("ui_recording.png"));
    runBlocks (200);
    render (p, outDir.getChildFile ("ui_looping.png"));
    std::printf ("estado: %s\n", sl::Engine::statusText (p.engine().getSnapshot()).c_str());

    // estado del proyecto: guardar y recuperar en otra instancia
    juce::MemoryBlock state;
    p.getStateInformation (state);
    std::printf ("tamano del estado: %zu bytes\n", state.getSize());
    SingerLoopProcessor q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    q.setPlayConfigDetails (2, 2, 48000.0, 512);
    q.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> b2 (2, 512);
    for (int s = 0; s < 512; ++s) { b2.setSample (0, s, 0.0f); b2.setSample (1, s, 0.0f); }
    q.processBlock (b2, midi);
    std::printf ("estado recuperado: %s\n", sl::Engine::statusText (q.engine().getSnapshot()).c_str());
    render (q, outDir.getChildFile ("ui_restored.png"));
    return 0;
}
