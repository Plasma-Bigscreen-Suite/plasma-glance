// The `card` content type: a page of plain facts that Home Assistant composed. Ready at once; it
// shows one page at a time and, once it has the keyboard, moves the focus and turns the pages.
#pragma once

#include "../provider.h"
#include "cardfit.h"

#include <QSize>
#include <QVariantList>
#include <QVariantMap>

namespace glance {

class CardProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    // Under the title; empty in a card that is not ready, whose summary is errorText.
    Q_PROPERTY(QString summary READ summary CONSTANT)
    // {label, value, unit, detail, number, target, spoken} for every item on the page, empty where the
    // layout has none. `target` is -1 for a row the remote passes over. `items` is SensorView's name.
    Q_PROPERTY(QVariantList items READ items NOTIFY pageChanged)
    // {label, target}: the buttons under the items.
    Q_PROPERTY(QVariantList actions READ actions NOTIFY pageChanged)
    // "2 / 3"; empty when there is one page.
    Q_PROPERTY(QString pageText READ pageText NOTIFY pageChanged)
    // The `target` in focus; -1: none.
    Q_PROPERTY(int focusIndex READ focusIndex NOTIFY focusChanged)
    // Sizes in pixels and numbers of lines (cardfit.h).
    Q_PROPERTY(QVariantMap metrics READ metrics NOTIFY metricsChanged)
    // For ErrorState, in a card that is not ready: {text, line, lines, top, bottom}: the size of the
    // sentence, the height of a line, the most lines, and the pixels it stays away from the top and the
    // bottom edge for the title and the buttons.
    Q_PROPERTY(QVariantMap sentence READ sentence NOTIFY metricsChanged)
    // For a screen reader: what the card is, and which page.
    Q_PROPERTY(QString spokenTitle READ spokenTitle CONSTANT)
    Q_PROPERTY(QString spokenPage READ spokenPage NOTIFY pageChanged)

public:
    CardProvider(const ShowSpec &spec, const ProviderContext &context, QObject *parent = nullptr);

    // The layouts there is a view for, in the order of CardLayout.
    static const QList<CardLayout> &layouts();
    // Their names, for get_state.
    static QStringList layoutNames();

    QUrl view() const override;
    int autoHeight() const override { return m_autoHeight; }
    void start() override;
    void stop() override {}
    void setPresentation(Presentation presentation) override;
    void setScreen(const QSize &screen, double overscan) override;
    bool handleKey(int key) override;

    QString title() const { return m_card.title; }
    QString summary() const;
    QVariantList items() const;
    QVariantList actions() const;
    QString pageText() const;
    int focusIndex() const { return m_cursor.focus; }
    QVariantMap metrics() const;
    QVariantMap sentence() const;
    QString spokenTitle() const;
    QString spokenPage() const;

Q_SIGNALS:
    void pageChanged();
    void focusChanged();
    void metricsChanged();

private:
    bool ready() const { return m_card.state == CardState::Ready; }
    // Whether SensorView shows all there is.
    bool plainRows() const;
    int wantedHeight() const;
    // The surface as the presenter places it.
    QSize surface() const;
    CardFit fit() const;
    void setCursor(const CardCursor &cursor);

    ShowSpec m_spec;
    Card m_card;
    CardCursor m_cursor;
    Presentation m_presentation = Presentation::Passive;
    QSize m_screen{1920, 1080};
    double m_overscan = 0;
    double m_textScale = 1;
    int m_autoHeight = 0;
};

} // namespace glance
