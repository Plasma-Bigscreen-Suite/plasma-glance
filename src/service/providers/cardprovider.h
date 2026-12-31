// The `card` content type: a page of plain facts that Home Assistant composed. Ready at once; it
// shows one page at a time and, once it has the keyboard, moves the focus and turns the pages.
#pragma once

#include "../carddesk.h"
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
    // {label, value, unit, detail, number, values, fraction, negative, target, spoken} for every item on
    // the page, empty where the layout has none. `values`: one for each of `columns`. `fraction`: the
    // length of a chart's bar, 0..1. `target` is -1 for a row the remote passes over. `items` is SensorView's
    // name.
    Q_PROPERTY(QVariantList items READ items NOTIFY pageChanged)
    // The heads of a comparison.
    Q_PROPERTY(QStringList columns READ columns CONSTANT)
    // {label, target}: the buttons under the items.
    Q_PROPERTY(QVariantList actions READ actions NOTIFY pageChanged)
    // What an Image shows for every item on the page; empty while there is no picture for it.
    Q_PROPERTY(QStringList pictures READ pictures NOTIFY picturesChanged)
    // Said beside the page when the bridge did not accept a choice; empty otherwise.
    Q_PROPERTY(QString footerText READ footerText NOTIFY footerTextChanged)
    // "2 / 3"; empty when there is one page.
    Q_PROPERTY(QString pageText READ pageText NOTIFY pageChanged)
    // The `target` in focus; -1: none.
    Q_PROPERTY(int focusIndex READ focusIndex NOTIFY focusChanged)
    // The page itself has the focus: the remote turns it, and nothing on it can be chosen.
    Q_PROPERTY(bool pageFocused READ pageFocused NOTIFY focusChanged)
    // Sizes in pixels and numbers of lines (cardfit.h), and what fits in the columns of a comparison and a
    // chart: `heads`, and `cells` with a list for every item on the page.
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

    QUrl view() const override;
    int autoHeight() const override { return m_autoHeight; }
    void start() override;
    void stop() override;
    void setPresentation(Presentation presentation) override;
    void setScreen(const QSize &screen, double overscan) override;
    bool handleKey(int key) override;
    // One press of OK is one choice, however long it is held.
    bool handleRepeat(int key) override;

    QString title() const { return m_card.title; }
    QString summary() const;
    QVariantList items() const;
    QStringList columns() const { return m_card.columns; }
    QVariantList actions() const;
    QStringList pictures() const;
    QString footerText() const { return m_footerText; }
    QString pageText() const;
    int focusIndex() const { return m_cursor.focus; }
    bool pageFocused() const { return m_presentation != Presentation::Passive && m_cursor.focus < 0; }
    QVariantMap metrics() const;
    QVariantMap sentence() const;
    QString spokenTitle() const;
    QString spokenPage() const;

Q_SIGNALS:
    void pageChanged();
    void picturesChanged();
    void footerTextChanged();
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
    void setFooterText(const QString &text);
    // Hands `ref` back to Home Assistant, unless an earlier choice still waits for its answer.
    void choose(const QString &ref);
    // Fetches the pictures of the page.
    void loadPictures();

    ShowSpec m_spec;
    Card m_card;
    CardCursor m_cursor;
    std::shared_ptr<CardDesk> m_desk;
    QString m_overlayId;
    CardArtwork *m_artwork = nullptr;
    QString m_footerText;
    bool m_choosing = false;
    Presentation m_presentation = Presentation::Passive;
    QSize m_screen{1920, 1080};
    double m_overscan = 0;
    double m_textScale = 1;
    int m_autoHeight = 0;
};

} // namespace glance
