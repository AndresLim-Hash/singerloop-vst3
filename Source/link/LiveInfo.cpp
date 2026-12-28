#include "LiveInfo.h"
#include <algorithm>
#include <cmath>

namespace sl {

static juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

static juce::String sceneLabel (int index, const std::string& name)
{
    const auto t = utf8 (name).trim();
    return t.isEmpty() || t.containsOnly ("0123456789") ? "Escena " + (t.isEmpty() ? juce::String (index + 1) : t) : t;
}

static double barOf (const HostInfo& h) { return std::max (0.25, (double) h.sigNum * 4.0 / (double) h.sigDen); }

/** Compases enteros desde `start` hasta el primer localizador que quede al menos a uno. -1 en `which`: no hay ninguno. */
template <typename List, typename BeatOf>
static int barsToNext (const List& list, BeatOf beatOf, double start, double bar, int& which)
{
    which = -1;
    for (size_t i = 0; i < list.size(); ++i)
        if (const double n = std::round ((beatOf (list[i]) - start) / bar); n >= 1.0)
        {
            which = (int) i;
            return (int) std::min (n, 9999.0);
        }
    return 0;
}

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

void LiveInfo::beforeBlock (const HostInfo& h, double ppq, int n, double sr, Params& p) noexcept
{
    const bool known = h.playing && h.haveBarPos;
    const double bar = barOf (h);
    hostBar_.store (bar, std::memory_order_relaxed);
    hostInto_.store (h.beatsIntoBar, std::memory_order_relaxed);
    if (const juce::SpinLock::ScopedTryLockType guard (shared_); guard.isLocked())
    {
        // El compás más cercano: si la captura empieza en este bloque, es el suyo
        int which = -1;
        sectionBars_ = known && ! locators_.empty()
                           ? barsToNext (locators_, [] (double b) { return b; }, ppq - h.beatsIntoBar + (h.beatsIntoBar > bar * 0.5 ? bar : 0.0), bar, which) : 0;
        follow_.id = askedId_;
        follow_.slot = askedSlot_;
        followBeat_ = askedBeat_;
    }
    p.sectionBars = isOn (sectionOn_) ? sectionBars_ : 0;

    follow_.frame = -1;
    follow_.late = 0.0;
    follow_.queue = std::isnan (followBeat_);
    if (! follow_.queue && known)
    {
        const double perBeat = 60.0 / std::max (20.0, h.bpm) * sr, to = (followBeat_ - ppq) * perBeat;
        if (to < -bar * perBeat) follow_.queue = true;                  // de otro sitio de la canción
        else if (to < (double) n - 0.5)
        {
            follow_.frame = std::max (0, (int) std::lround (to));
            follow_.late = to < -1.0 ? -to : 0.0;
        }
    }
    p.follow = follow_;
    if (! isOn (sceneOn_)) p.follow.slot = -1;
}

SectionPlan LiveInfo::sectionPlan() const { const juce::ScopedLock guard (lock_); return plan_; }

/** Los localizadores para el audio y, para la ventana, lo que mediría la captura desde el próximo compás. */
void LiveInfo::readLocators (const masterlink::Info* info)
{
    SectionPlan plan;
    std::vector<double> beats;
    if (isOn (sectionOn_))
    {
        const double beat = hostBeat_.load (std::memory_order_relaxed);
        if (info == nullptr) plan.why = SectionPlan::noLink;
        else if (info->scene >= 0) plan.why = SectionPlan::session;     // suenan clips de Session: los localizadores no son de lo que se oye
        else
        {
            auto list = info->locators;
            std::stable_sort (list.begin(), list.end(), [] (const auto& a, const auto& b) { return a.beat < b.beat; });
            for (const auto& l : list) beats.push_back (l.beat);
            if (std::isnan (beat)) plan.why = SectionPlan::stopped;
            else
            {
                const double bar = hostBar_.load (std::memory_order_relaxed), into = hostInto_.load (std::memory_order_relaxed);
                int which = -1;
                plan.bars = barsToNext (list, [] (const masterlink::Section& s) { return s.beat; }, beat - into + (into > 0.01 ? bar : 0.0), bar, which);
                plan.why = which >= 0 ? SectionPlan::ok : SectionPlan::noLocator;
                plan.beats = plan.bars * bar;
                if (which >= 0) plan.until = utf8 (list[(size_t) which].name).trim();
            }
        }
    }
    {
        const juce::SpinLock::ScopedLockType guard (shared_);
        locators_.swap (beats);                                         // el antiguo se libera aquí, no en el audio
    }
    const juce::ScopedLock guard (lock_);
    if (plan == plan_) return;
    plan_ = plan;
    version_.fetch_add (1);
}

/** El loop grabado en esa sección: el que suena, si es suyo; si no, el primero de A a C. */
int LiveInfo::loopOf (const juce::String& section) const
{
    const auto is = [&] (int s) { return engine_.hasLoop (s) && loop (s).section == section; };
    if (const int now = engine_.playingSlot(); now >= 0 && is (now)) return now;
    for (int s = 0; s < kSlots; ++s) if (is (s)) return s;
    return -1;
}

void LiveInfo::ask (int slot, double beat)
{
    const juce::SpinLock::ScopedLockType guard (shared_);
    ++askedId_;
    askedSlot_ = slot;
    askedBeat_ = beat;
}

/** La escena lanzada se conoce antes de entrar: su loop se pide para ese pulso. Si no hubo aviso, manda la que suena. */
void LiveInfo::followScene (const masterlink::Info* info)
{
    if (info == nullptr || ! isOn (sceneOn_))
    {
        if (following_) ask (-1, nowhere);
        following_ = false;
        return;
    }
    const double beat = hostBeat_.load (std::memory_order_relaxed);
    const bool first = ! following_;
    following_ = true;
    if (first) { nextScene_ = -1; nextBeat_ = nowhere; }

    const int next = info->nextSceneBeat >= 0.0 ? info->nextScene : -1;
    const bool near = std::abs (beat - nextBeat_) < 0.5;                // NaN: falso
    if (next >= 0)
    {
        if (next != nextScene_ || ! juce::approximatelyEqual (info->nextSceneBeat, nextBeat_))
        {
            nextScene_ = next;
            nextBeat_ = info->nextSceneBeat;
            ask (loopOf (sceneLabel (next, info->nextSceneName)), nextBeat_);
        }
    }
    else if (nextScene_ >= 0 && ! near && ! (beat > nextBeat_))         // anulada. Live la da por lanzada un momento antes de que entre: ésa no
    {
        nextScene_ = -1;
        nextBeat_ = nowhere;
        ask (-1, nowhere);
    }

    const auto name = info->scene >= 0 ? sceneLabel (info->scene, info->sceneName) : juce::String();
    if (info->scene == scene_ && name == sceneName_) return;
    scene_ = info->scene;
    sceneName_ = name;
    if (first || scene_ < 0) return;                                    // al encenderlo, lo que ya suena se queda
    if (scene_ == nextScene_ && (near || (beat > nextBeat_ && beat < nextBeat_ + 8.0))) return;     // la que se anunció: ya está pedida
    ask (loopOf (name), nowhere);
}

void LiveInfo::afterBlock (const HostInfo& h, double ppq, int bars) noexcept
{
    const bool known = h.playing && h.haveBarPos;
    hostBeat_.store (known ? ppq : nowhere, std::memory_order_relaxed);
    const int now = engine_.recordingSlot();
    if (now >= 0 && wasRecording_ < 0)
    {
        // La toma empieza siempre en un compás: el que acaba de entrar en este bloque.
        const double bar = barOf (h);
        takeStart_.store (known ? ppq - h.beatsIntoBar + (h.beatsIntoBar > bar * 0.5 ? bar : 0.0) : nowhere, std::memory_order_relaxed);
        takeBeats_.store (bar * bars, std::memory_order_relaxed);
        takes_.fetch_add (1, std::memory_order_release);
    }
    wasRecording_ = now;
}

void LiveInfo::poll()
{
    readProject();
    {
        const bool on = isOn (sectionOn_) || isOn (sceneOn_), heard = on && link_->alive();
        const auto info = heard ? link_->info() : masterlink::Info();
        readLocators (heard ? &info : nullptr);
        followScene (heard ? &info : nullptr);
    }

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
            take_.section = sceneLabel (info.scene, info.sceneName);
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
