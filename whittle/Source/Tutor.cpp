#include "Tutor.h"
#include "Bridge.h"
#include "Plugin.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>

namespace whittle {
using namespace bridge;

// Pairing is deliberately tied to a visible editor. The worker never owns or
// dereferences a processor. Only tick() on the message thread may change B.
struct Tutor::Session {
    Mailbox box;
    State current;
    std::mutex guard;
    std::condition_variable changed;
    std::optional<Request> pending;
    std::atomic<bool> failed {false};
    bool stop = false;
    std::thread worker;

    bool start() {
        current.id = randomHex(6);
        current.key = randomHex(16);
        current.until = now() + lifetimeMs;
        if (!box.connect(current.id, true)) return false;
        try {
            worker = std::thread([this] {
                try { run(); }
                catch (...) { failed.store(true); }
            });
        } catch (const std::system_error&) {
            return false;
        }
        return true;
    }
    ~Session() {
        {
            const std::lock_guard lock(guard);
            stop = true;
        }
        changed.notify_one();
        if (worker.joinable()) worker.join();
    }
    void run() {
        int64 last = 0, lastRevision = 0;
        bool lastReady = false;
        String lastReply;
        while (true) {
            State out;
            bool waiting;
            {
                std::unique_lock lock(guard);
                if (changed.wait_for(lock, std::chrono::milliseconds(80), [this] { return stop; })) return;
                out = current;
                waiting = pending.has_value();
            }
            if (out.revision == 0) continue;
            const auto time = now();
            if (time >= out.until) { failed.store(true); return; }
            if (time - last >= 2000 || out.revision != lastRevision ||
                out.view.ready != lastReady || out.reply != lastReply) {
                out.timestamp = time;
                if (!box.send(Item::snapshot, encode(out))) { failed.store(true); return; }
                last = time;
                lastRevision = out.revision;
                lastReady = out.view.ready;
                lastReply = out.reply;
            }
            if (waiting || !box.hasRequest()) continue;
            const auto value = box.read(Item::request);
            const auto req = value ? decodeRequest(*value) : std::nullopt;
            if (!req || req->id != out.id || req->key != out.key || req->nonce == out.reply) {
                box.consume();
                continue;
            }
            {
                const std::lock_guard lock(guard);
                pending = *req;
            }
            // Leave the request file in place until the message thread has
            // finished with this particular target, including its idle wait.
            for (;;) {
                std::unique_lock lock(guard);
                changed.wait_for(lock, std::chrono::milliseconds(100), [this] { return stop || !pending; });
                if (stop) return;
                if (!pending) break;
                // The next loop in run() must keep snapshots fresh even if
                // the player holds a note for the whole request window.
                const auto t = now();
                if (t - last >= 1500) {
                    out = current;
                    lock.unlock();
                    out.timestamp = t;
                    if (!box.send(Item::snapshot, encode(out))) { failed.store(true); return; }
                    last = t;
                }
            }
            box.consume();
        }
    }

    void update(Plugin& p) {
        const auto read = [&p]() {
            const auto stage = p.stage();
            bridge::View v {stage, p.canLoadTarget(), effective(p.yours(), stage), effective(p.target(), stage)};
            v.a[output] = v.b[output] = defaults()[output];
            return v;
        };
        auto view = read();
        const auto time = now();
        std::unique_lock lock(guard);
        if (view.stage != current.view.stage || view.a != current.view.a || view.b != current.view.b)
            ++current.revision;
        current.view = view;
        if (!pending) return;
        const auto& r = *pending;
        const auto expired = r.timestamp < time - requestMs || r.timestamp > time + 1000;
        const auto stale = r.stage != view.stage || r.revision != current.revision;
        if (!stale && !expired && !view.ready) return;
        current.reply = r.nonce;
        current.result = expired ? "expired" : stale ? "stale" : "loaded";
        if (!expired && !stale) {
            const auto patch = r.b;
            lock.unlock();
            p.replaceTarget(patch);
            view = read();
            lock.lock();
            current.view = view;
            if (view.b == patch) ++current.revision;
            else current.result = "busy";
        }
        pending.reset();
        lock.unlock();
        changed.notify_one();
    }
};

Tutor::Tutor() = default;
Tutor::~Tutor() = default;
bool Tutor::isEnabled() const { return session != nullptr; }
bool Tutor::setEnabled(bool enable) {
    if (!enable) {
        session.reset();
        message.clear();
        return true;
    }
    if (session) return true;
    auto s = std::make_unique<Session>();
    if (!s->start()) { message = "Pairing unavailable"; return false; }
    message = String::fromUTF8("Paired · ") + s->current.id;
    session = std::move(s);
    return true;
}
juce::String Tutor::status() const { return message.isEmpty() ? "Tutor off" : message; }
void Tutor::tick(Plugin& p) {
    if (!session) return;
    if (!p.learning() || p.stage() < 1 || p.stage() > 7) { setEnabled(false); return; }
    if (session->failed.load() || now() >= session->current.until) {
        setEnabled(false);
        message = "Pair again";
        return;
    }
    session->update(p);
}
} // namespace whittle
