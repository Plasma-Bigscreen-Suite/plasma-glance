#include "cardfit.h"

#include <QFont>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>

namespace glance {

namespace {

// A page at one scale, with the lines its texts would like. Heights are in units, not pixels.
class Page {
public:
    Page(const Card &card, const QList<int> &items, double width, double unit, double textScale)
        : m_card(&card), m_unit(unit), m_textScale(textScale) {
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

    double header() const {
        double height = cardsize::margin + cardsize::titleLine * m_textScale + cardsize::spacing;
        if (m_summary > 0)
            height += cardsize::spacing + m_summary * cardsize::textLine * m_textScale;
        return height;
    }

    // With at most `most` lines in every text.
    double rows(int most) const {
        double text = 0;
        for (const Lines &row : m_rows)
            text += 2 * rowInset(m_card->layout).y + qMin(row.label, most) * cardsize::textLine +
                    qMin(row.detail, most) * cardsize::smallLine;
        return text * m_textScale + qMax<qsizetype>(0, m_rows.size() - 1) * cardsize::spacing;
    }

    double footer() const {
        double height = cardsize::margin;
        if (!m_card->actions.isEmpty()) {
            const auto rows = (m_card->actions.size() + m_columns - 1) / m_columns;
            height += rows * (cardsize::spacing + cardsize::action * m_textScale);
        }
        if (CardCursor::pages(*m_card) > 1)
            height += cardsize::spacing + cardsize::smallLine * m_textScale;
        return height;
    }

    double height(int most) const { return header() + rows(most) + footer(); }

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

    int lines(const QString &text, double size, double width) const {
        return linesOf(text, qRound(size * m_unit * m_textScale), width);
    }

    const Card *m_card;
    double m_unit;
    double m_textScale;
    int m_summary = 0;
    int m_columns = 1;
    QList<Lines> m_rows;
};

} // namespace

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
    if (const double least = page.height(1) * fit.unit; least > height) {
        fit.unit *= height / least;
        page = Page(card, items, width, fit.unit, textScale);
    }
    fit.rowLines = page.mostLines();
    // The height was rounded to whole pixels.
    while (fit.rowLines > 1 && page.height(fit.rowLines) * fit.unit > height + 0.5)
        --fit.rowLines;
    fit.textUnit = fit.unit * textScale;
    fit.summaryLines = page.summary();
    fit.actionColumns = page.columns();
    fit.header = page.header() * fit.unit;
    fit.footer = page.footer() * fit.unit;
    fit.height = page.height(fit.rowLines) * fit.unit;
    return fit;
}

} // namespace glance
