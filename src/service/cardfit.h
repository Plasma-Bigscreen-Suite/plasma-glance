// How a page of a card fits its surface: the size of everything on it, and how many lines each text
// may have. It wants the sizes of the sensor and notification views. Where the page does not fit, it
// gets smaller only as far as one line of every text needs, and the texts are cut to the lines left.
#pragma once

#include "card.h"

#include <QList>

namespace glance {

// The sizes on a card 540 wide; all of them scale with the width. Those of text also follow the
// text_scale setting.
namespace cardsize {
inline constexpr double width = 540;
// The largest scale, on a 1080p screen.
inline constexpr double largest = 1.6;
inline constexpr double margin = 28;
inline constexpr double spacing = 12;
inline constexpr double titleText = 32;
// The title above paragraphs, as in a notification.
inline constexpr double titleTextLarge = 34;
inline constexpr double titleLine = 46;
inline constexpr double text = 26;
inline constexpr double textLine = 36;
inline constexpr double smallText = 24;
inline constexpr double smallLine = 33;
inline constexpr double action = 56;
// From this width on, all buttons are side by side.
inline constexpr double wide = 900;
inline constexpr int summaryLines = 3;
} // namespace cardsize

// The room inside a row around its texts, in units (`y` in units of text).
struct RowInset {
    double x = 0;
    double y = 0;
    // Before the texts, for the number of a step.
    double number = 0;
};
RowInset rowInset(CardLayout layout);

struct CardFit {
    // Pixels for one unit of the sizes above, and for one of text.
    double unit = 1;
    double textUnit = 1;
    int summaryLines = 0;
    // The most lines of any text in a row.
    int rowLines = 1;
    int actionColumns = 1;
    // In pixels: from the top edge to the first row, and from the last row to the bottom edge.
    double header = 0;
    double footer = 0;
    // The whole page with these lines.
    double height = 0;
};

// `items`: the indexes of the items on the page. `width`, `height`: the surface in pixels; an
// infinite height gives the height the page wants. `scale`: from the 1080p reference to the screen.
CardFit fitCard(const Card &card, const QList<int> &items, double width, double height, double scale,
                double textScale);

// How many lines `text` takes at `pixelSize` in `width` pixels.
int linesOf(const QString &text, int pixelSize, double width);

} // namespace glance
