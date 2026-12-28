#include "cardprovider.h"

#include "geometry.h"
#include "settingsstore.h"

#include <cmath>
#include <limits>

namespace glance {

namespace {

// The most rows SensorView holds on the whole of a 720p screen, where it does not get smaller.
constexpr int kSensorRows = 6;

} // namespace

CardProvider::CardProvider(const ShowSpec &spec, const ProviderContext &context, QObject *parent)
    : ContentProvider(parent), m_spec(spec), m_card(spec.content.card),
      m_textScale(context.settings ? context.settings->settings().textScale : 1) {
    // All rows at once, whatever the size of a page.
    if (plainRows())
        m_card.pageSize = kSensorRows;
    m_autoHeight = wantedHeight();
}

const QList<CardLayout> &CardProvider::layouts() {
    static const QList<CardLayout> layouts{CardLayout::Text, CardLayout::KeyValue, CardLayout::List,
                                           CardLayout::Steps};
    return layouts;
}

QStringList CardProvider::layoutNames() {
    QStringList names;
    for (const CardLayout layout : layouts())
        names.append(cardLayoutNames().at(static_cast<int>(layout)));
    return names;
}

bool CardProvider::plainRows() const {
    return m_card.layout == CardLayout::KeyValue && ready() && m_card.items.size() <= kSensorRows &&
           m_card.summary.isEmpty() && m_card.actions.isEmpty();
}

QUrl CardProvider::view() const {
    if (plainRows())
        return viewUrl(QStringLiteral("SensorView.qml"));
    // Without items the view shows the title and the buttons, around the sentence of ErrorState.
    return viewUrl(ready() && m_card.layout != CardLayout::Text ? QStringLiteral("CardRowsView.qml")
                                                                : QStringLiteral("CardTextView.qml"));
}

// The height at the 1080p reference before the presenter multiplies it by the text_scale setting.
int CardProvider::wantedHeight() const {
    if (plainRows()) {
        // As the same sensor card. SensorView follows the width up to 1.6 of its sizes, whatever the
        // screen, which is 2.4 of them on a 720p one.
        const double unit = qBound(1.0, m_spec.width * 1920 / cardsize::width, 2.4);
        return static_cast<int>(std::lround((96 + 56 * m_card.items.size()) * unit));
    }
    double tallest = 0;
    // Sizes are whole pixels, so a line can break elsewhere on another screen.
    for (const double scale : {2.0 / 3, 1.0, 2.0}) {
        const double width = std::round(qMin(m_spec.width, 0.9) * 1920 * scale);
        // Every page: the card stays as it is while they turn. In the corner they do not.
        const int pages = m_spec.presentation == Presentation::Passive ? 1 : CardCursor::pages(m_card);
        for (CardCursor cursor; cursor.page < pages; ++cursor.page) {
            const CardFit fit = fitCard(m_card, cursor.pageItems(m_card), width,
                                        std::numeric_limits<double>::infinity(), scale, m_textScale);
            double height = fit.height;
            if (!ready()) {
                const int lines = linesOf(m_card.summary, qRound(cardsize::sentenceText * scale),
                                          width - 2 * cardsize::sentenceMargin * scale);
                height = lines * cardsize::sentenceLine * scale + 2 * qMax(fit.header, fit.footer);
            }
            tallest = qMax(tallest, height / scale);
        }
    }
    // The presenter rounds its product, perhaps down.
    return static_cast<int>(std::ceil((tallest + 0.5) / m_textScale));
}

void CardProvider::start() {
    if (ready())
        setStatus(QStringLiteral("ready"));
    else
        setStatus(QStringLiteral("error"), m_card.summary);
}

void CardProvider::setPresentation(Presentation presentation) {
    const bool focused = m_presentation != Presentation::Passive;
    m_presentation = presentation;
    if (presentation == Presentation::Passive) {
        setCursor(CardCursor());
    } else if (!focused) {
        CardCursor cursor;
        cursor.focus = cursor.targets(m_card) > 0 ? 0 : -1;
        setCursor(cursor);
    }
    Q_EMIT metricsChanged();
}

void CardProvider::setScreen(const QSize &screen, double overscan) {
    m_screen = screen;
    m_overscan = overscan;
    Q_EMIT metricsChanged();
}

bool CardProvider::handleKey(int key) {
    if (m_presentation == Presentation::Passive)
        return false;
    CardCursor cursor = m_cursor;
    const bool moved = cursor.move(m_card, key);
    setCursor(cursor);
    return moved;
}

void CardProvider::setCursor(const CardCursor &cursor) {
    const CardCursor before = std::exchange(m_cursor, cursor);
    if (before.page != cursor.page) {
        Q_EMIT pageChanged();
        Q_EMIT metricsChanged();
    }
    if (before.focus != cursor.focus)
        Q_EMIT focusChanged();
}

QString CardProvider::summary() const {
    return ready() ? m_card.summary : QString();
}

QVariantList CardProvider::items() const {
    QVariantList rows;
    const QList<int> indexes = m_cursor.pageItems(m_card);
    int target = 0;
    for (const int index : indexes) {
        const CardItem &item = m_card.items.at(index);
        const QString number = m_card.layout == CardLayout::Steps ? QString::number(index + 1) : QString();
        QString spoken = number.isEmpty() ? item.label : number + QStringLiteral(". ") + item.label;
        if (!item.value.isEmpty())
            spoken += QStringLiteral(": ") + item.value;
        if (!item.unit.isEmpty())
            spoken += QLatin1Char(' ') + item.unit;
        if (!item.detail.isEmpty())
            spoken += QStringLiteral(", ") + item.detail;
        rows.append(QVariantMap{{QStringLiteral("label"), item.label},
                                {QStringLiteral("value"), item.value},
                                {QStringLiteral("unit"), item.unit},
                                {QStringLiteral("detail"), item.detail},
                                {QStringLiteral("number"), number},
                                {QStringLiteral("target"), item.ref.isEmpty() ? -1 : target++},
                                {QStringLiteral("spoken"), spoken}});
    }
    return rows;
}

QVariantList CardProvider::actions() const {
    QVariantList actions;
    // They come after the items of the page.
    int target = m_cursor.targets(m_card) - static_cast<int>(m_card.actions.size());
    for (const CardAction &action : m_card.actions)
        actions.append(
            QVariantMap{{QStringLiteral("label"), action.label}, {QStringLiteral("target"), target++}});
    return actions;
}

QString CardProvider::pageText() const {
    const int pages = CardCursor::pages(m_card);
    return pages > 1 ? QStringLiteral("%1 / %2").arg(m_cursor.page + 1).arg(pages) : QString();
}

QString CardProvider::spokenTitle() const {
    return m_card.summary.isEmpty() ? m_card.title : m_card.title + QStringLiteral(". ") + m_card.summary;
}

QString CardProvider::spokenPage() const {
    return QStringLiteral("Page %1 of %2").arg(m_cursor.page + 1).arg(CardCursor::pages(m_card));
}

QSize CardProvider::surface() const {
    return place(m_screen, m_spec, m_presentation, m_overscan,
                 static_cast<int>(std::lround(m_autoHeight * m_textScale)))
        .size;
}

CardFit CardProvider::fit() const {
    const QSize size = surface();
    return fitCard(m_card, m_cursor.pageItems(m_card), size.width(), size.height(), referenceScale(m_screen),
                   m_textScale);
}

QVariantMap CardProvider::sentence() const {
    const CardFit fit = this->fit();
    const double room = surface().height() - fit.header - fit.footer;
    // As large as in any other overlay, or as one line of it has room.
    constexpr double perText = cardsize::sentenceLine / cardsize::sentenceText;
    const int text = static_cast<int>(
        qMax(1.0, qMin(std::round(cardsize::sentenceText * referenceScale(m_screen)), room / perText)));
    const int line = pixels(perText, text);
    return {{QStringLiteral("text"), text},
            {QStringLiteral("line"), line},
            {QStringLiteral("lines"), qMax(1, static_cast<int>(room / line))},
            {QStringLiteral("top"), fit.header},
            {QStringLiteral("bottom"), fit.footer}};
}

QVariantMap CardProvider::metrics() const {
    const CardFit fit = this->fit();
    const bool paragraphs = view().fileName() == QLatin1String("CardTextView.qml");
    const double title = paragraphs ? cardsize::titleTextLarge : cardsize::titleText;
    const RowInset inset = rowInset(m_card.layout);
    return {{QStringLiteral("unit"), fit.unit},
            {QStringLiteral("margin"), pixels(cardsize::margin, fit.unit)},
            {QStringLiteral("spacing"), pixels(cardsize::spacing, fit.unit)},
            {QStringLiteral("titleText"), qRound(title * fit.textUnit)},
            {QStringLiteral("titleLine"), pixels(cardsize::titleLine, fit.textUnit)},
            {QStringLiteral("text"), qRound(cardsize::text * fit.textUnit)},
            {QStringLiteral("textLine"), pixels(cardsize::textLine, fit.textUnit)},
            {QStringLiteral("smallText"), qRound(cardsize::smallText * fit.textUnit)},
            {QStringLiteral("smallLine"), pixels(cardsize::smallLine, fit.textUnit)},
            {QStringLiteral("rowInsetX"), inset.x * fit.unit},
            {QStringLiteral("rowInsetY"), pixels(inset.y, fit.textUnit)},
            {QStringLiteral("rowNumber"), inset.number * fit.unit},
            {QStringLiteral("action"), pixels(cardsize::action, fit.textUnit)},
            {QStringLiteral("summaryLines"), fit.summaryLines},
            {QStringLiteral("rowLines"), fit.rowLines},
            {QStringLiteral("actionColumns"), fit.actionColumns}};
}

} // namespace glance
