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
        for (const int index : items) {
            if (card.layout != CardLayout::KeyValue)
                m_rows.append(lines(card.items.at(index).label, cardsize::text, inner));
        }
        m_count = static_cast<int>(items.size());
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
        double height = qMax(0, m_count - 1) * cardsize::spacing;
        if (m_card->layout == CardLayout::KeyValue)
            height += m_count * cardsize::row * m_textScale;
        for (const int wanted : m_rows)
            height += qMin(wanted, most) * cardsize::textLine * m_textScale;
        return height;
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
        const auto most = std::max_element(m_rows.cbegin(), m_rows.cend());
        return most == m_rows.cend() ? 1 : *most;
    }

    int summary() const { return m_summary; }
    int columns() const { return m_columns; }

private:
    int lines(const QString &text, double size, double width) const {
        return linesOf(text, qRound(size * m_unit * m_textScale), width);
    }

    const Card *m_card;
    double m_unit;
    double m_textScale;
    int m_summary = 0;
    int m_count = 0;
    int m_columns = 1;
    QList<int> m_rows;
};

} // namespace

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
