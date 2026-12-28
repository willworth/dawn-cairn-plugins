#include "Records.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace spyglass {
using juce::File;
using juce::String;

Records::Records(dawn::ProcessorBase& owner, Spyglass& borrower)
    : Thread("Spyglass records"), unit(owner), engine(borrower) {}

// Waits for a load to notice. The sound is freed after that, when no host call can be running.
Records::~Records() { stopThread(-1); }

void Records::wake() {
    // No thread at all until there is a first record to look after.
    if (!isThreadRunning()) startThread(Priority::low);
    notify();
}

void Records::request(size_t slot, Job job) {
    job.ticket = ++tickets[slot];
    slots[slot].job = std::move(job);
    slots[slot].note = {};
    changed();
}

void Records::load(size_t slot, const File& file) {
    if (slot >= slots.size()) return;
    {
        const std::scoped_lock lock(guard);
        const auto& s = slots[slot];
        // A missing record that has been found again keeps its loop.
        const bool missing = !s.clip && s.path.isNotEmpty();
        lastFolder = file.getParentDirectory();
        request(slot, {file, file.getFileNameWithoutExtension(), 0, true, missing});
    }
    wake();
}

void Records::clear(size_t slot) {
    if (slot >= slots.size()) return;
    {
        const std::scoped_lock lock(guard);
        ++tickets[slot];
        hand(slot, nullptr);
        slots[slot] = {};
        changed();
    }
    tend();
}

void Records::setLoop(size_t slot, Loop loop, bool finishedMoving) {
    if (slot >= slots.size()) return;
    {
        const std::scoped_lock lock(guard);
        auto& s = slots[slot];
        if (!s.clip) return;
        s.loop = loop;
        s.tell = true;
        ++s.loopTicket;
        s.toMeasure = !loop.whole();
        if (loop.whole()) s.measured = s.clip->whole;
        else if (!finishedMoving) s.toMeasure = false;
        if (!loop.whole()) s.measured.valid = false;
        if (current(slot)) countAfresh();
        changed();
    }
    tend();
    if (finishedMoving) wake();
}

void Records::seek(size_t slot, double seconds) {
    if (slot >= slots.size()) return;
    {
        const std::scoped_lock lock(guard);
        slots[slot].seekTo = std::max(0., seconds);
    }
    tend();
}

void Records::measureAgain() {
    {
        const std::scoped_lock lock(guard);
        forget = true;
        countAfresh();
    }
    tend();
}

float Records::covered() const noexcept {
    const float now = engine.view.averaged.load(), before = baseline.load();
    return now < before ? now : now - before;
}

Records::Card Records::card(size_t slot) const {
    const std::scoped_lock lock(guard);
    const auto& s = slots[slot];
    Card c;
    c.stage = s.job ? Stage::loading : s.clip ? Stage::ready : s.path.isNotEmpty() ? Stage::missing : Stage::empty;
    c.name = s.job ? s.job->name : s.name;
    c.path = s.path;
    c.note = s.note;
    if (s.job) return c;
    c.seconds = s.seconds;
    c.loop = s.loop;
    c.measured = s.measured;
    c.measuring = s.toMeasure;
    c.overview = s.overview;
    return c;
}

std::weak_ptr<const Records::Clip> Records::clip(size_t slot) const {
    const std::scoped_lock lock(guard);
    return slots[slot].clip;
}

File Records::folder() const {
    const std::scoped_lock lock(guard);
    return lastFolder.isDirectory() ? lastFolder : File::getSpecialLocation(File::userMusicDirectory);
}

// ---- The session holds where a record is, never the record.

void Records::write(juce::XmlElement& root) const {
    const std::scoped_lock lock(guard);
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto& s = slots[i];
        const bool byHand = s.job && s.job->chosenByHand;
        const auto path = byHand ? s.job->file.getFullPathName() : s.path;
        if (path.isEmpty()) continue;
        const auto loop = !s.job || s.job->keepLoop ? s.loop : Loop {};
        auto* record = root.createNewChildElement("Record");
        record->setAttribute("slot", static_cast<int>(i));
        record->setAttribute("file", path);
        record->setAttribute("name", byHand ? s.job->name : s.name);
        record->setAttribute("from", loop.from);
        record->setAttribute("to", loop.to);
    }
}

void Records::read(const juce::XmlElement& root) {
    bool waiting = false;
    {
        const std::scoped_lock lock(guard);
        std::array<const juce::XmlElement*, Spyglass::slots> found {};
        for (const auto* record : root.getChildWithTagNameIterator("Record"))
            if (const int i = record->getIntAttribute("slot", -1); juce::isPositiveAndBelow(i, static_cast<int>(found.size())))
                found[static_cast<size_t>(i)] = record;
        for (size_t i = 0; i < slots.size(); ++i) {
            auto& s = slots[i];
            const auto path = found[i] ? found[i]->getStringAttribute("file") : String();
            Loop loop;
            if (found[i]) loop = {found[i]->getDoubleAttribute("from"), found[i]->getDoubleAttribute("to")};
            if (!(std::isfinite(loop.from) && std::isfinite(loop.to) && loop.from >= 0 && loop.to <= Clip::longest + 1)) loop = {};
            if (path.isNotEmpty() && path == s.path && s.clip && !s.job) {
                // Undo and preset changes come this way too. The record is already here.
                s.loop = loop;
                s.tell = true;
                ++s.loopTicket;
                s.toMeasure = !loop.whole();
                if (loop.whole()) s.measured = s.clip->whole;
                else s.measured.valid = false;
                waiting = true;
                continue;
            }
            ++tickets[i];
            hand(i, nullptr);
            s = {};
            if (path.isEmpty()) continue;
            s.path = path;
            s.name = found[i]->getStringAttribute("name");
            s.loop = loop;
            const auto file = File::isAbsolutePath(path) ? File(path) : File();
            request(i, {file, s.name, 0, false, true});
            waiting = true;
        }
        countAfresh();
        changed();
    }
    if (waiting) wake();
}

// ---- Lending the sound to the engine

// Call with the lock held. The old record is kept until two things are true: the engine shows
// another one in `held`, and any host call that was already running when the new offer was made
// has returned. The second matters because the engine may have picked the old offer up a moment
// ago and not have shown it yet.
void Records::hand(size_t slot, std::shared_ptr<const Clip> next) {
    auto old = std::exchange(slots[slot].clip, std::move(next));
    engine.offer(slot, slots[slot].clip.get());
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (old) retired.push_back({slot, std::move(old), entered.load()});
}

// Call with the lock held, which also makes every thread that comes here one writer of the
// gesture queue. At most one batch waits at a time, so a host that is not running cannot be
// flooded: later wishes replace earlier ones here instead.
void Records::deliver() {
    if (lost.exchange(false)) for (auto& s : slots) s.tell = s.clip != nullptr;
    // Another record starts its own average from nothing, though the engine goes on counting for the mix.
    if (const int now = juce::roundToInt(unit.value(Spyglass::slot)); std::exchange(shownSlot, now) != now) countAfresh();
    if (engine.view.averaged.load() < baseline.load()) baseline.store(0); // the engine has started again
    const auto calls = finished.load();
    if (sent && calls == sentAt) return;
    sent = false;
    const auto post = [&](int kind, size_t slot, double seconds, double rate) {
        unit.post({kind, static_cast<int>(slot), juce::roundToInt(std::min(seconds, Clip::longest + 1) * rate)});
        sent = true;
    };
    for (size_t i = 0; i < slots.size(); ++i) {
        auto& s = slots[i];
        if (!s.clip) continue;
        const auto rate = static_cast<double>(s.clip->rate);
        if (std::exchange(s.tell, false)) {
            post(Spyglass::loopFrom, i, s.loop.whole() ? 0. : s.loop.from, rate);
            post(Spyglass::loopTo, i, s.loop.whole() ? 0. : s.loop.to, rate);
        }
        if (const auto to = std::exchange(s.seekTo, -1.); to >= 0) post(Spyglass::seek, i, to, rate);
    }
    if (std::exchange(forget, false)) post(Spyglass::forget, 0, 0, 0);
    sentAt = calls;
}

void Records::tend() {
    std::vector<Retired> free; // let go of outside the lock
    const std::scoped_lock lock(guard);
    deliver();
    const auto still = std::partition(retired.begin(), retired.end(), [this](const Retired& r) {
        return finished.load() < r.entered || engine.view.held[r.slot].load(std::memory_order_acquire) == r.clip.get();
    });
    free.assign(std::make_move_iterator(still), std::make_move_iterator(retired.end()));
    retired.erase(still, retired.end());
}

// ---- The loader

void Records::run() {
    while (!threadShouldExit()) {
        tend();
        if (work()) continue;
        bool asleep = false;
        {
            const std::scoped_lock lock(guard);
            asleep = retired.empty() && std::none_of(slots.begin(), slots.end(), [](const Slot& s) { return s.clip != nullptr; });
        }
        wait(asleep ? -1 : 40);
    }
}

// One piece of work. False when there is nothing to do.
bool Records::work() {
    const float rate = session.load();
    std::optional<Job> job;
    std::shared_ptr<const Clip> measure;
    Loop loop;
    uint32_t ticket = 0;
    size_t at = 0;
    {
        const std::scoped_lock lock(guard);
        // The host has moved to another sample rate. The engine already treats these as empty.
        for (size_t i = 0; i < slots.size(); ++i) {
            auto& s = slots[i];
            if (!s.clip || std::abs(s.clip->rate - rate) <= 0.f) continue;
            hand(i, nullptr);
            s.overview = nullptr;
            if (!s.job) request(i, {File(s.path), s.name, 0, false, true});
        }
        for (size_t i = 0; i < slots.size() && !job; ++i) if (slots[i].job) { job = slots[i].job; at = i; }
        for (size_t i = 0; i < slots.size() && !job && !measure; ++i) {
            const auto& s = slots[i];
            if (!s.toMeasure || !s.clip) continue;
            measure = s.clip;
            loop = s.loop;
            ticket = s.loopTicket;
            at = i;
        }
    }
    if (job) {
        settle(at, *job, decode(*job, rate, at));
        return true;
    }
    if (!measure) return false;
    const auto sample = [&](double seconds) { return static_cast<size_t>(std::max(0., seconds * static_cast<double>(measure->rate) + .5)); };
    const auto result = Spyglass::analyse(*measure, sample(loop.from), sample(loop.to));
    const std::scoped_lock lock(guard);
    auto& s = slots[at];
    if (s.clip == measure && s.loopTicket == ticket) {
        s.measured = result;
        s.toMeasure = false;
        changed();
    }
    return true;
}

Records::Loaded Records::decode(const Job& job, float rate, size_t slot) const {
    const String unreadable = "Could not read this file. Try WAV, AIFF, FLAC, MP3 or M4A.";
    const auto abandoned = [&] { return threadShouldExit() || tickets[slot].load() != job.ticket; };
    if (!job.file.existsAsFile()) return {{}, {}, 0, "This file is not where it was."};
    try {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(job.file));
        if (!reader || !(reader->sampleRate >= 8000 && reader->sampleRate <= 384000) || reader->lengthInSamples <= 0 || reader->numChannels == 0)
            return {{}, {}, 0, unreadable};
        const auto most = static_cast<juce::int64>(Clip::longest * reader->sampleRate);
        const auto length = static_cast<int>(std::min(reader->lengthInSamples, most));
        const int channels = reader->numChannels > 1 ? 2 : 1;
        std::array<std::vector<float>, 2> sound;
        for (int i = 0; i < channels; ++i) sound[static_cast<size_t>(i)].resize(static_cast<size_t>(length));
        for (int from = 0; from < length; from += 1 << 16) {
            if (abandoned()) return {};
            const std::array<float*, 2> into {sound[0].data() + from, channels == 2 ? sound[1].data() + from : nullptr};
            if (!reader->read(into.data(), channels, from, std::min(1 << 16, length - from))) return {{}, {}, 0, unreadable};
        }
        Loaded result;
        result.clip = Spyglass::make(sound[0], sound[1], reader->sampleRate, rate);
        if (!result.clip) return {{}, {}, 0, unreadable};
        if (!result.clip->whole.valid) return {{}, {}, 0, "There is no sound in this file."};
        if (abandoned()) return {};
        const auto& clip = *result.clip;
        result.seconds = static_cast<double>(clip.size()) / static_cast<double>(clip.rate);
        if (reader->lengthInSamples > most) result.note = "Longer than ten minutes: only the first ten are kept.";
        auto shape = std::make_shared<Overview>();
        for (size_t bin = 0; bin < Overview::bins; ++bin) {
            const auto from = bin * clip.size() / Overview::bins, to = std::max(from + 1, (bin + 1) * clip.size() / Overview::bins);
            float peak = 0;
            double power = 0;
            for (auto i = from; i < std::min(to, clip.size()); ++i) {
                const float l = clip.left[i], r = clip.right[i];
                peak = std::max({peak, std::abs(l), std::abs(r)});
                power += static_cast<double>(l * l + r * r);
            }
            shape->peak[bin] = peak;
            shape->body[bin] = static_cast<float>(std::sqrt(.5 * power / static_cast<double>(to - from)));
        }
        result.overview = std::move(shape);
        return result;
    } catch (const std::bad_alloc&) {
        return {{}, {}, 0, "There is not enough memory for this file."};
    }
}

void Records::settle(size_t slot, const Job& job, Loaded&& loaded) {
    const std::scoped_lock lock(guard);
    auto& s = slots[slot];
    if (threadShouldExit() || tickets[slot].load() != job.ticket) return; // cleared, or another file was chosen
    if (loaded.clip && std::abs(loaded.clip->rate - session.load()) > 0.f) return; // the job is still there, and starts again
    s.job.reset();
    s.note = loaded.note;
    changed();
    if (!loaded.clip) return; // a file chosen by hand leaves the slot as it was; a restored one shows as missing
    hand(slot, std::move(loaded.clip));
    s.path = job.file.getFullPathName();
    s.name = job.name;
    s.overview = std::move(loaded.overview);
    s.seconds = loaded.seconds;
    if (!job.keepLoop || s.loop.from >= s.seconds) s.loop = {};
    s.loop.to = std::min(s.loop.to, s.seconds);
    s.measured = s.clip->whole;
    s.toMeasure = !s.loop.whole();
    s.tell = true;
    ++s.loopTicket;
    if (current(slot)) countAfresh();
}
} // namespace spyglass
