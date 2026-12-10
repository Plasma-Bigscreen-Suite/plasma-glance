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

// A camera's name is a strip of this height at the 1080p reference below its picture, so it never
// covers any of the picture.
inline constexpr int kCameraTitleHeight = 48;
// A camera's picture is never shown at more than this many times its own size in a card.
inline constexpr double kMaxPictureUpscale = 2.0;

// Whether the card of `spec` takes the shape of its camera's picture: a single camera with aspect
// "auto" (the default for cameras). Fullscreen always shows the whole picture, with bars.
bool followsPicture(const ShowSpec &spec);

// The size a video frame is seen at: its viewport (the whole frame when the viewport is empty),
// turned by its rotation in degrees.
QSize displaySize(const QSize &frame, const QRect &viewport, int rotation);

// The height of the strip under a fitted camera's picture that holds its name: 0 without a name,
// and in fullscreen (where the name lies over the picture's bars).
int cameraTitleHeight(const QSize &screen, bool titled, Presentation presentation);

// The camera picture's box in a card: the area of a 16:9 card `width` wide, in the picture's own
// shape (16:9 while `picture` is not known yet), at most kMaxPictureUpscale times the picture and
// inside `room`. Never cropped, never stretched: the box has the picture's aspect ratio.
QSize pictureBox(int width, const QSize &picture, const QSize &room);

// `autoHeight`: the height the content asks for at the 1080p reference, used by aspect "auto".
// `picture`: the size a camera's picture is seen at (displaySize), invalid until it is known.
Placement place(const QSize &screen, const ShowSpec &spec, Presentation presentation, double overscan,
                int autoHeight, const QSize &picture = QSize());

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
