// The settings window's model and its navigation, for a remote with six keys: Up, Down, Left,
// Right, OK and Back. The window has a column of sections, the selected section's rows, and
// sub-pages (the values of a choice, the entries of a list, a text entry, a confirmation). Every key
// goes to key(); this class decides what it does, so the view (qml/Settings.qml) only shows what is
// exposed here. Every change goes through changeSettings (the checks of the settings file's loader)
// and SettingsStore::save, which applies it at once.
#pragma once

#include <QColor>
#include <QJsonObject>
#include <QObject>
#include <QRectF>
#include <QVariantList>

namespace glance {

class GlanceService;
class SettingsStore;
class BridgeClient;
class UpdateTimer;

class SettingsController : public QObject {
    Q_OBJECT
    // Lines {"label", "value"}: version, service, bridge, trusted origins (and whether one waits to
    // be allowed), what is showing.
    Q_PROPERTY(QVariantList status READ status NOTIFY statusChanged)
    // The sections {"title", "icon"} and the selected one.
    Q_PROPERTY(QVariantList sections READ sections CONSTANT)
    Q_PROPERTY(int section READ section NOTIFY focusChanged)
    // "sections", "rows", "choices", "list", "entry" or "confirm".
    Q_PROPERTY(QString page READ page NOTIFY focusChanged)
    // The selected section's rows {"key", "label", "hint", "value", "kind", "enabled"}. Kinds:
    // "switch", "choice", "stepper", "list", "action".
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(int row READ row NOTIFY focusChanged)
    // A sub-page: its title, one line about it, its items {"label", "selected", "destructive"} and
    // the focused item.
    Q_PROPERTY(QString pageTitle READ pageTitle NOTIFY focusChanged)
    Q_PROPERTY(QString pageHint READ pageHint NOTIFY focusChanged)
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(int item READ item NOTIFY focusChanged)
    // The text entry: example text and Qt::InputMethodHints for the on-screen keyboard.
    Q_PROPERTY(QString editPlaceholder READ editPlaceholder NOTIFY focusChanged)
    Q_PROPERTY(int editHints READ editHints NOTIFY focusChanged)
    // What OK, Back, Left and Right do now, for the hint bar.
    Q_PROPERTY(QString hint READ hint NOTIFY focusChanged)
    // The last result or problem, one line.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    // The preview of a notification with the current settings: shown for the sections whose
    // settings are visual, its rectangle on a 1920x1080 screen, and its text scale.
    Q_PROPERTY(bool previewShown READ previewShown NOTIFY focusChanged)
    Q_PROPERTY(QRectF previewRect READ previewRect NOTIFY rowsChanged)
    Q_PROPERTY(double textScale READ textScale NOTIFY rowsChanged)
    // The Updates section's card: lines {"label", "value"} (installed, waiting, last check), shown
    // beside its rows.
    Q_PROPERTY(bool updateInfoShown READ updateInfoShown NOTIFY focusChanged)
    Q_PROPERTY(QVariantList updateInfo READ updateInfo NOTIFY rowsChanged)
    // The window follows the motion and overscan settings too.
    Q_PROPERTY(int motionMs READ motionMs NOTIFY rowsChanged)
    Q_PROPERTY(double overscan READ overscan NOTIFY rowsChanged)
    // The system's highlight colour, for the focus.
    Q_PROPERTY(QColor accent READ accent CONSTANT)

public:
    SettingsController(SettingsStore &store, GlanceService &service, BridgeClient &bridge,
                       UpdateTimer &updates, QObject *parent = nullptr);

    QVariantList status() const;
    QVariantList sections() const;
    int section() const { return m_section; }
    QString page() const { return m_page; }
    QVariantList rows() const;
    int row() const { return m_row; }
    QString pageTitle() const;
    QString pageHint() const;
    QVariantList items() const;
    int item() const { return m_item; }
    QString editPlaceholder() const;
    int editHints() const;
    QString hint() const;
    QString message() const { return m_message; }
    bool previewShown() const;
    QRectF previewRect() const;
    double textScale() const;
    bool updateInfoShown() const;
    QVariantList updateInfo() const;
    int motionMs() const;
    double overscan() const;
    QColor accent() const;

    // A key from the remote (Qt::Key); `autoRepeat` while it is held. true when it was used.
    Q_INVOKABLE bool key(int key, bool autoRepeat = false);
    // OK in the text entry. false (and a message) when the text is refused; the entry stays open.
    Q_INVOKABLE bool submitText(const QString &text);

Q_SIGNALS:
    void statusChanged();
    void rowsChanged();
    void itemsChanged();
    void focusChanged();
    void messageChanged();
    void closeRequested();

private:
    struct Row;
    QList<Row> sectionRows() const;
    Row currentRow() const;
    QJsonObject values() const;
    QString valueText(const QString &key) const;
    bool apply(const QJsonObject &changes);
    void setMessage(const QString &message);
    void go(const QString &page, int item = 0);
    void move(int *index, int delta, int count);
    void step(int delta, bool autoRepeat);
    void activateRow();
    void chooseItem();
    void openChoices();
    void ask(const QString &action, const QString &question, const QString &confirm);
    void confirmed();
    void allowOrigin(const QString &origin);
    void run(const QString &action);
    void execute(const QJsonObject &request, const QString &done);
    QStringList listValues() const;
    int itemCount() const;

    SettingsStore &m_store;
    GlanceService &m_service;
    BridgeClient &m_bridge;
    UpdateTimer &m_updates;
    QString m_page = QStringLiteral("sections");
    int m_section = 0;
    int m_row = 0;
    int m_item = 0;
    int m_repeats = 0;
    // The confirmation: what it does, its question and its button; and the page it came from.
    QString m_confirmAction;
    QString m_confirmQuestion;
    QString m_confirmButton;
    QString m_confirmFrom;
    // A third button after the destructive one (empty: none), and the origin an "allow" is about.
    QString m_confirmOther;
    QString m_confirmOrigin;
    int m_confirmItem = 0;
    QString m_message;
};

} // namespace glance
