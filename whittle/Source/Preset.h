#pragma once

// The plug-in, standalone and offline tools agree on legacy IDs, bounds,
// and the human-readable preset format. This file is never used in processBlock.
#include "Params.h"
#include <juce_core/juce_core.h>
#include <locale>
#include <optional>
#include <sstream>

namespace whittle {
struct StoredSound {
    Patch patch = defaults();
    int stage = stageCount;
    juce::String title;
};
inline std::optional<StoredSound> readPreset(const juce::XmlElement& xml) {
    // getIntAttribute accepts a numeric prefix. A damaged stage such as
    // "2.5" would otherwise silently put a different plate over the sound.
    const auto number = [&](const char* name, int fallback) {
        const auto text = xml.getStringAttribute(name,juce::String(fallback)).trim();
        return text.isNotEmpty() && text.length() <= 9 && text.containsOnly("0123456789")
            ? text.getIntValue() : 0;
    };
    if (!xml.hasTagName("Whittle") || number("version",0) < 1) return {};
    StoredSound out;
    out.stage = number("stage",stageCount);
    if (out.stage < 1 || out.stage > stageCount) return {};
    out.title = xml.getStringAttribute("name").substring(0,120);
    std::array<bool,paramCount> seen {};
    bool known = false;
    for (auto* e : xml.getChildWithTagNameIterator("Control")) {
        const int id = find(e->getStringAttribute("id").toStdString());
        if (id < 0) continue;  // A later version may have introduced this control.
        const auto i = static_cast<size_t>(id);
        if (seen[i]) return {};
        known = seen[i] = true;
        const auto text = e->getStringAttribute("value").trim().toStdString();
        if (text.empty() || text.size()>64) return {};
        double v = 0;
        // The floating point overload of from_chars requires macOS 26.
        std::istringstream input(text);
        input.imbue(std::locale::classic());
        if (!(input >> v) || !input.eof() || !std::isfinite(v)) return {};
        const auto& s = specs[i];
        const double slack = 1.e-6 * std::max(1.,static_cast<double>(s.hi)-s.lo);
        if (v < s.lo-slack || v > s.hi+slack || (isWhole(i) && std::abs(v-std::round(v))>1.e-6)) return {};
        out.patch[i] = snap(i,static_cast<float>(v));
    }
    if (!known) return {};
    return out;
}
} // namespace whittle
