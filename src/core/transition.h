// What must happen, in which order, to go from what is on screen to what the engine wants
// (contracts, section 5: an interruption begins before a surface takes the keyboard and ends after
// the keyboard was given back). Pure; the presenter executes the steps.
#pragma once

#include "engine.h"

#include <QList>

namespace glance {

// The media interruption a visible overlay holds: none while passive; Takeover (what plays is paused
// and lets go of the sound output) for a fullscreen overlay unless it opted out with
// `pause_media: false`; Guard (records players, pauses nothing) for every other surface that takes
// the keyboard.
enum class Interruption { None, Guard, Takeover };

struct Visible {
    QString overlayId; // empty: nothing
    int revision = 0;
    Presentation presentation = Presentation::Passive;
    Interruption interruption = Interruption::None;

    bool operator==(const Visible &) const = default;
    bool shown() const { return !overlayId.isEmpty(); }
    bool focused() const { return shown() && presentation != Presentation::Passive; }
};

enum class Step { BeginInterruption, LoadContent, Unmap, Configure, Map, UnloadContent, EndInterruption };

// The only place that decides which overlays hold which interruption.
Interruption interruptionOf(const Overlay &overlay);
Visible visibleOf(const Engine &engine);

// The steps from `from` to `to`. BeginInterruption starts the interruption `to` needs;
// EndInterruption ends every interruption that was held before these steps began. A takeover covers a
// guard, unless `handOver`: then `to` gets a guard of its own and the takeover ends.
QList<Step> transition(const Visible &from, const Visible &to, bool remapOnFocusChange,
                       bool handOver = false);

} // namespace glance
