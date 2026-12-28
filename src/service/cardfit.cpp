#include "cardfit.h"

#include <QFont>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>

namespace glance {

namespace {

// A page at one scale, with the lines its texts would like. Heights are in pixels.
class Page {
public:
    Page(const Card &card, const QList<int> &items, double width, double unit, double textScale)
        : m_card(&card), m_unit(unit), m_textUnit(unit * textScale) {
        const double inner = width - 2 * cardsize::margin * unit;
        if (card.state == CardState::Ready && !card.summary.isEmpty())
            m_summary = qMin(cardsize::summaryLines, lines(card.summary, cardsize::text, inner));
        const RowInset inset = rowInset(card.layout);
        const double room = inner - (2 * inset.x + inset.number) * unit;
        for (const int index : items) {
            const CardItem &item = card.items.at(index);
            // A label beside its value is cut to one line.
            const bool paired = card.layout == CardLayout::KeyValue;
            m_rows.append({paired ? 1 : lines(item.label, cardsize::text, room),
                           item.detail.isEmpty() ? 0 : lines(item.detail, cardsize::smallText, room)});
        }
        const int actions = static_cast<int>(card.actions.size());
        m_columns = width / unit >= cardsize::wide ? qMax(1, actions) : qBound(1, actions, 2);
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
        if (CardCursor::pages(*m_card) > 1)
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
    QList<Lines> m_rows;
};

} // namespace

int pixels(double size, double unit) {
    return static_cast<int>(size * unit);
}

RowInset rowInset(CardLayout layout) {
    switch (layout) {
    case CardLayout::KeyValue:
        return {0, 4, 0}; // 44 high in all, as in SensorView
    case CardLayout::List:
        return {20, 10, 0};
    case CardLayout::Steps:
        return {0, 0, 48};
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

CardFit fitCard(const Card &card, const QList<int> &items, double width, double height, double scale,
                double textScale) {
    CardFit fit;
    fit.unit = qMin(width / cardsize::width, cardsize::largest * scale);
    Page page(card, items, width, fit.unit, textScale);
    // Again when the smaller texts, in whole pixels, break into more lines.
    for (int least = page.height(1); least > height; least = page.height(1)) {
        fit.unit *= height / least;
        page = Page(card, items, width, fit.unit, textScale);
    }
    fit.rowLines = page.mostLines();
    while (fit.rowLines > 1 && page.height(fit.rowLines) > height)
        --fit.rowLines;
    fit.textUnit = fit.unit * textScale;
    fit.summaryLines = page.summary();
    fit.actionColumns = page.columns();
    fit.header = page.header();
    fit.footer = page.footer();
    fit.height = page.height(fit.rowLines);
    return fit;
}

} // namespace glance
