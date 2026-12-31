#include "Bridge.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace whittle::bridge {
namespace {
constexpr auto snapshot = "state.json";
constexpr auto request = "request.json";
const char* pathFor(Item kind) { return kind == Item::snapshot ? snapshot : request; }

bool privateDirectory(int fd) {
    struct stat s {};
    return fd >= 0 && fstat(fd, &s) == 0 && S_ISDIR(s.st_mode)
        && s.st_uid == geteuid() && (s.st_mode & 0077) == 0;
}

int openDirectory(int parent, const char* name, bool make) {
    if (make && mkdirat(parent, name, 0700) && errno != EEXIST) return -1;
    const auto fd = openat(parent, name, O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
    if (privateDirectory(fd)) return fd;
    if (fd >= 0) close(fd);
    return -1;
}

int root(bool create) {
    // Keep an isolated test instrument and the CLI it launches out of the
    // musician's live session list, as well as out of their progress file.
    const auto profile = juce::SystemStats::getEnvironmentVariable("WHITTLE_DATA_DIR", {});
    const auto caches = juce::File::isAbsolutePath(profile) ? profile
        : juce::File::getSpecialLocation(juce::File::userHomeDirectory)
              .getChildFile("Library/Caches").getFullPathName();
    const int base = open(caches.toRawUTF8(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
    if (base < 0) return -1;
    const auto fd = openDirectory(base, "music.willworth.whittle.tutor", create);
    close(base);
    return fd;
}

bool checkedWrite(int fd, const char* text, size_t remaining) {
    while (remaining > 0) {
        const auto n = write(fd, text, remaining);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        text += n;
        remaining -= static_cast<size_t>(n);
    }
    return true;
}

bool header(const var& value) {
    return value.isObject() && value["format"] == version
        && digits(value["instance"].toString(), 12) && digits(value["key"].toString(), 32)
        && integer(value["revision"], 1, 9007199254740991LL)
        && integer(value["stage"], 1, 7) && integer(value["at"], 1, 9007199254740991LL);
}
var base(const String& id, const String& key, int stage, int64 revision, int64 time) {
    auto o = object();
    o.getDynamicObject()->setProperty("format", version);
    o.getDynamicObject()->setProperty("instance", id);
    o.getDynamicObject()->setProperty("key", key);
    o.getDynamicObject()->setProperty("stage", stage);
    o.getDynamicObject()->setProperty("revision", revision);
    o.getDynamicObject()->setProperty("at", time);
    return o;
}
} // namespace

String randomHex(int bytes) {
    String out;
    for (int i = 0; i < bytes; ++i) {
        const unsigned byte = arc4random_uniform(256);
        out += String::toHexString(static_cast<int>(byte)).paddedLeft('0', 2);
    }
    return out;
}
bool digits(const String& text, int length) {
    return text.length() == length && text.containsOnly("0123456789abcdef");
}
bool finiteNumber(const var& v, double lo, double hi) {
    if (!(v.isDouble() || v.isInt64() || v.isInt())) return false;
    const auto x = static_cast<double>(v);
    return std::isfinite(x) && x >= lo && x <= hi;
}
bool integer(const var& v, int64 lo, int64 hi) {
    return (v.isInt64() || v.isInt()) && static_cast<int64>(v) >= lo && static_cast<int64>(v) <= hi;
}

std::optional<var> parse(const String& text) {
    // Limit nesting before the general JSON parser walks a supplied document.
    if (text.isEmpty() || text.getNumBytesAsUTF8() > maxBytes) return {};
    bool quote = false, escaped = false, done = false;
    int depth = 0;
    for (auto c : text) {
        if (quote) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') quote = false;
            continue;
        }
        if (juce::CharacterFunctions::isWhitespace(c)) continue;
        if (done || (depth == 0 && c != '{')) return {};
        if (c == '"') quote = true;
        else if (c == '{' || c == '[') {
            if (++depth > 8) return {};
        } else if (c == '}' || c == ']') {
            if (--depth < 0) return {};
            done = depth == 0;
        }
    }
    if (!done || quote) return {};
    var value;
    if (juce::JSON::parse(text, value).failed() || !value.isObject()) return {};
    return value;
}

var patchJSON(const Patch& p, int stage, bool visibleOnly) {
    auto values = object();
    for (size_t i = 0; i < paramCount; ++i)
        if (!visibleOnly || (specs[i].stage <= stage && i != output))
            values.getDynamicObject()->setProperty(specs[i].id, static_cast<double>(p[i]));
    return values;
}

std::optional<Patch> readPatch(const var& values, int stage, bool partial) {
    if (!values.isObject() || stage < 1 || stage > 8) return {};
    auto p = defaults();
    const auto& props = values.getDynamicObject()->getProperties();
    if (props.size() == 0 || (!partial && props.size() != static_cast<int>(paramCount))) return {};
    for (int i = 0; i < props.size(); ++i) {
        const auto id = props.getName(i).toString();
        const auto it = std::find_if(specs.begin(), specs.end(), [&](const auto& spec) { return id == spec.id; });
        if (it == specs.end()) return {};
        const auto j = static_cast<size_t>(it - specs.begin());
        const auto& value = props.getValueAt(i);
        const auto tol = std::max(1.0e-6, std::abs(static_cast<double>(it->hi)) * 1.0e-7);
        if (!finiteNumber(value, it->lo - tol, it->hi + tol)) return {};
        const auto x = static_cast<float>(value);
        const auto q = snap(j, x);
        if (x > highest(j, stage) + tol || (partial && !isOpen(j, stage))) return {};
        // A hand-written file may request 700 Hz. Snap it to a reachable dial
        // position. Private engine snapshots already contain snapped values.
        if ((!partial || isWhole(j)) && std::abs(static_cast<double>(q - x)) > tol * 4.0) return {};
        p[j] = q;
    }
    // A caller cannot smuggle an unreachable route or a hidden control into B.
    const auto masked = effective(p, stage);
    for (size_t i = 0; i < paramCount; ++i)
        if (std::abs(masked[i] - p[i]) > 1.e-5f) return {};
    return masked;
}

var encode(const State& state) {
    auto o = base(state.id, state.key, state.view.stage, state.revision, state.timestamp);
    auto& d = *o.getDynamicObject();
    d.setProperty("until", state.until);
    d.setProperty("ready", state.view.ready);
    d.setProperty("a", patchJSON(state.view.a, state.view.stage));
    d.setProperty("b", patchJSON(state.view.b, state.view.stage));
    d.setProperty("reply", state.reply);
    d.setProperty("result", state.result);
    return o;
}
var encode(const Request& r) {
    auto o = base(r.id, r.key, r.stage, r.revision, r.timestamp);
    auto& d = *o.getDynamicObject();
    d.setProperty("nonce", r.nonce);
    d.setProperty("op", "load-b");
    d.setProperty("b", patchJSON(r.b, r.stage));
    return o;
}
std::optional<State> decodeState(const var& o, const String& id) {
    if (!header(o) || o["instance"].toString() != id || !o["ready"].isBool()
        || !integer(o["until"], 1, 9007199254740991LL)) return {};
    const auto t = now();
    const auto at = static_cast<int64>(o["at"]), until = static_cast<int64>(o["until"]);
    if (at < t - freshMs || at > t + 1000 || until <= t || until > t + lifetimeMs + 1000) return {};
    const auto stage = static_cast<int>(o["stage"]);
    const auto a = readPatch(o["a"], stage, false), b = readPatch(o["b"], stage, false);
    if (!a || !b) return {};
    return State {{stage, static_cast<bool>(o["ready"]), *a, *b}, id, o["key"].toString(),
                  o["reply"].toString(), o["result"].toString(), static_cast<int64>(o["revision"]), at, until};
}
std::optional<Request> decodeRequest(const var& o) {
    if (!header(o) || o["op"].toString() != "load-b" || !digits(o["nonce"].toString(), 16)) return {};
    const auto stage = static_cast<int>(o["stage"]);
    const auto b = readPatch(o["b"], stage, false);
    if (!b || !juce::exactlyEqual((*b)[output], defaults()[output])) return {};
    return Request {*b, o["instance"].toString(), o["key"].toString(), o["nonce"].toString(),
                    stage, static_cast<int64>(o["revision"]), static_cast<int64>(o["at"])};
}

bool Mailbox::connect(const String& id, bool create) {
    if (directory >= 0 || !digits(id, 12)) return false;
    const auto parent = root(create);
    if (parent < 0) return false;
    if (create && mkdirat(parent, id.toRawUTF8(), 0700) != 0) { close(parent); return false; }
    directory = openDirectory(parent, id.toRawUTF8(), false);
    close(parent);
    if (directory < 0) return false;
    owner = create;
    name = id;
    return true;
}
Mailbox::~Mailbox() {
    if (directory < 0) return;
    if (owner) {
        unlinkat(directory, request, 0);
        unlinkat(directory, snapshot, 0);
        const auto parent = root(false);
        if (parent >= 0) {
            unlinkat(parent, name.toRawUTF8(), AT_REMOVEDIR);
            close(parent);
        }
    }
    close(directory);
}

std::vector<String> Mailbox::available() {
    std::vector<String> ids;
    const auto fd = root(false);
    if (fd < 0) return ids;
    if (auto* dir = fdopendir(fd)) {
        while (const auto* entry = readdir(dir)) {
            const auto id = String::fromUTF8(entry->d_name);
            if (digits(id, 12)) ids.push_back(id);
        }
        closedir(dir);
    } else close(fd);
    std::sort(ids.begin(), ids.end());
    return ids;
}

bool Mailbox::hasRequest() const {
    struct stat s {};
    return directory >= 0 && fstatat(directory, request, &s, AT_SYMLINK_NOFOLLOW) == 0;
}
void Mailbox::consume() {
    if (owner) unlinkat(directory, request, 0);
}
bool Mailbox::send(Item kind, const var& value) const {
    if (directory < 0 || (kind == Item::snapshot) != owner) return false;
    const auto text = juce::JSON::toString(value, true, 16);
    const auto length = text.getNumBytesAsUTF8();
    if (length == 0 || length > maxBytes) return false;
    const auto temp = "." + randomHex(12);
    const int fd = openat(directory, temp.toRawUTF8(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    const bool wrote = checkedWrite(fd, text.toRawUTF8(), length);
    const bool closed = close(fd) == 0;
    const char* n = temp.toRawUTF8();
    bool published = false;
    if (wrote && closed) {
        if (kind == Item::snapshot) published = renameat(directory, n, directory, snapshot) == 0;
        else published = linkat(directory, n, directory, request, 0) == 0; // never overwrite another command
    }
    if (!published || kind == Item::request) unlinkat(directory, n, 0);
    return published;
}

std::optional<var> Mailbox::read(Item kind) const {
    if (directory < 0) return {};
    const auto fd = openat(directory, pathFor(kind), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return {};
    struct stat s {};
    char buf[maxBytes + 1];
    size_t pos = 0;
    if (fstat(fd, &s) == 0 && S_ISREG(s.st_mode) && s.st_uid == geteuid() && (s.st_mode & 0077) == 0
        && s.st_size > 0 && static_cast<uint64_t>(s.st_size) <= maxBytes) {
        const auto count = static_cast<size_t>(s.st_size);
        while (pos < count) {
            const auto n = ::read(fd, buf + pos, count - pos);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            pos += static_cast<size_t>(n);
        }
        if (pos != count) pos = 0;
    }
    close(fd);
    if (pos == 0 || std::memchr(buf, 0, pos) || !juce::CharPointer_UTF8::isValidString(buf, static_cast<int>(pos))) return {};
    buf[pos] = 0;
    return parse(String::fromUTF8(buf, static_cast<int>(pos)));
}
std::optional<State> Mailbox::state() const {
    const auto o = read(Item::snapshot);
    if (o) return decodeState(*o, name);
    return {};
}
} // namespace whittle::bridge
