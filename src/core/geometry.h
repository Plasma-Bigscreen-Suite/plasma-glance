// Where an overlay goes on a screen of any resolution. Sizes are given at a 1080p reference and
// scaled; every edge keeps an overscan-safe margin unless a request sets its own.
#pragma once

#include "request.h"

#include <QMargins>
#include <QRect>
#include <QSize>

namespace glance {

inline constexpr int kReferenceHeight = 1080;

// How a layer-shell surface is placed: the edges it is anchored to, its margins from them and its
// size. A surface with no anchors is centred by the compositor.
struct Placement {
    Qt::Edges anchors;
    QMargins margins;
    QSize size;

    bool operator==(const Placement &other) const = default;
};

// Factor from the 1080p reference to `screen`.
double referenceScale(const QSize &screen);

// `autoHeight`: the height the content asks for at the 1080p reference, used by aspect "auto".
Placement place(const QSize &screen, const ShowSpec &spec, Presentation presentation, double overscan,
                int autoHeight);

// The rectangle a placement covers on a screen, for platforms where the window places itself.
QRect rectOf(const QSize &screen, const Placement &placement);

} // namespace glance
