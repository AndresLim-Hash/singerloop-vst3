#pragma once

#include <juce_core/juce_core.h>
#include "../Source/link/MasterLink.h"
#include <cstring>

/** Un MASTER LINK simulado, con los mismos mensajes OSC que manda el dispositivo de Max for Live y contestando a las
    ordenes por la red local. Las pruebas usan otros puertos (MASTERLINK_FIRST_PORT): no hablan con un Live abierto. */
struct FakeLive
{
    struct Message
    {
        std::string address, types = ",", data;
        static void text (std::string& to, const std::string& t) { to += t; to.append (4 - t.size() % 4, '\0'); }
        void four (juce::uint32 v) { v = juce::ByteOrder::swapIfLittleEndian (v); data.append (reinterpret_cast<const char*> (&v), 4); }
        explicit Message (std::string a) : address (std::move (a)) { i (1).i (77); }
        Message& i (int v) { types += 'i'; four ((juce::uint32) v); return *this; }
        Message& f (float v) { types += 'f'; juce::uint32 u; std::memcpy (&u, &v, 4); four (u); return *this; }
        Message& s (const std::string& v) { types += 's'; text (data, v); return *this; }
        bool send (masterlink::Receiver& r) const { std::string m; text (m, address); text (m, types); m += data; return r.handle (m.data(), m.size()); }
    };

    masterlink::Receiver& link;
    int revision = 0;

    explicit FakeLive (masterlink::Receiver& r) : link (r) {}

    /** Sigue ahí (el receptor lo da por perdido a los 3 segundos). `mask` 0: el modo Escala de Live está apagado. */
    void key (int root, int mask, const char* name, float a4 = 440.0f)
    {
        Message ("/ml/key").i (mask != 0 ? 1 : 0).i (root).i (mask != 0 ? mask : 2741).s (name).send (link);
        Message ("/ml/tuning").f (a4).s ("").send (link);
    }
    void scene (int index, const char* name) { Message ("/ml/scene").i (index).s (name).send (link); }
    /** Escena lanzada que espera su turno. Sin argumentos: ninguna. */
    void next (int index = -1, const char* name = "", float beat = -1.0f) { Message ("/ml/next").i (index).s (name).f (beat).send (link); }
    void locators (const std::vector<std::pair<float, const char*>>& all)
    {
        Message m ("/ml/sections");
        m.i (++revision).i (0).i ((int) all.size()).i (0);
        for (const auto& [beat, name] : all) m.f (beat).s (name);
        m.send (link);
    }
    /** Acordes de un clip de `length` pulsos que se repite y cuyo principio cae en el pulso `anchor` de la canción. */
    void chords (const std::vector<std::pair<float, const char*>>& all, float length, float anchor)
    {
        Message m ("/ml/pattern");
        m.i (++revision).i (0).i ((int) all.size()).i (0);
        for (const auto& [beat, name] : all) m.f (beat).i (*name != 0 ? 145 : 0).i (*name != 0 ? 0 : -1).i (*name != 0 ? 0 : -1).s (name);
        m.send (link);
        Message ("/ml/play").i (0).i (revision).f (anchor).f (0.0f).f (length).s ("Piano").send (link);
    }
};
