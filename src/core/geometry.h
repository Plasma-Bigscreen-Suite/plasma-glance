// Where an overlay goes on a screen of any resolution. Sizes are given at a 1080p reference and
// scaled; every edge keeps an overscan-safe margin unless a request sets its own.
#pragma once

#include "controls.h"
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

// The quick menu (tv-controls) is a side panel on the left edge rather than a card or the whole
// screen: the programme stays visible beside it, and it keeps clear of Plasma Assist, which uses
// the right edge.
bool sidePanel(const Content &content);

// The quick menu's sizes at the 1080p reference.
struct MenuMetrics {
    static constexpr int padding = 28;
    // The title and what plays.
    static constexpr int headerHeight = 96;
    // Why the focused tile is disabled, or why the last action failed: two lines.
    static constexpr int footerHeight = 80;
    static constexpr int spacing = 20;
    static constexpr int tileWidth = 320;
    static constexpr int tileHeight = 96;
    static constexpr int gap = 16;
};

// The quick menu on a screen, in pixels: the panel inside the overscan-safe margin, as tall as the
// safe area, and how many rows of tiles fit in it without scrolling.
struct MenuLayout {
    QRect panel;
    // Factor from the 1080p reference, for the text.
    double scale = 1.0;
    int padding = 0;
    int headerHeight = 0;
    int footerHeight = 0;
    int spacing = 0;
    int tileWidth = 0;
    int tileHeight = 0;
    int gap = 0;
    int columns = kMenuColumns;
    int rowsFit = 0;
};

MenuLayout menuLayout(const QSize &screen, double overscan);

} // namespace glance
