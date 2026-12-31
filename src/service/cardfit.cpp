#include "cardfit.h"

#include <QFont>
#include <QFontMetricsF>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace glance {

namespace {

bool hasRef(const Card &card) {
    return !card.actions.isEmpty() || std::any_of(card.items.cbegin(), card.items.cend(),
                                                  [](const CardItem &item) { return !item.ref.isEmpty(); });
}

QFont fontOf(int pixelSize, bool bold = false) {
    QFont font;
    font.setPixelSize(qMax(1, pixelSize));
    font.setBold(bold);
    return font;
}

// Pixels a text takes on one line.
int widthOf(const QString &text, int pixelSize, bool bold) {
    return static_cast<int>(std::ceil(QFontMetricsF(fontOf(pixelSize, bold)).horizontalAdvance(text))) + 1;
}

QString ellipsis() {
    return QStringLiteral("\u2026");
}

// Lays `text` out as a Text does, which measures by the design of the font and not by its pixels.
void prepare(QTextLayout *layout, QTextOption::WrapMode mode) {
    QTextOption option;
    option.setWrapMode(mode);
    option.setUseDesignMetrics(true);
    layout->setTextOption(option);
}

double drawnWidth(const QString &text, int pixelSize) {
    QTextLayout layout(text, fontOf(pixelSize));
    prepare(&layout, QTextOption::NoWrap);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    line.setLineWidth(1e6); // more than any card has
    layout.endLayout();
    return line.naturalTextWidth();
}

// As much of `text`, which is too long for one line, as fits before an ellipsis: whole words, or a part
// of the first one when that has no room by itself.
QString cutLine(const QString &text, int pixelSize, double width) {
    QString kept;
    for (const auto part : {QTextBoundaryFinder::Line, QTextBoundaryFinder::Grapheme}) {
        QTextBoundaryFinder ends(part, text);
        for (qsizetype end = ends.toNextBoundary(); end > 0; end = ends.toNextBoundary()) {
            // A line may end after the hyphen in "Sci-fi", but the word does not.
            if (part == QTextBoundaryFinder::Line && end < text.size() && text.at(end - 1).isPunct())
                continue;
            const QString start = text.left(end).trimmed() + ellipsis();
            if (drawnWidth(start, pixelSize) > width)
                break;
            kept = start;
        }
        if (!kept.isEmpty())
            break;
    }
    return kept.isEmpty() ? ellipsis() : kept;
}

// `text` in lines of whole words, at most `most` of them.
QStringList wordLines(const QString &text, int pixelSize, double width,
                      int most = std::numeric_limits<int>::max()) {
    QTextLayout layout(text, fontOf(pixelSize));
    prepare(&layout, QTextOption::WordWrap);
    QStringList lines;
    layout.beginLayout();
    while (lines.size() < most) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(qMax(1.0, width));
        const bool cut = lines.size() + 1 == most && line.textStart() + line.textLength() < text.size();
        const QString part = text.mid(line.textStart(), cut ? -1 : line.textLength()).trimmed();
        lines.append(cut || line.naturalTextWidth() > width ? cutLine(part, pixelSize, width) : part);
    }
    layout.endLayout();
    return lines;
}

// The widest word; with `cut` also with an ellipsis after it, which a text of several words may get.
int widestWord(const QString &text, int pixelSize, bool cut) {
    int widest = 1;
    const QStringList words = text.split(QLatin1Char(' '));
    for (const QString &word : words)
        widest = qMax(widest, widthOf(cut && words.size() > 1 ? word + ellipsis() : word, pixelSize, false));
    return widest;
}

// `cut`: some texts get an ellipsis.
ColumnFit fitComparison(const Card &card, double inner, int size, int gap, bool cut) {
    // The labels as wide as they are, but not much wider than the values, which get the rest.
    constexpr double wider = 1.4;
    // The text gets smaller only so far.
    constexpr double least = 0.75;
    ColumnFit fit;
    fit.gap = gap;
    const auto count = static_cast<int>(card.columns.size());
    const int most = qMax(1, static_cast<int>((inner - count * gap) / (count + wider) * wider));
    int word = 1;
    int labelWord = 1;
    for (const QString &head : card.columns)
        word = qMax(word, widestWord(head, size, cut));
    for (const CardItem &item : card.items) {
        labelWord = qMax(labelWord, widestWord(item.label, size, cut));
        for (const QString &value : item.values)
            word = qMax(word, widestWord(value, size, cut));
    }
    const auto share = [&](int pixelSize) {
        int label = 1;
        for (const CardItem &item : card.items)
            label = qMax(label, widthOf(item.label, pixelSize, false));
        fit.label = qMin(label, most);
        fit.cell = qMax(1, static_cast<int>((inner - fit.label) / count) - gap);
    };
    share(size);
    // Somewhat smaller before a word is cut.
    const double fits = qMin(double(fit.cell) / word, double(fit.label) / labelWord);
    fit.text = qMax(1, static_cast<int>(size * qBound(least, fits, 1.0)));
    // Then the labels give what they do not need at that size.
    if (fits < least)
        share(fit.text);
    return fit;
}

// The columns of a chart, where a number written as a power of ten has at most `digits` digits.
ColumnFit fitChart(const Card &card, double inner, int size, int gap, int barLeast, int digits) {
    ColumnFit fit;
    fit.gap = gap;
    const QFontMetricsF metrics(fontOf(size, true));
    const auto width = [&metrics](const QString &text) {
        return static_cast<int>(std::ceil(metrics.horizontalAdvance(text))) + 1;
    };
    const auto narrowest = [&width](const QStringList &forms, const QString &after) {
        int least = std::numeric_limits<int>::max();
        for (const QString &form : forms)
            least = qMin(least, width(form + after));
        return least;
    };
    // After a number stands its unit, or an ellipsis for all of it: a part could be another unit.
    const QString unit = card.unit.isEmpty() ? QString() : QLatin1Char(' ') + card.unit;
    const QString noUnit = card.unit.isEmpty() ? QString() : QLatin1Char(' ') + ellipsis();
    // Both as wide as their texts, within reason; the bars get the rest.
    for (const CardItem &item : card.items) {
        fit.label = qMax(fit.label, widthOf(item.label, size, false));
        fit.cell = qMax(fit.cell, width(chartForms(item.number, digits).first() + unit));
    }
    fit.label = qMin(fit.label, static_cast<int>(0.34 * inner));
    fit.cell = qMin(fit.cell, static_cast<int>(0.36 * inner));
    // The bars give way, all of them alike, for three digits and the unit. Where they cannot, there are as
    // many digits as fit beside the shortest bars, and last no unit. The digits there are have room in any
    // case.
    const int most = static_cast<int>(inner) - fit.label - 2 * gap - barLeast;
    const auto longest = [&width, most](const QStringList &all, const QString &after) {
        const auto found = std::find_if(all.cbegin(), all.cend(),
                                        [&](const QString &form) { return width(form + after) <= most; });
        return found != all.cend() ? width(*found + after) : std::numeric_limits<int>::max();
    };
    QList<QStringList> forms;
    for (const CardItem &item : card.items) {
        forms.append(chartForms(item.number, digits));
        const QStringList three = chartForms(item.number, digits, 3);
        int least = 0;
        for (const int wanted :
             {narrowest(three, unit), longest(forms.last(), unit), narrowest(three, noUnit),
              longest(forms.last(), noUnit), narrowest(forms.last(), noUnit)}) {
            least = wanted;
            if (least <= most)
                break;
        }
        fit.cell = qMax(fit.cell, least);
    }
    fit.bar = qMax(1, static_cast<int>(inner) - fit.label - fit.cell - 2 * gap);
    // The longest form that fits with the unit; when there is none, the longest without.
    for (const QStringList &all : std::as_const(forms)) {
        const auto fits = [&](const QString &after) {
            return std::find_if(all.cbegin(), all.cend(),
                                [&](const QString &form) { return width(form + after) <= fit.cell; });
        };
        const auto whole = fits(unit);
        fit.numbers.append(whole != all.cend() ? *whole + unit : *fits(noUnit) + noUnit);
    }
    return fit;
}

// How many pairs of different numbers look the same.
int alike(const Card &card, const QStringList &numbers) {
    int pairs = 0;
    for (qsizetype i = 0; i < numbers.size(); ++i) {
        for (qsizetype j = 0; j < i; ++j)
            pairs += numbers.at(i) == numbers.at(j) && card.items.at(i).number != card.items.at(j).number;
    }
    return pairs;
}

ColumnFit fitChart(const Card &card, double inner, int size, int gap, int barLeast) {
    constexpr int usual = 4;
    constexpr int most = 9;
    ColumnFit best = fitChart(card, inner, size, gap, barLeast, usual);
    // More digits only where they tell numbers apart.
    int pairs = alike(card, best.numbers);
    for (int digits = usual + 1; pairs > 0 && digits <= most; ++digits) {
        const ColumnFit fit = fitChart(card, inner, size, gap, barLeast, digits);
        const int left = alike(card, fit.numbers);
        if (left < pairs) {
            best = fit;
            pairs = left;
        }
    }
    return best;
}

ColumnFit fitColumns(const Card &card, const CardRoom &room, double unit, bool cut = false) {
    const double inner = room.width - 2 * (cardsize::margin + rowInset(card.layout).x) * unit;
    const int gap = pixels(cardsize::spacing, unit);
    const double textUnit = unit * room.textScale;
    if (card.layout == CardLayout::Comparison)
        return fitComparison(card, inner, qRound(cardsize::smallText * textUnit), gap, cut);
    if (card.layout == CardLayout::Chart)
        return fitChart(card, inner, qRound(cardsize::text * textUnit), gap,
                        pixels(cardsize::barLeast, unit));
    return {};
}

// A page at one scale, with the lines its texts would like. Heights are in pixels.
class Page {
public:
    Page(const Card &card, const QList<int> &items, const CardRoom &room, double unit)
        : m_card(&card), m_unit(unit), m_textUnit(unit * room.textScale),
          m_statusLine(CardCursor::pages(card) > 1 || (room.selectable && hasRef(card))) {
        const double inner = room.width - 2 * cardsize::margin * unit;
        if (card.state == CardState::Ready && !card.summary.isEmpty())
            m_summary = qMin(cardsize::summaryLines, lines(card.summary, cardsize::text, inner));
        const RowInset inset = rowInset(card.layout);
        const double text = inner - (2 * inset.x + inset.number) * unit;
        const ColumnFit columns = fitColumns(card, room, unit);
        const auto across = [&](const QString &label, const QStringList &values) {
            qsizetype most = wordLines(label, columns.text, columns.label).size();
            for (const QString &value : values)
                most = qMax(most, wordLines(value, columns.text, columns.cell).size());
            return static_cast<int>(most);
        };
        if (card.layout == CardLayout::Comparison && !items.isEmpty())
            m_rows.append({0, across(QString(), card.columns)});
        for (const int index : items) {
            const CardItem &item = card.items.at(index);
            if (card.layout == CardLayout::Comparison) {
                m_rows.append({0, across(item.label, item.values)});
                continue;
            }
            // A label beside its value is cut to one line.
            const bool paired = card.layout == CardLayout::KeyValue || card.layout == CardLayout::Chart;
            m_rows.append({paired ? 1 : lines(item.label, cardsize::text, text),
                           item.detail.isEmpty() ? 0 : lines(item.detail, cardsize::smallText, text)});
        }
        const int actions = static_cast<int>(card.actions.size());
        m_columns = room.width / unit >= cardsize::wide ? qMax(1, actions) : qBound(1, actions, 2);
    }

    int header() const {
        int height = plain(cardsize::margin) + text(cardsize::titleLine) + plain(cardsize::spacing);
        if (m_summary > 0)
            height += plain(cardsize::spacing) + m_summary * text(cardsize::textLine);
        return height;
    }

    // With at most `most` lines in every text.
    int rows(int most) const {
        // In place of rows a card that is not ready has a sentence, of one line at least.
        if (m_rows.isEmpty())
            return m_card->state == CardState::Ready ? 0 : text(cardsize::textLine);
        int height = static_cast<int>(m_rows.size() - 1) * plain(cardsize::spacing);
        for (const Lines &row : m_rows)
            height += 2 * text(rowInset(m_card->layout).y) +
                      qMin(row.label, most) * text(cardsize::textLine) +
                      qMin(row.detail, most) * text(cardsize::smallLine);
        return height;
    }

    int footer() const {
        int height = plain(cardsize::margin);
        if (!m_card->actions.isEmpty()) {
            const int rows = (static_cast<int>(m_card->actions.size()) + m_columns - 1) / m_columns;
            height += rows * (plain(cardsize::spacing) + text(cardsize::action));
        }
        if (m_statusLine)
            height += plain(cardsize::spacing) + text(cardsize::smallLine);
        return height;
    }

    int height(int most) const { return header() + rows(most) + footer(); }

    int mostLines() const {
        int most = 1;
        for (const Lines &row : m_rows)
            most = std::max({most, row.label, row.detail});
        return most;
    }

    int summary() const { return m_summary; }
    int columns() const { return m_columns; }
    bool statusLine() const { return m_statusLine; }

private:
    struct Lines {
        int label;
        int detail;
    };

    int plain(double size) const { return pixels(size, m_unit); }
    int text(double size) const { return pixels(size, m_textUnit); }
    int lines(const QString &text, double size, double width) const {
        return linesOf(text, qRound(size * m_textUnit), width);
    }

    const Card *m_card;
    double m_unit;
    double m_textUnit;
    int m_summary = 0;
    int m_columns = 1;
    bool m_statusLine;
    QList<Lines> m_rows;
};

// The tiles between the header and the footer, `body` pixels high; nothing when they do not fit.
std::optional<GridFit> fitGrid(const Card &card, const CardRoom &room, double body, double unit) {
    const double textUnit = unit * room.textScale;
    const int gap = pixels(cardsize::spacing, unit);
    const int inset = pixels(cardsize::tileInset, unit);
    const int inner = static_cast<int>(room.width) - 2 * pixels(cardsize::margin, unit);
    const int line = pixels(cardsize::smallLine, textUnit);
    const auto any = [&card](auto has) { return std::any_of(card.items.cbegin(), card.items.cend(), has); };
    const bool pictured = any([](const CardItem &item) { return !item.image.isEmpty(); });
    const int detail = any([](const CardItem &item) { return !item.detail.isEmpty(); }) ? line : 0;
    // The fullest page.
    const int count = qMin(card.pageSize, static_cast<int>(card.items.size()));
    const int most =
        qBound(1, (inner + gap) / qMax(1, pixels(cardsize::tileLeast, unit) + gap), qMax(1, count));
    const auto rowsOf = [count](int columns) { return qMax(1, (count + columns - 1) / columns); };

    const auto tiles = [&](int columns, int labelLines) -> std::optional<GridFit> {
        GridFit grid;
        grid.columns = columns;
        grid.tileWidth = qMin((inner - (columns - 1) * gap) / columns, pixels(cardsize::tileMost, unit));
        const int width = grid.tileWidth - 2 * inset;
        int wanted = 1;
        for (const CardItem &item : card.items)
            wanted = qMax(wanted, linesOf(item.label, qRound(cardsize::smallText * textUnit), width));
        grid.labelLines = qMin(labelLines, wanted);
        grid.tileHeight = 2 * inset + grid.labelLines * line + detail;
        if (pictured) {
            grid.tileHeight += pixels(cardsize::tileGap, unit);
            grid.picture = width * 3 / 2;
        }
        if (std::isinf(body)) {
            grid.picture = qMin(grid.picture, pixels(cardsize::pictureWanted, unit));
        } else {
            const int rows = rowsOf(columns);
            const int left = static_cast<int>(std::floor((body - (rows - 1) * gap) / rows)) - grid.tileHeight;
            if (left < (pictured ? pixels(cardsize::pictureLeast, unit) : 0))
                return std::nullopt;
            grid.picture = qMin(grid.picture, left);
        }
        grid.tileHeight += grid.picture;
        grid.plainLines = line > 0 ? qMax(1, (grid.tileHeight - 2 * inset - detail) / line) : 1;
        return grid;
    };

    // As few rows as there can be, in even ones.
    const int even = (count + rowsOf(most) - 1) / rowsOf(most);
    const bool choice = pictured && !std::isinf(body);
    for (int labelLines = pictured ? 2 : 3; labelLines > 0; --labelLines) {
        std::optional<GridFit> best;
        // The columns that give the largest pictures.
        for (int columns = choice ? 1 : even; columns <= (choice ? most : even); ++columns) {
            const auto grid = tiles(columns, labelLines);
            if (grid && (!best || grid->picture > best->picture))
                best = grid;
        }
        if (best)
            return best;
    }
    return std::nullopt;
}

// Writes the columns of the items on the page.
void writeColumns(const Card &card, const QList<int> &items, CardFit *fit) {
    const ColumnFit &columns = fit->columns;
    const auto lines = [&](const QString &text, int width) {
        return wordLines(text, columns.text, width, fit->rowLines).join(QLatin1Char('\n'));
    };
    for (const QString &head : card.columns)
        fit->heads.append(lines(head, columns.cell));
    for (const int index : items) {
        const CardItem &item = card.items.at(index);
        if (card.layout == CardLayout::Comparison) {
            QStringList row{lines(item.label, columns.label)};
            for (const QString &value : item.values)
                row.append(lines(value, columns.cell));
            fit->cells.append(row);
        } else if (card.layout == CardLayout::Chart) {
            fit->cells.append({columns.numbers.at(index)});
        }
    }
}

int gridHeight(const Card &card, const GridFit &grid, int gap) {
    const int count = qMin(card.pageSize, static_cast<int>(card.items.size()));
    const int rows = (count + grid.columns - 1) / grid.columns;
    return rows * grid.tileHeight + (rows - 1) * gap;
}

} // namespace

int pixels(double size, double unit) {
    return static_cast<int>(size * unit);
}

RowInset rowInset(CardLayout layout) {
    switch (layout) {
    case CardLayout::KeyValue:
    case CardLayout::Chart:
        return {0, 4, 0}; // 44 high in all, as in SensorView
    case CardLayout::List:
        return {20, 10, 0};
    case CardLayout::Steps:
        return {0, 0, 48};
    case CardLayout::Comparison:
        return {14, 6, 0};
    default:
        return {};
    }
}

int linesOf(const QString &text, int pixelSize, double width) {
    QTextLayout layout(text, fontOf(pixelSize));
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine())
        line.setLineWidth(qMax(1.0, width));
    layout.endLayout();
    return layout.lineCount();
}

CardFit fitCard(const Card &card, const QList<int> &items, const CardRoom &room) {
    CardFit fit;
    fit.unit = qMin(room.width / cardsize::width, cardsize::largest * room.scale);
    const bool tiles = card.layout == CardLayout::PosterGrid && card.state == CardState::Ready;
    const QList<int> rows = tiles ? QList<int>() : items;
    Page page(card, rows, room, fit.unit);
    if (tiles) {
        std::optional<GridFit> grid;
        while (!(grid = fitGrid(card, room, room.height - page.header() - page.footer(), fit.unit))) {
            fit.unit *= 0.95;
            page = Page(card, rows, room, fit.unit);
        }
        fit.grid = *grid;
        fit.height =
            page.header() + page.footer() + gridHeight(card, fit.grid, pixels(cardsize::spacing, fit.unit));
    } else {
        // Again when the smaller texts, in whole pixels, break into more lines.
        for (int least = page.height(1); least > room.height; least = page.height(1)) {
            fit.unit *= room.height / least;
            page = Page(card, rows, room, fit.unit);
        }
        fit.rowLines = page.mostLines();
        while (fit.rowLines > 1 && page.height(fit.rowLines) > room.height)
            --fit.rowLines;
        fit.height = page.height(fit.rowLines);
    }
    fit.textUnit = fit.unit * room.textScale;
    fit.summaryLines = page.summary();
    fit.actionColumns = page.columns();
    fit.header = page.header();
    fit.footer = page.footer();
    fit.statusLine = page.statusLine();
    fit.columns = fitColumns(card, room, fit.unit, page.mostLines() > fit.rowLines);
    writeColumns(card, items, &fit);
    return fit;
}

} // namespace glance
