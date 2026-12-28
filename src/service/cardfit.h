// How a page of a card fits its surface: the size of everything on it, and how many lines each text
// may have. It wants the sizes of the sensor and notification views. Where the page does not fit, it
// gets smaller only as far as one line of every text needs, and the texts are cut to the lines left.
// Heights are whole pixels, here and in the views, so both add them up to the same.
#pragma once

#include "card.h"

#include <QList>
#include <QStringList>

namespace glance {

// The sizes on a card 540 wide; all of them scale with the width. Those of text also follow the
// text_scale setting.
namespace cardsize {
inline constexpr double width = 540;
// The largest scale, on a 1080p screen.
inline constexpr double largest = 1.6;
inline constexpr double margin = 28;
inline constexpr double spacing = 12;
// The least length of the bars of a chart, which give way to its numbers.
inline constexpr double barLeast = 2 * margin;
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
// The sentence ErrorState shows in a card that is not ready. It follows the screen and not the width
// of the card.
inline constexpr double sentenceText = 30;
inline constexpr double sentenceLine = 41;
inline constexpr double sentenceMargin = 32;
// A tile of the poster grid: the room inside it, between its picture and its texts, how wide it is, and
// how high its picture is. As tall as it likes, a card has pictures of `pictureWanted`; on a larger
// surface they grow with their tiles, three high for two wide.
inline constexpr double tileInset = 10;
inline constexpr double tileGap = 8;
inline constexpr double tileLeast = 130;
inline constexpr double tileMost = 260;
inline constexpr double pictureLeast = 60;
inline constexpr double pictureWanted = 225;
} // namespace cardsize

// `size` of the sizes above in whole pixels. Down: what fits as a fraction still fits.
int pixels(double size, double unit);

// The room inside a row around its texts, in units (`y` in units of text).
struct RowInset {
    double x = 0;
    double y = 0;
    // Before the texts, for the number of a step.
    double number = 0;
};
RowInset rowInset(CardLayout layout);

// The tiles of a poster grid, in pixels. They are the same on every page of a card.
struct GridFit {
    int columns = 1;
    int tileWidth = 0;
    int tileHeight = 0;
    // 0: no item has a picture.
    int picture = 0;
    // The most lines of a label under a picture, and in a tile without one.
    int labelLines = 1;
    int plainLines = 1;
};

// The columns of a row in a comparison (a label and one cell for each value) and in a chart (a label, a
// bar and a value), in pixels.
struct ColumnFit {
    int label = 0;
    int bar = 0;
    int cell = 0;
    int gap = 0;
    // The size of the text in a comparison.
    int text = 0;
    // What stands beside the bar of every item on the card: its number and the unit, as they fit.
    QStringList numbers;
};

struct CardFit {
    // Pixels for one unit of the sizes above, and for one of text.
    double unit = 1;
    double textUnit = 1;
    int summaryLines = 0;
    // The most lines of any text in a row.
    int rowLines = 1;
    int actionColumns = 1;
    // In pixels: from the top edge to the first row, and from the last row to the bottom edge.
    int header = 0;
    int footer = 0;
    // The whole page with these lines.
    int height = 0;
    // For poster_grid.
    GridFit grid;
    // For comparison and chart.
    ColumnFit columns;
    // Whether the footer has a line for the page or a sentence.
    bool statusLine = false;
    // What a comparison and a chart write in their columns, broken into lines and shortened so that it
    // fits: the heads, and for every item on the page its label and its values, or its number with the unit.
    QStringList heads;
    QList<QStringList> cells;
};

struct CardRoom {
    // The surface in pixels; an infinite height gives the height the page wants.
    double width = 0;
    double height = 0;
    // From the 1080p reference to the screen.
    double scale = 1;
    double textScale = 1;
    // The remote can choose something here, so there may be a sentence to show about that.
    bool selectable = false;
};

// `items`: the indexes of the items on the page.
CardFit fitCard(const Card &card, const QList<int> &items, const CardRoom &room);

// How many lines `text` takes at `pixelSize` in `width` pixels.
int linesOf(const QString &text, int pixelSize, double width);

} // namespace glance
