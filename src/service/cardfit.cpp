#include "cardfit.h"

#include <QFont>
#include <QFontMetricsF>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <optional>

namespace glance {

namespace {

bool hasRef(const Card &card) {
    return !card.actions.isEmpty() || std::any_of(card.items.cbegin(), card.items.cend(),
                                                  [](const CardItem &item) { return !item.ref.isEmpty(); });
}

// Pixels a text takes on one line.
int widthOf(const QString &text, int pixelSize, bool bold) {
    QFont font;
    font.setPixelSize(qMax(1, pixelSize));
    font.setBold(bold);
    return static_cast<int>(std::ceil(QFontMetricsF(font).horizontalAdvance(text))) + 1;
}

ColumnFit fitColumns(const Card &card, const CardRoom &room, double unit) {
    ColumnFit fit;
    fit.gap = pixels(cardsize::spacing, unit);
    const RowInset inset = rowInset(card.layout);
    const double inner = room.width - 2 * (cardsize::margin + inset.x) * unit;
    if (card.layout == CardLayout::Comparison) {
        // The labels as wide as they are, but not much wider than the values, which get the rest.
        constexpr double wider = 1.4;
        const int size = qRound(cardsize::smallText * unit * room.textScale);
        const auto count = static_cast<int>(card.columns.size());
        const double share = (inner - count * fit.gap) / (count + wider);
        int word = 1;
        const auto measure = [&word, size](const QStringList &texts) {
            for (const QString &text : texts) {
                const QStringList words = text.split(QLatin1Char(' '));
                for (const QString &one : words)
                    word = qMax(word, widthOf(one, size, false));
            }
        };
        measure(card.columns);
        for (const CardItem &item : card.items) {
            fit.label = qMax(fit.label, widthOf(item.label, size, false));
            measure(item.values);
        }
        fit.label = qBound(1, fit.label, qMax(1, static_cast<int>(share * wider)));
        fit.cell = qMax(1, static_cast<int>((inner - fit.label) / count) - fit.gap);
        // Somewhat smaller before a word is broken.
        fit.text = qMax(1, static_cast<int>(size * qBound(0.75, double(fit.cell) / word, 1.0)));
    } else if (card.layout == CardLayout::Chart) {
        // Both as wide as their texts, within reason; the bars get the rest.
        const int size = qRound(cardsize::text * unit * room.textScale);
        for (const CardItem &item : card.items) {
            const QString unitText = card.unit.isEmpty() ? QString() : QLatin1Char(' ') + card.unit;
            fit.label = qMax(fit.label, widthOf(item.label, size, false));
            fit.cell = qMax(fit.cell, widthOf(chartNumber(item.number) + unitText, size, true));
        }
        fit.label = qMin(fit.label, static_cast<int>(0.34 * inner));
        fit.cell = qMin(fit.cell, static_cast<int>(0.36 * inner));
        fit.bar = qMax(1, static_cast<int>(inner) - fit.label - fit.cell - 2 * fit.gap);
    }
    return fit;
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
            int most = linesOf(label, columns.text, columns.label);
            for (const QString &value : values)
                most = qMax(most, linesOf(value, columns.text, columns.cell));
            return most;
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
    QFont font;
    font.setPixelSize(qMax(1, pixelSize));
    QTextLayout layout(text, font);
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
    fit.columns = fitColumns(card, room, fit.unit);
    return fit;
}

} // namespace glance
