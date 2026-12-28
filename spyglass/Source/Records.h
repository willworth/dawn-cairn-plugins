#pragma once

#include "Processor.h"
#include "Spyglass.h"
#include <mutex>
#include <optional>

namespace spyglass {

// The four reference records: their files, their loops and their sound. Files are decoded and
// measured on this object's own thread. The engine only borrows the sound, so everything about
// when a record may be freed is settled here, and works with the editor open or closed.
class Records final : private juce::Thread {
public:
    using Clip = Spyglass::Clip;
    enum class Stage { empty, loading, ready, missing };

    // Enough of the shape of a record to find its chorus by eye.
    struct Overview {
        static constexpr size_t bins = 560;
        std::array<float, bins> peak {}, body {}; // highest sample, and RMS
    };
    // In seconds, so that it survives a change of sample rate. An empty loop is the whole record.
    struct Loop {
        double from = 0, to = 0;
        bool whole() const noexcept { return to <= from; }
    };
    // Everything the panel shows about one slot. A copy: it never holds the sound itself.
    struct Card {
        Stage stage = Stage::empty;
        juce::String name, path, note; // `note` is a plain sentence when something went wrong or was cut
        double seconds = 0;
        Loop loop;
        Spyglass::Analysis measured;   // of the loop
        bool measuring = false;
        std::shared_ptr<const Overview> overview;
    };

    Records(dawn::ProcessorBase&, Spyglass&);
    ~Records() override;

    // From the panel or the session.
    void load(size_t slot, const juce::File&);
    void clear(size_t slot);
    void setLoop(size_t slot, Loop, bool finished); // measured only once the hand lets go
    void seek(size_t slot, double seconds);
    void measureAgain();
    // Seconds of the reference in its long average. The engine's own count belongs to the mix, and
    // carries on when another record, or another loop, starts the reference's average from nothing.
    float covered() const noexcept;
    Card card(size_t slot) const;
    uint32_t version() const noexcept { return changes.load(); }
    std::weak_ptr<const Clip> clip(size_t slot) const;
    juce::File folder() const; // where the last record came from
    void write(juce::XmlElement&) const;
    void read(const juce::XmlElement&);

    // Passes on what is waiting for the engine and frees what the engine has let go of.
    // The loader does this on its own; the panel does it too, so a long load delays nothing.
    void tend();

    // From the host's side. None of these lock, wait or allocate.
    struct Call {
        explicit Call(Records& r) noexcept : records(r) {
            records.entered.fetch_add(1);
            std::atomic_thread_fence(std::memory_order_seq_cst);
        }
        ~Call() { records.finished.fetch_add(1); }
        Call(const Call&) = delete;
        Call& operator=(const Call&) = delete;
        Records& records;
    };
    void sampleRate(double rate) noexcept { session.store(static_cast<float>(rate)); }
    void gesturesLost() noexcept { lost.store(true); }

private:
    struct Job {
        juce::File file;
        juce::String name;
        uint32_t ticket = 0;
        bool chosenByHand = false, keepLoop = false;
    };
    struct Slot {
        juce::String path, name, note;
        std::shared_ptr<const Clip> clip;
        std::shared_ptr<const Overview> overview;
        double seconds = 0, seekTo = -1;
        Loop loop;
        Spyglass::Analysis measured;
        std::optional<Job> job;
        uint32_t loopTicket = 0;
        bool toMeasure = false, tell = false; // `tell`: the engine has yet to hear about this loop
    };
    struct Retired { size_t slot; std::shared_ptr<const Clip> clip; uint64_t entered; };
    struct Loaded {
        std::shared_ptr<const Clip> clip;
        std::shared_ptr<const Overview> overview;
        double seconds = 0;
        juce::String note;
    };

    void run() override;
    bool work();
    Loaded decode(const Job&, float rate, size_t slot) const;
    void settle(size_t slot, const Job&, Loaded&&);
    void hand(size_t slot, std::shared_ptr<const Clip>);
    void request(size_t slot, Job);
    void deliver();
    void countAfresh() noexcept { baseline.store(engine.view.averaged.load()); }
    void changed() noexcept { ++changes; }
    void wake();
    bool current(size_t slot) const { return juce::roundToInt(unit.value(Spyglass::slot)) == static_cast<int>(slot); }

    dawn::ProcessorBase& unit;
    Spyglass& engine;
    mutable std::mutex guard; // everything below, up to the atomics
    std::array<Slot, Spyglass::slots> slots;
    std::vector<Retired> retired;
    juce::File lastFolder;
    uint64_t sentAt = 0;
    int shownSlot = 0;
    bool sent = false, forget = false;

    std::array<std::atomic<uint32_t>, Spyglass::slots> tickets {}; // a job whose ticket has passed gives up
    std::atomic<uint32_t> changes {1};
    std::atomic<uint64_t> entered {0}, finished {0};
    std::atomic<float> session {48000};
    std::atomic<bool> lost {false};
    std::atomic<float> baseline {0};
};
} // namespace spyglass
