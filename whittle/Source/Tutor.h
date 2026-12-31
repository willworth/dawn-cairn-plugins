#pragma once

#include <juce_core/juce_core.h>
#include <memory>

namespace whittle {
class Plugin;

// An editor owns one opt-in pairing. Destruction closes the exchange even when a
// second instrument in the same process is still open. No audio-thread entry.
class Tutor final {
public:
    Tutor();
    ~Tutor();
    bool setEnabled(bool);
    bool isEnabled() const;
    juce::String status() const;
    void tick(Plugin&);

private:
    struct Session;
    std::unique_ptr<Session> session;
    juce::String message;
};
} // namespace whittle
