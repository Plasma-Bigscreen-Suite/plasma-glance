#include "transition.h"

namespace glance {

Interruption interruptionOf(const Overlay &overlay) {
    if (!overlay.focused())
        return Interruption::None;
    return overlay.presentation == Presentation::Fullscreen && overlay.spec.pauseMedia
               ? Interruption::Takeover
               : Interruption::Guard;
}

Visible visibleOf(const Engine &engine) {
    const Overlay *active = engine.active();
    if (!active)
        return {};
    return {active->id, active->revision, active->presentation, interruptionOf(*active)};
}

QList<Step> transition(const Visible &from, const Visible &to, bool remapOnFocusChange, bool handOver) {
    if (from == to)
        return {};
    const Interruption have = from.interruption;
    const Interruption need = to.interruption;
    // A guard does not cover a takeover.
    const bool begin =
        need != Interruption::None && (handOver || have == Interruption::None ||
                                       (have == Interruption::Guard && need == Interruption::Takeover));
    const bool end = have != Interruption::None && (need == Interruption::None || begin);

    QList<Step> steps;
    if (begin)
        steps.append(Step::BeginInterruption);
    if (!to.shown()) {
        // From nothing: only an interruption is left of what was asked for.
        if (from.shown())
            steps.append({Step::Unmap, Step::UnloadContent});
    } else if (!from.shown()) {
        steps.append({Step::LoadContent, Step::Configure, Step::Map});
    } else if (from.overlayId != to.overlayId || from.revision != to.revision) {
        steps.append({Step::Unmap, Step::UnloadContent, Step::LoadContent, Step::Configure, Step::Map});
    } else if (from.focused() != to.focused() && remapOnFocusChange) {
        steps.append({Step::Unmap, Step::Configure, Step::Map});
    } else if (from.presentation != to.presentation) {
        steps.append(Step::Configure);
    }
    if (end)
        steps.append(Step::EndInterruption);
    return steps;
}

} // namespace glance
