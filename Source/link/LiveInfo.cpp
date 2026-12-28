#include "LiveInfo.h"
#include <cmath>

namespace sl {

static juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

juce::String LoopInfo::toText() const
{
    if (empty()) return {};
    auto* o = new juce::DynamicObject();
    juce::var all (o);
    o->setProperty ("section", section);
    o->setProperty ("key", key);
    o->setProperty ("beats", beats);
    juce::Array<juce::var> list;
    for (const auto& c : chords) list.add (juce::Array<juce::var> { c.beat, c.name });
    o->setProperty ("chords", list);
    return juce::JSON::toString (all, true);
}

LoopInfo LoopInfo::fromText (const juce::String& s)
{
    LoopInfo i;
    const auto v = juce::JSON::parse (s);
    i.section = v["section"].toString();
    i.key = v["key"].toString();
    i.beats = (double) v["beats"];
    if (auto* list = v["chords"].getArray())
        for (const auto& c : *list)
            if (c.size() == 2) i.chords.push_back ({ (double) c[0], c[1].toString() });
    return i;
}

LiveInfo::LiveInfo (Engine& e) : engine_ (e) { startTimerHz (20); }

void LiveInfo::afterBlock (const HostInfo& h, double ppq, int bars) noexcept
{
    const bool known = h.playing && h.haveBarPos;
    hostBeat_.store (known ? ppq : nowhere, std::memory_order_relaxed);
    const int now = engine_.recordingSlot();
    if (now >= 0 && wasRecording_ < 0)
    {
        // La toma empieza siempre en un compás: el que acaba de entrar en este bloque.
        const double bar = std::max (0.25, (double) h.sigNum * 4.0 / (double) h.sigDen);
        takeStart_.store (known ? ppq - h.beatsIntoBar + (h.beatsIntoBar > bar * 0.5 ? bar : 0.0) : nowhere, std::memory_order_relaxed);
        takeBeats_.store (bar * bars, std::memory_order_relaxed);
        takes_.fetch_add (1, std::memory_order_release);
    }
    wasRecording_ = now;
}

void LiveInfo::poll()
{
    readProject();

    const int rec = engine_.recordingSlot();
    const auto takes = takes_.load (std::memory_order_acquire);
    if (slot_ >= 0 && (rec != slot_ || takes != seenTakes_))             // la toma ha acabado (cancelada: el slot queda vacío y no se enseña)
    {
        setLoop (slot_, std::move (take_));
        slot_ = -1;
    }
    if (rec < 0 || (slot_ < 0 && takes == seenTakes_)) return;

    if (slot_ < 0)
    {
        slot_ = rec;
        seenTakes_ = takes;
        settled_ = false;
        take_ = {};
        take_.beats = takeBeats_.load (std::memory_order_relaxed);
        setLoop (slot_, {});
    }

    const double start = takeStart_.load (std::memory_order_relaxed), beat = hostBeat_.load (std::memory_order_relaxed);
    if (! link_->alive()) return;
    if (std::isnan (start) || std::isnan (beat))                        // con el DAW parado sólo se sabe la tonalidad
    {
        take_.key = projectKey();
        return;
    }

    // Una escena lanzada en el mismo compás tarda un momento en llegar: lo que vale es lo que se sabe a mitad de la toma.
    const double at = juce::jlimit (0.0, take_.beats, beat - start);
    if (! settled_)
    {
        const auto info = link_->info();
        take_.key = projectKey();
        take_.section = {};
        if (info.scene >= 0)
        {
            take_.section = utf8 (info.sceneName).trim();
            if (take_.section.isEmpty() || take_.section.containsOnly ("0123456789"))
                take_.section = "Escena " + (take_.section.isEmpty() ? juce::String (info.scene + 1) : take_.section);
        }
        else
        {
            double last = -1.0;
            for (const auto& l : info.locators)
                if (l.beat >= 0.0 && l.beat <= start + 0.01 && l.beat >= last) { last = l.beat; take_.section = utf8 (l.name).trim(); }
        }
        readWhole (at);
        settled_ = at >= take_.beats * 0.5;
        return;
    }
    const auto m = link_->at (masterlink::Source::Chords, beat);
    if (! m.busy) addChord (at - m.since, m.hasNow ? &m.now : nullptr);
}

/** Los acordes desde el principio de la toma, con lo último que ha contado MASTER LINK. */
void LiveInfo::readWhole (double to)
{
    const auto before = std::move (take_.chords);
    take_.chords.clear();
    const double start = takeStart_.load (std::memory_order_relaxed);
    double t = 0.0;
    for (int guard = 0; guard < 2000 && t <= to; ++guard)
    {
        const auto m = link_->at (masterlink::Source::Chords, start + t);
        if (m.busy) { take_.chords = before; return; }                  // se estaba actualizando: en la próxima vuelta
        addChord (t - m.since, m.hasNow ? &m.now : nullptr);
        if (! m.hasNext) break;
        t += std::max (0.01, m.until);
    }
}

void LiveInfo::addChord (double beat, const masterlink::Event* e)
{
    const auto name = e != nullptr && e->mask != 0 ? juce::String::fromUTF8 (e->name) : juce::String();
    const auto last = take_.chords.empty() ? juce::String() : take_.chords.back().name;
    if (name == last) return;
    const double from = take_.chords.empty() ? 0.0 : take_.chords.back().beat;
    take_.chords.push_back ({ juce::jlimit (from, std::max (from, take_.beats), beat), name });
}

void LiveInfo::readProject()
{
    static const char* const notes[] = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
    juce::String tonicNow, keyNow;
    float hz = 220.0f;
    const auto k = link_->key();
    if (link_->alive() && k.received && k.scaleMode && k.root >= 0 && k.root < 12)
    {
        const auto info = link_->info();
        tonicNow = notes[k.root];
        keyNow = (tonicNow + " " + utf8 (info.scaleName)).trim();
        const int fromA = (k.root - 9 + 18) % 12 - 6;                   // la tónica más cercana al La de 220 Hz: de Re# a Re
        const double a3 = info.a4 >= 300.0 && info.a4 <= 600.0 ? info.a4 * 0.5 : 220.0;
        hz = (float) (a3 * std::pow (2.0, fromA / 12.0));
    }
    toneHz_.store (hz, std::memory_order_relaxed);
    const juce::ScopedLock guard (lock_);
    if (keyNow == key_ && tonicNow == tonic_) return;
    key_ = keyNow;
    tonic_ = tonicNow;
    version_.fetch_add (1);
}

LoopInfo LiveInfo::loop (int slot) const
{
    const juce::ScopedLock guard (lock_);
    return loops_[(size_t) juce::jlimit (0, kSlots - 1, slot)];
}

void LiveInfo::setLoop (int slot, LoopInfo i)
{
    const juce::ScopedLock guard (lock_);
    loops_[(size_t) juce::jlimit (0, kSlots - 1, slot)] = std::move (i);
    version_.fetch_add (1);
}

juce::String LiveInfo::projectKey() const { const juce::ScopedLock guard (lock_); return key_; }
juce::String LiveInfo::tonic() const { const juce::ScopedLock guard (lock_); return tonic_; }

} // namespace sl
