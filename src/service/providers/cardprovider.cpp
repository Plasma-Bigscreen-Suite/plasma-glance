#include "cardprovider.h"

#include "geometry.h"
#include "settingsstore.h"

#include <QPointer>

#include <cmath>
#include <limits>
#include <utility>

namespace glance {

namespace {

// The most rows SensorView holds on the whole of a 720p screen, where it does not get smaller.
constexpr int kSensorRows = 6;

bool isOk(int key) {
    return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Select;
}

} // namespace

CardProvider::CardProvider(const ShowSpec &spec, const ProviderContext &context, QObject *parent)
    : ContentProvider(parent), m_spec(spec), m_card(spec.content.card),
      m_desk(context.cards ? context.cards : std::make_shared<CardDesk>()),
      m_overlayId(m_desk->overlayId ? m_desk->overlayId() : QString()),
      m_textScale(context.settings ? context.settings->settings().textScale : 1) {
    // All rows at once, whatever the size of a page.
    if (plainRows())
        m_card.pageSize = kSensorRows;
    m_autoHeight = wantedHeight();
    if (context.network && context.settings)
        m_artwork = new CardArtwork(context.network, context.settings, m_desk->pictures, this);
    if (m_artwork)
        connect(m_artwork, &CardArtwork::loaded, this, &CardProvider::picturesChanged);
}

bool CardProvider::plainRows() const {
    return m_card.layout == CardLayout::KeyValue && ready() && m_card.items.size() <= kSensorRows &&
           m_card.summary.isEmpty() && m_card.actions.isEmpty();
}

QUrl CardProvider::view() const {
    if (plainRows())
        return viewUrl(QStringLiteral("SensorView.qml"));
    // Without items the view shows the title and the buttons, around the sentence of ErrorState.
    if (!ready())
        return viewUrl(QStringLiteral("CardTextView.qml"));
    switch (m_card.layout) {
    case CardLayout::Text:
        return viewUrl(QStringLiteral("CardTextView.qml"));
    case CardLayout::PosterGrid:
        return viewUrl(QStringLiteral("CardGridView.qml"));
    case CardLayout::Comparison:
        return viewUrl(QStringLiteral("CardTableView.qml"));
    case CardLayout::Chart:
        return viewUrl(QStringLiteral("CardChartView.qml"));
    default:
        return viewUrl(QStringLiteral("CardRowsView.qml"));
    }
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
            const CardFit fit = fitCard(m_card, cursor.pageItems(m_card),
                                        {width, std::numeric_limits<double>::infinity(), scale, m_textScale,
                                         m_spec.presentation != Presentation::Passive});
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
    loadPictures();
}

void CardProvider::stop() {
    if (m_artwork)
        m_artwork->stop();
}

void CardProvider::loadPictures() {
    const QList<int> indexes = m_cursor.pageItems(m_card);
    for (const int index : indexes) {
        if (m_artwork)
            m_artwork->load(index, m_card.items.at(index).image);
    }
}

QStringList CardProvider::pictures() const {
    QStringList sources;
    const QList<int> indexes = m_cursor.pageItems(m_card);
    for (const int index : indexes)
        sources.append(m_artwork ? m_artwork->source(index) : QString());
    return sources;
}

void CardProvider::setPresentation(Presentation presentation) {
    const bool focused = m_presentation != Presentation::Passive;
    m_presentation = presentation;
    if (presentation == Presentation::Passive) {
        setCursor(CardCursor());
        setFooterText(QString());
    } else if (!focused) {
        // Other content for the overlay whose card had the keyboard goes on where that was.
        const CardDesk::Place &last = m_desk->last;
        const bool same = !m_overlayId.isEmpty() && last.overlayId == m_overlayId;
        setCursor(same ? CardCursor::follow(last.card, last.cursor, m_card)
                       : CardCursor::follow(m_card, CardCursor(), m_card));
    }
    Q_EMIT focusChanged(); // of the page, which follows the presentation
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
    if (isOk(key)) {
        const QString ref = m_cursor.selectedRef(m_card);
        if (ref.isEmpty())
            return false;
        choose(ref);
        return true;
    }
    CardCursor cursor = m_cursor;
    const bool moved = cursor.move(m_card, key);
    setCursor(cursor);
    return moved;
}

bool CardProvider::handleRepeat(int key) {
    return isOk(key) || handleKey(key);
}

void CardProvider::choose(const QString &ref) {
    if (std::exchange(m_choosing, true))
        return;
    setFooterText(QString());
    m_desk->select(ref, [card = QPointer<CardProvider>(this)] {
        if (!card)
            return;
        card->m_choosing = false;
        if (card->m_presentation != Presentation::Passive)
            card->setFooterText(QStringLiteral("Home Assistant did not answer"));
    });
}

void CardProvider::setFooterText(const QString &text) {
    if (std::exchange(m_footerText, text) != text)
        Q_EMIT footerTextChanged();
}

void CardProvider::setCursor(const CardCursor &cursor) {
    const CardCursor before = std::exchange(m_cursor, cursor);
    m_desk->last = {m_overlayId, m_card, m_cursor};
    if (before.page != cursor.page) {
        loadPictures();
        Q_EMIT pageChanged();
        Q_EMIT picturesChanged();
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
        const bool chart = m_card.layout == CardLayout::Chart;
        const QString value = chart ? chartNumber(item.number) : item.value;
        const QString unit = chart ? m_card.unit : item.unit;
        QString spoken = number.isEmpty() ? item.label : number + QStringLiteral(". ") + item.label;
        if (!value.isEmpty())
            spoken += QStringLiteral(": ") + (chart ? spokenNumber(item.number) : value);
        if (!unit.isEmpty())
            spoken += QLatin1Char(' ') + unit;
        // "Length: Nosferatu 94 min, Sunrise 94 min".
        QStringList cells;
        for (qsizetype i = 0; i < item.values.size(); ++i) {
            if (!item.values.at(i).isEmpty())
                cells.append(m_card.columns.at(i) + QLatin1Char(' ') + item.values.at(i));
        }
        if (!cells.isEmpty())
            spoken += QStringLiteral(": ") + cells.join(QStringLiteral(", "));
        if (!item.detail.isEmpty())
            spoken += QStringLiteral(", ") + item.detail;
        rows.append(QVariantMap{{QStringLiteral("label"), item.label},
                                {QStringLiteral("value"), value},
                                {QStringLiteral("unit"), unit},
                                {QStringLiteral("detail"), item.detail},
                                {QStringLiteral("number"), number},
                                {QStringLiteral("values"), item.values},
                                {QStringLiteral("fraction"), chartFraction(m_card, item)},
                                {QStringLiteral("negative"), item.number < 0},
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
    return fitCard(m_card, m_cursor.pageItems(m_card),
                   {double(size.width()), double(size.height()), referenceScale(m_screen), m_textScale,
                    m_presentation != Presentation::Passive});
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
    QVariantList cells;
    for (const QStringList &row : fit.cells)
        cells.append(row);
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
            {QStringLiteral("actionColumns"), fit.actionColumns},
            {QStringLiteral("statusLine"), fit.statusLine},
            {QStringLiteral("labelWidth"), fit.columns.label},
            {QStringLiteral("cellWidth"), fit.columns.cell},
            {QStringLiteral("cellGap"), fit.columns.gap},
            {QStringLiteral("cellText"), fit.columns.text},
            {QStringLiteral("barWidth"), fit.columns.bar},
            {QStringLiteral("heads"), fit.heads},
            {QStringLiteral("cells"), cells},
            {QStringLiteral("tileColumns"), fit.grid.columns},
            {QStringLiteral("tileWidth"), fit.grid.tileWidth},
            {QStringLiteral("tileHeight"), fit.grid.tileHeight},
            {QStringLiteral("tileInset"), pixels(cardsize::tileInset, fit.unit)},
            {QStringLiteral("tileGap"), pixels(cardsize::tileGap, fit.unit)},
            {QStringLiteral("pictureHeight"), fit.grid.picture},
            {QStringLiteral("labelLines"), fit.grid.labelLines},
            {QStringLiteral("plainLines"), fit.grid.plainLines}};
}

} // namespace glance
