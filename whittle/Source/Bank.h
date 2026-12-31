#pragma once

// The forty listening lessons and the separate bank of sounds to play. Pure C++20.
//
// SPOILERS: Bank.cpp holds the answers. Reports, logs, tooltips and test output
// should use a lesson's title or number, never its target's values.
#include "Params.h"
#include <span>

namespace whittle {

struct Lesson {
    int stage;            // 1..7. Every difference uses controls open at this stage
    const char *title;    // a mood, never a technique. Safe to show at any time
    const char *prompt;   // what to play and what to listen for. Safe to show at any time
    Patch start, target;  // both already effective at `stage`
    const char *after;    // what this one was about. GIVES IT AWAY: only once solved or revealed
};

const std::array<Lesson, 40>& lessons(); // in stage order

// Zero-based position of a stage's first lesson, and how many it has (5 6 6 6 6 5 6 0).
int firstLesson(int stage);
int lessonCount(int stage);

struct Sound {
    const char *name, *hint, *group; // group is Start, Bass, Keys, Lead, Pad, Pluck or Texture
    int stage;                       // the lowest stage that plays it in full
    Patch patch;
};

// sounds()[0] is the untouched block. None of these is a lesson's target.
std::span<const Sound> sounds();
} // namespace whittle
