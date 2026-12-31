#pragma once

#include "Params.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <string>
#include <vector>

// The files in this exchange are deliberately short lived. Only the editor
// and local CLI know about them. The processor serialises no pairing data.
namespace whittle::bridge {
using juce::var;
using juce::String;
using juce::int64;

constexpr int64 freshMs = 8000, requestMs = 60000, lifetimeMs = 60 * 60 * 1000;
constexpr size_t maxBytes = 65536;
inline constexpr auto version = "whittle.tutor.v1";
inline int64 now() { return juce::Time::currentTimeMillis(); }
inline var object() { return var(new juce::DynamicObject()); }

struct View {
    int stage = 0;
    bool ready = false;
    Patch a {}, b {};
    bool operator==(const View&) const = default;
};

struct State {
    View view;
    String id, key, reply, result;
    int64 revision = 0, timestamp = 0, until = 0;
};
struct Request {
    Patch b {};
    String id, key, nonce;
    int stage = 0;
    int64 revision = 0, timestamp = 0;
};

String randomHex(int bytes);
bool digits(const String&, int length);
bool finiteNumber(const var&, double lo, double hi);
bool integer(const var&, int64 lo, int64 hi);
std::optional<var> parse(const String&);
var patchJSON(const Patch&, int stage, bool visibleOnly = false);
std::optional<Patch> readPatch(const var&, int stage, bool partial);
var encode(const State&);
var encode(const Request&);
std::optional<State> decodeState(const var&, const String& id);
std::optional<Request> decodeRequest(const var&);

// No path from a request is ever opened. Only these two filenames are valid.
// The application creates directories and writes state. The CLI has a
// single operation on a pairing: enqueue an idle-only replacement for B.
enum class Item { snapshot, request };
class Mailbox {
public:
    Mailbox() = default;
    ~Mailbox();
    Mailbox(const Mailbox&) = delete;
    Mailbox& operator=(const Mailbox&) = delete;
    bool connect(const String& id, bool create);
    static std::vector<String> available();
    bool hasRequest() const;
    void consume();
    bool send(Item, const var&) const;
    std::optional<var> read(Item) const;
    std::optional<State> state() const;
private:
    int directory = -1;
    String name;
    bool owner = false;
};
} // namespace whittle::bridge
