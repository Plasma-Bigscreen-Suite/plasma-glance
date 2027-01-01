#include "settingscontroller.h"

#include "bridgeclient.h"
#include "geometry.h"
#include "glanceservice.h"
#include "settings.h"
#include "settingsstore.h"
#include "updatetimer.h"
#include "urls.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QInputMethod>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPalette>
#include <QPointer>
#include <QUuid>

#include <cmath>

namespace glance {

struct SettingsController::Row {
    QString key;
    QString label;
    QString hint;
    QString kind;
};

namespace {

const QString kSections = QStringLiteral("sections");
const QString kRows = QStringLiteral("rows");
const QString kChoices = QStringLiteral("choices");
const QString kList = QStringLiteral("list");
const QString kEntry = QStringLiteral("entry");
const QString kConfirm = QStringLiteral("confirm");

struct Section {
    QString title;
    QString icon;
};

const QList<Section> &sectionList() {
    static const QList<Section> sections{
        {QStringLiteral("Overlays"), QStringLiteral("preferences-desktop-notification")},
        {QStringLiteral("Appearance"), QStringLiteral("preferences-desktop-theme")},
        {QStringLiteral("Sources"), QStringLiteral("network-server")},
        {QStringLiteral("Updates"), QStringLiteral("system-software-update")},
        {QStringLiteral("Try and reset"), QStringLiteral("media-playback-start")},
    };
    return sections;
}

bool isUp(int key) {
    return key == Qt::Key_Up;
}
bool isDown(int key) {
    return key == Qt::Key_Down;
}
bool isOk(int key) {
    return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Select;
}
bool isBack(int key) {
    return key == Qt::Key_Escape || key == Qt::Key_Back || key == Qt::Key_Backspace;
}

// The values Left and Right walk through, in order. Numbers are steppers, the rest wrap around.
QList<QJsonValue> optionsOf(const QString &key) {
    if (key == QLatin1String("default_position"))
        return {QStringLiteral("top_right"), QStringLiteral("top_left"), QStringLiteral("bottom_right"),
                QStringLiteral("bottom_left"), QStringLiteral("center")};
    if (key == QLatin1String("default_duration"))
        return {0, 5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300, 600, 1800, 3600};
    if (key == QLatin1String("motion"))
        return {QStringLiteral("full"), QStringLiteral("reduced"), QStringLiteral("none")};
    if (key == QLatin1String("overscan")) {
        QList<QJsonValue> steps;
        for (int percent = 0; percent <= 15; ++percent)
            steps.append(percent / 100.0);
        return steps;
    }
    // text_scale
    return {0.8, 0.9, 1.0, 1.1, 1.25, 1.5};
}

bool same(const QJsonValue &a, const QJsonValue &b) {
    if (a.isDouble() && b.isDouble())
        return std::abs(a.toDouble() - b.toDouble()) < 1e-9;
    return a == b;
}

QString durationText(int seconds) {
    if (seconds == 0)
        return QStringLiteral("Until dismissed");
    if (seconds < 60)
        return QStringLiteral("%1 s").arg(seconds);
    if (seconds < 3600)
        return seconds % 60 == 0 ? QStringLiteral("%1 min").arg(seconds / 60)
                                 : QStringLiteral("%1 min %2 s").arg(seconds / 60).arg(seconds % 60);
    return QStringLiteral("1 h");
}

QString labelOf(const QString &key, const QJsonValue &value) {
    static const QHash<QString, QString> words{
        {QStringLiteral("top_right"), QStringLiteral("Top right")},
        {QStringLiteral("top_left"), QStringLiteral("Top left")},
        {QStringLiteral("bottom_right"), QStringLiteral("Bottom right")},
        {QStringLiteral("bottom_left"), QStringLiteral("Bottom left")},
        {QStringLiteral("center"), QStringLiteral("Centre")},
        {QStringLiteral("full"), QStringLiteral("Full")},
        {QStringLiteral("reduced"), QStringLiteral("Reduced")},
        {QStringLiteral("none"), QStringLiteral("None")},
    };
    if (value.isBool())
        return value.toBool() ? QStringLiteral("On") : QStringLiteral("Off");
    if (key == QLatin1String("default_duration"))
        return durationText(value.toInt());
    if (key == QLatin1String("overscan"))
        return QStringLiteral("%1 %").arg(std::round(value.toDouble() * 1000) / 10.0);
    if (key == QLatin1String("text_scale"))
        return QStringLiteral("%1 %").arg(std::lround(value.toDouble() * 100));
    return words.value(value.toString());
}

QString countText(qsizetype count, const QString &one, const QString &many) {
    if (count == 0)
        return QStringLiteral("None");
    return count == 1 ? QStringLiteral("1 ") + one : QStringLiteral("%1 ").arg(count) + many;
}

QString contentLabel(const QString &type) {
    static const QHash<QString, QString> labels{
        {QStringLiteral("notification"), QStringLiteral("Notification")},
        {QStringLiteral("sensor"), QStringLiteral("Sensor card")},
        {QStringLiteral("camera"), QStringLiteral("Camera")},
        {QStringLiteral("cameras"), QStringLiteral("Cameras")},
        {QStringLiteral("image"), QStringLiteral("Picture")},
        {QStringLiteral("video"), QStringLiteral("Video")},
        {QStringLiteral("tv-controls"), QStringLiteral("TV controls")},
        {QStringLiteral("dashboard"), QStringLiteral("Dashboard")},
    };
    return labels.value(type, type);
}

} // namespace

SettingsController::SettingsController(SettingsStore &store, GlanceService &service, BridgeClient &bridge,
                                       UpdateTimer &updates, QObject *parent)
    : QObject(parent), m_store(store), m_service(service), m_bridge(bridge), m_updates(updates) {
    connect(&m_service, &GlanceService::stateChanged, this, &SettingsController::statusChanged);
    connect(&m_bridge, &BridgeClient::presentChanged, this, &SettingsController::statusChanged);
    connect(&m_bridge, &BridgeClient::featuresChanged, this, &SettingsController::statusChanged);
    connect(&m_updates, &UpdateTimer::stateChanged, this, &SettingsController::rowsChanged);
    connect(&m_service, &GlanceService::pendingOriginChanged, this, [this] {
        // The Sources section gained or lost its first row; the cursor stays on a row.
        m_row = qBound(0, m_row, static_cast<int>(sectionRows().size()) - 1);
        Q_EMIT statusChanged();
        Q_EMIT rowsChanged();
        Q_EMIT focusChanged();
    });
    connect(&m_store, &SettingsStore::changed, this, [this] {
        Q_EMIT statusChanged();
        Q_EMIT rowsChanged();
        // A list that shrank (the file was edited) keeps the cursor on an item.
        m_item = qBound(0, m_item, qMax(0, itemCount() - 1));
        Q_EMIT itemsChanged();
        Q_EMIT focusChanged();
    });
    // The on-screen keyboard closed by its own key, and the part of the window it covers.
    QInputMethod *inputMethod = QGuiApplication::inputMethod();
    connect(inputMethod, &QInputMethod::visibleChanged, this, [this] {
        if (!QGuiApplication::inputMethod()->isVisible())
            setKeyboardShown(false);
    });
    connect(inputMethod, &QInputMethod::keyboardRectangleChanged, this,
            [this] { setKeyboardRect(QGuiApplication::inputMethod()->keyboardRectangle()); });
}

QList<SettingsController::Row> SettingsController::sectionRows() const {
    static const QList<QList<Row>> rows{
        {
            {QStringLiteral("default_position"), QStringLiteral("Position"),
             QStringLiteral("Where overlays appear by default"), QStringLiteral("choice")},
            {QStringLiteral("default_duration"), QStringLiteral("Shown for"),
             QStringLiteral("How long overlays stay by default"), QStringLiteral("stepper")},
            {QStringLiteral("default_pause_media"), QStringLiteral("Pause when expanded"),
             QStringLiteral("Pause playback for full-screen overlays"), QStringLiteral("switch")},
        },
        {
            {QStringLiteral("motion"), QStringLiteral("Animations"),
             QStringLiteral("How overlays and this window move"), QStringLiteral("choice")},
            {QStringLiteral("overscan"), QStringLiteral("Edge margin"),
             QStringLiteral("Free space at the screen's edges"), QStringLiteral("stepper")},
            {QStringLiteral("text_scale"), QStringLiteral("Text size"),
             QStringLiteral("Text in notifications and cards"), QStringLiteral("stepper")},
        },
        {
            {QStringLiteral("trusted_origins"), QStringLiteral("Trusted origins"),
             QStringLiteral("Servers pictures and cameras come from"), QStringLiteral("list")},
            {QStringLiteral("cameras"), QStringLiteral("TV controls cameras"),
             QStringLiteral("Cameras offered in the TV controls"), QStringLiteral("list")},
        },
        {
            {QStringLiteral("auto_update"), QStringLiteral("Nightly update"),
             QStringLiteral("Install new releases automatically"), QStringLiteral("switch")},
            {QStringLiteral("update_now"), QStringLiteral("Update now"),
             QStringLiteral("Look for a newer release now"), QStringLiteral("action")},
        },
        {
            {QStringLiteral("test_notification"), QStringLiteral("Show a test notification"),
             QStringLiteral("A notification with these settings"), QStringLiteral("action")},
            {QStringLiteral("tv_controls"), QStringLiteral("Open TV controls"),
             QStringLiteral("The TV controls, above this window"), QStringLiteral("action")},
            {QStringLiteral("reset_all"), QStringLiteral("Reset all settings"),
             QStringLiteral("Every setting back to its default"), QStringLiteral("action")},
        },
    };
    QList<Row> section = rows.at(m_section);
    // A camera was refused because its origin is not trusted: offering to allow it comes first.
    const QString pending = m_service.pendingOrigin();
    if (m_section == 2 && !pending.isEmpty()) {
        Row row;
        row.key = QStringLiteral("allow_origin");
        row.label = QStringLiteral("Allow Home Assistant at ") + pending;
        row.hint = QStringLiteral("A camera from this address was refused because it is not trusted");
        row.kind = QStringLiteral("action");
        section.prepend(row);
    }
    return section;
}

SettingsController::Row SettingsController::currentRow() const {
    const QList<Row> rows = sectionRows();
    return rows.at(qMin(m_row, static_cast<int>(rows.size()) - 1));
}

QJsonObject SettingsController::values() const {
    QJsonObject values = settingsToJson(m_store.settings());
    values.insert(QStringLiteral("auto_update"), m_updates.state() == UpdateTimer::State::On);
    return values;
}

QString SettingsController::valueText(const QString &key) const {
    const Settings &settings = m_store.settings();
    if (key == QLatin1String("trusted_origins"))
        return countText(settings.trustedOrigins.size(), QStringLiteral("origin"), QStringLiteral("origins"));
    if (key == QLatin1String("cameras"))
        return countText(settings.cameras.size(), QStringLiteral("camera"), QStringLiteral("cameras"));
    if (key == QLatin1String("auto_update") && m_updates.state() == UpdateTimer::State::Missing)
        return QStringLiteral("Not installed");
    if (key == QLatin1String("auto_update") && m_updates.state() == UpdateTimer::State::Unknown)
        return QStringLiteral("Unknown");
    const QJsonValue value = values().value(key);
    return value.isUndefined() ? QString() : labelOf(key, value);
}

QVariantList SettingsController::status() const {
    const QJsonObject state = m_service.stateJson();
    QString bridge = QStringLiteral("Not running");
    if (m_bridge.present())
        bridge = m_bridge.features().requests ? QStringLiteral("Connected")
                                              : QStringLiteral("Connected, no camera requests");
    QString showing = QStringLiteral("Nothing");
    const QJsonObject active = state.value(QStringLiteral("active")).toObject();
    if (!active.isEmpty())
        showing = contentLabel(active.value(QStringLiteral("content_type")).toString()) +
                  QStringLiteral(", ") + active.value(QStringLiteral("presentation")).toString();
    const int queued = state.value(QStringLiteral("queued")).toInt();
    if (queued > 0)
        showing += QStringLiteral(", %1 waiting").arg(queued);
    const qsizetype origins = m_store.settings().trustedOrigins.size();
    QString trusted = origins == 0 ? QStringLiteral("None") : QString::number(origins);
    if (!m_service.pendingOrigin().isEmpty())
        trusted += QStringLiteral(", 1 to allow");
    const auto line = [](const QString &label, const QString &value) {
        return QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
    };
    return {line(QStringLiteral("Version"), state.value(QStringLiteral("version")).toString()),
            line(QStringLiteral("Service"), QStringLiteral("Running")),
            line(QStringLiteral("Bridge"), bridge), line(QStringLiteral("Trusted origins"), trusted),
            line(QStringLiteral("Showing"), showing)};
}

QVariantList SettingsController::sections() const {
    QVariantList sections;
    for (const Section &section : sectionList())
        sections.append(
            QVariantMap{{QStringLiteral("title"), section.title}, {QStringLiteral("icon"), section.icon}});
    return sections;
}

QVariantList SettingsController::rows() const {
    const bool updates =
        m_updates.state() == UpdateTimer::State::On || m_updates.state() == UpdateTimer::State::Off;
    const QString waiting = m_updates.waiting();
    QVariantList rows;
    for (const Row &row : sectionRows()) {
        QString hint = row.hint;
        if (row.key == QLatin1String("update_now") && !waiting.isEmpty())
            hint = QStringLiteral("Switch to the staged %1 now").arg(waiting);
        else if (row.key == QLatin1String("auto_update") && m_updates.state() == UpdateTimer::State::Missing)
            hint = QStringLiteral("The update timer is not installed here");
        else if (row.key == QLatin1String("auto_update") && m_updates.state() == UpdateTimer::State::Unknown)
            hint =
                QStringLiteral("%1 has not said yet whether the update timer is on").arg(m_updates.manager());
        const bool enabled =
            updates || (row.key != QLatin1String("auto_update") && row.key != QLatin1String("update_now"));
        rows.append(QVariantMap{{QStringLiteral("key"), row.key},
                                {QStringLiteral("label"), row.label},
                                {QStringLiteral("hint"), hint},
                                {QStringLiteral("value"), valueText(row.key)},
                                {QStringLiteral("kind"), row.kind},
                                {QStringLiteral("enabled"), enabled}});
    }
    return rows;
}

QStringList SettingsController::listValues() const {
    const Settings &settings = m_store.settings();
    return currentRow().key == QLatin1String("cameras") ? settings.cameras : settings.trustedOrigins;
}

QVariantList SettingsController::items() const {
    const auto entry = [](const QString &label, bool selected = false, bool destructive = false) {
        return QVariantMap{{QStringLiteral("label"), label},
                           {QStringLiteral("selected"), selected},
                           {QStringLiteral("destructive"), destructive}};
    };
    QVariantList items;
    if (m_page == kChoices) {
        const QString key = currentRow().key;
        const QJsonValue current = values().value(key);
        items.append(
            entry(QStringLiteral("Default: ") + labelOf(key, settingsToJson(Settings()).value(key))));
        for (const QJsonValue &option : optionsOf(key))
            items.append(entry(labelOf(key, option), same(option, current)));
    } else if (m_page == kList) {
        const QStringList list = listValues();
        items.append(entry(currentRow().key == QLatin1String("cameras") ? QStringLiteral("Add a camera…")
                                                                        : QStringLiteral("Add an origin…")));
        for (const QString &value : list)
            items.append(entry(value));
        if (!list.isEmpty())
            items.append(entry(QStringLiteral("Remove all"), false, true));
    } else if (m_page == kConfirm) {
        items.append(entry(QStringLiteral("Cancel")));
        items.append(entry(m_confirmButton, false, true));
        if (!m_confirmOther.isEmpty())
            items.append(entry(m_confirmOther));
    }
    return items;
}

int SettingsController::itemCount() const {
    return static_cast<int>(items().size());
}

QString SettingsController::pageTitle() const {
    if (m_page == kEntry)
        return currentRow().key == QLatin1String("cameras") ? QStringLiteral("Add a camera")
                                                            : QStringLiteral("Add a trusted origin");
    if (m_page == kConfirm)
        return m_confirmQuestion;
    if (m_page == kChoices || m_page == kList)
        return currentRow().label;
    return QString();
}

QString SettingsController::pageHint() const {
    const bool cameras = currentRow().key == QLatin1String("cameras");
    if (m_page == kEntry)
        return cameras
                   ? QStringLiteral(
                         "A Home Assistant camera entity: camera. and lower-case letters, digits or _")
                   : QStringLiteral("Scheme, host and port, nothing after them, e.g. https://ha.local:8123");
    if (m_page == kConfirm && m_confirmAction == QLatin1String("allow_origin"))
        return QStringLiteral("%1 sent a camera. Only allow an address you know: pictures and cameras may "
                              "then come from it.")
            .arg(m_confirmOrigin);
    if (m_page == kConfirm)
        return QStringLiteral("Cancel is selected; choose the other button to go ahead.");
    if (m_page == kList)
        return currentRow().hint + QStringLiteral(" (%1 of %2)")
                                       .arg(listValues().size())
                                       .arg(cameras ? kMaxCameras : kMaxTrustedOrigins);
    if (m_page == kChoices)
        return currentRow().hint;
    return QString();
}

QString SettingsController::editPlaceholder() const {
    return currentRow().key == QLatin1String("cameras") ? QStringLiteral("camera.front_door")
                                                        : QStringLiteral("https://homeassistant.local:8123");
}

QStringList SettingsController::entryButtons() const {
    return {QStringLiteral("Save"), QStringLiteral("Cancel")};
}

int SettingsController::editHints() const {
    const Qt::InputMethodHints common = Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText;
    return static_cast<int>(currentRow().key == QLatin1String("cameras") ? common | Qt::ImhPreferLowercase
                                                                         : common | Qt::ImhUrlCharactersOnly);
}

QString SettingsController::hint() const {
    if (m_page == kSections)
        return QStringLiteral("Up/Down: section   OK or Right: open   Back: close");
    if (m_page == kChoices)
        return QStringLiteral("Up/Down: move   OK: choose   Back: cancel");
    if (m_page == kList)
        return m_item == 0 ? QStringLiteral("Up/Down: move   OK: add   Back: done")
                           : QStringLiteral("Up/Down: move   OK: remove   Back: done");
    if (m_page == kEntry && m_entryButton >= 0)
        return QStringLiteral("Left/Right: choose   OK: %1   Up: text field   Back: cancel")
            .arg(entryButtons().at(m_entryButton).toLower());
    if (m_page == kEntry && m_keyboardShown)
        return m_typed == m_baseline
                   ? QStringLiteral("Type on the on-screen keyboard   Back: hide the keyboard")
                   : QStringLiteral("Type on the on-screen keyboard   Enter: save   Back: hide the keyboard");
    if (m_page == kEntry)
        return m_typed == m_baseline
                   ? QStringLiteral("Type on a keyboard   OK: on-screen keyboard   Down: Save   Back: cancel")
                   : QStringLiteral("Type on a keyboard   OK: save   Down: Save   Back: cancel");
    if (m_page == kConfirm)
        return QStringLiteral("Up/Down: choose   OK: confirm   Back: cancel");
    // A value's default goes with what the keys do.
    const QString key = currentRow().key;
    const QString kind = currentRow().kind;
    const QJsonObject defaults = settingsToJson(Settings());
    const QString suffix = defaults.contains(key) && kind != QLatin1String("list")
                               ? QStringLiteral("   Default: ") + labelOf(key, defaults.value(key))
                               : QString();
    if (kind == QLatin1String("switch"))
        return QStringLiteral("OK: on/off   Left/Right: off/on   Back: sections") + suffix;
    if (kind == QLatin1String("choice"))
        return QStringLiteral("Left/Right: change   OK: all choices   Back: sections") + suffix;
    if (kind == QLatin1String("stepper"))
        return QStringLiteral("Left/Right: change (hold: faster)   OK: all values   Back: sections") + suffix;
    if (kind == QLatin1String("list"))
        return QStringLiteral("OK: open the list   Left or Back: sections");
    return QStringLiteral("OK: do it   Left or Back: sections");
}

bool SettingsController::previewShown() const {
    return m_section <= 1 && (m_page == kSections || m_page == kRows || m_page == kChoices);
}

QRectF SettingsController::previewRect() const {
    const Settings &settings = m_store.settings();
    ShowSpec spec;
    spec.content.type = QStringLiteral("notification");
    spec.position = settings.defaultPosition;
    spec.aspect = QStringLiteral("auto");
    const QSize screen(1920, 1080);
    // The height a notification with a message asks for (TextProvider), at this text size.
    const Placement placement = place(screen, spec, Presentation::Passive, settings.overscan,
                                      static_cast<int>(std::lround(200 * settings.textScale)));
    return QRectF(rectOf(screen, placement));
}

bool SettingsController::updateInfoShown() const {
    // The Updates section.
    return m_section == 3 && (m_page == kSections || m_page == kRows);
}

QVariantList SettingsController::updateInfo() const {
    const UpdateRecord record = m_updates.record();
    const QString waiting = m_updates.waiting();
    QString installed = m_updates.installed();
    if (installed.isEmpty())
        installed = m_service.stateJson().value(QStringLiteral("version")).toString();
    if (m_updates.builtHere())
        installed += QStringLiteral(", built here");
    QString checked = QStringLiteral("Never");
    const QDateTime when = QDateTime::fromString(record.checked, Qt::ISODate);
    if (when.isValid())
        checked = when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) + QStringLiteral(": ") +
                  record.result;
    const auto line = [](const QString &label, const QString &value) {
        return QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
    };
    // A staged release waits for a moment Glance is idle; with the timer off, for Update now.
    QString staged = QStringLiteral("Nothing");
    if (!waiting.isEmpty() && m_updates.state() == UpdateTimer::State::Off)
        staged = waiting + QStringLiteral(", automatic updates are off");
    else if (!waiting.isEmpty())
        staged = waiting + QStringLiteral(", ") +
                 (record.reason.isEmpty() ? QStringLiteral("waiting") : record.reason);
    return {line(QStringLiteral("Installed"), installed), line(QStringLiteral("Staged"), staged),
            line(QStringLiteral("Last check"), checked)};
}

double SettingsController::textScale() const {
    return m_store.settings().textScale;
}

int SettingsController::motionMs() const {
    return motionDuration(m_store.settings().motion);
}

double SettingsController::overscan() const {
    return m_store.settings().overscan;
}

QColor SettingsController::accent() const {
    return QGuiApplication::palette().color(QPalette::Highlight);
}

void SettingsController::setMessage(const QString &message) {
    m_message = message;
    Q_EMIT messageChanged();
}

bool SettingsController::apply(const QJsonObject &changes) {
    // The rows offer only values the loader accepts, so a refusal is not expected; it is shown all
    // the same, and nothing changes.
    const SettingsChange change = changeSettings(m_store.settings(), changes);
    if (!change.ok() || !m_store.save(change.settings)) {
        setMessage(change.ok() ? QStringLiteral("The settings could not be saved") : change.problem);
        return false;
    }
    setMessage(QStringLiteral("Saved"));
    return true;
}

void SettingsController::go(const QString &page, int item) {
    // A message belongs to the page it was said on.
    setMessage(QString());
    // The on-screen keyboard goes with the text entry, and so does the text (a new entry starts
    // empty).
    if (m_keyboardShown)
        showKeyboard(false);
    m_page = page;
    m_item = item;
    m_entryButton = -1;
    m_editStart.clear();
    m_typed.clear();
    m_baseline.clear();
    Q_EMIT itemsChanged();
    Q_EMIT focusChanged();
    Q_EMIT fieldReset();
}

void SettingsController::move(int *index, int delta, int count) {
    *index = qBound(0, *index + delta, count - 1);
    Q_EMIT focusChanged();
}

bool SettingsController::key(int key, bool autoRepeat) {
    if (!autoRepeat)
        m_repeats = 0;
    const int delta = isUp(key) ? -1 : isDown(key) ? 1 : 0;
    const bool sideways = key == Qt::Key_Left || key == Qt::Key_Right;
    const int side = key == Qt::Key_Left ? -1 : 1;
    if (m_page == kSections) {
        if (delta != 0) {
            m_row = 0;
            setMessage(QString());
            move(&m_section, delta, static_cast<int>(sectionList().size()));
            Q_EMIT rowsChanged();
        } else if (isOk(key) || key == Qt::Key_Right) {
            m_row = 0;
            go(kRows);
        } else if (isBack(key)) {
            Q_EMIT closeRequested();
        } else {
            return false;
        }
    } else if (m_page == kRows) {
        const QString kind = currentRow().kind;
        const bool value = kind != QLatin1String("list") && kind != QLatin1String("action");
        if (delta != 0)
            move(&m_row, delta, static_cast<int>(sectionRows().size()));
        else if (sideways && value)
            step(side, autoRepeat);
        else if (isOk(key))
            activateRow();
        else if (isBack(key) || key == Qt::Key_Left)
            go(kSections);
        else
            return false;
    } else if (m_page == kEntry) {
        return entryKey(key);
    } else {
        if (delta != 0 || (sideways && m_page == kConfirm))
            move(&m_item, delta != 0 ? delta : side, itemCount());
        else if (isOk(key))
            chooseItem();
        else if (isBack(key) && m_page == kConfirm)
            go(m_confirmFrom, m_confirmItem);
        else if (isBack(key))
            go(kRows);
        else
            return false;
    }
    return true;
}

// The text entry. On the field: OK (Select) opens or closes the on-screen keyboard; Return or
// Enter does too while the text is as it was when the field got the focus, and saves once it has
// changed (a keyboard's Enter, the on-screen keyboard's Enter); Down or Tab goes to the buttons;
// Back or Escape closes the on-screen keyboard first, then leaves without saving. Every other key
// (letters, Left and Right for the caret, Backspace) is the field's. On the buttons: Left/Right
// (Tab) choose, Up (Backtab) returns to the field, OK presses, Back leaves.
bool SettingsController::entryKey(int key) {
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    const bool back = key == Qt::Key_Escape || key == Qt::Key_Back;
    if (m_entryButton < 0) {
        if (key == Qt::Key_Select || (enter && m_typed == m_baseline))
            showKeyboard(!m_keyboardShown);
        else if (enter)
            save();
        else if (isDown(key) || key == Qt::Key_Tab)
            focusEntry(0);
        else if (back && m_keyboardShown)
            showKeyboard(false);
        else if (back)
            go(kList, m_item);
        else
            return isUp(key);
        return true;
    }
    if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Tab)
        focusEntry(qBound(0, m_entryButton + (key == Qt::Key_Left ? -1 : 1),
                          static_cast<int>(entryButtons().size()) - 1));
    else if (isUp(key) || key == Qt::Key_Backtab)
        focusEntry(-1);
    else if (isOk(key) && m_entryButton == 0)
        save();
    else if (isOk(key) || isBack(key))
        go(kList, m_item);
    else
        return isDown(key);
    return true;
}

void SettingsController::focusEntry(int button) {
    // The on-screen keyboard belongs to the field; the field starts over from its text.
    if (button >= 0 && m_keyboardShown)
        showKeyboard(false);
    m_entryButton = button;
    m_baseline = m_typed;
    Q_EMIT focusChanged();
}

void SettingsController::showKeyboard(bool shown) {
    if (shown)
        QGuiApplication::inputMethod()->show();
    else
        QGuiApplication::inputMethod()->hide();
    setKeyboardShown(shown);
}

void SettingsController::setKeyboardShown(bool shown) {
    if (m_keyboardShown == shown)
        return;
    m_keyboardShown = shown;
    Q_EMIT keyboardChanged();
    Q_EMIT focusChanged();
}

void SettingsController::setKeyboardRect(const QRectF &rect) {
    m_keyboardRect = rect;
    Q_EMIT keyboardChanged();
}

void SettingsController::edited(const QString &text) {
    if (m_page != kEntry)
        return;
    const bool changed = m_typed != m_baseline;
    m_typed = text;
    // OK saves once the text has changed: the hint says so.
    if (changed != (m_typed != m_baseline))
        Q_EMIT focusChanged();
}

void SettingsController::save() {
    // A refused text stays; OK on it unchanged opens the keyboard again.
    if (!submitText(m_typed))
        m_baseline = m_typed;
    Q_EMIT focusChanged();
}

void SettingsController::step(int delta, bool autoRepeat) {
    const QString key = currentRow().key;
    const QString kind = currentRow().kind;
    const QJsonValue current = values().value(key);
    if (kind == QLatin1String("switch")) {
        if (current.toBool() != (delta > 0))
            activateRow();
        return;
    }
    const QList<QJsonValue> options = optionsOf(key);
    const int count = static_cast<int>(options.size());
    if (kind == QLatin1String("choice")) {
        int index = 0;
        while (index < count && !same(options.at(index), current))
            ++index;
        apply({{key, options.at(((index + delta) % count + count) % count)}});
        return;
    }
    // A stepper goes faster while the key is held, and stops at its ends.
    const int stride = autoRepeat ? qMin(1 + m_repeats++ / 4, 5) : 1;
    const double value = current.toDouble();
    int below = 0;
    while (below < count && options.at(below).toDouble() < value - 1e-9)
        ++below;
    const bool exact = below < count && same(options.at(below), current);
    const int target =
        qBound(0, delta > 0 ? (exact ? below : below - 1) + stride : below - stride, count - 1);
    if (!same(options.at(target), current))
        apply({{key, options.at(target)}});
}

void SettingsController::activateRow() {
    const Row row = currentRow();
    if (row.kind == QLatin1String("switch") && row.key == QLatin1String("auto_update")) {
        run(row.key);
    } else if (row.kind == QLatin1String("switch")) {
        apply({{row.key, !values().value(row.key).toBool()}});
    } else if (row.kind == QLatin1String("list")) {
        go(kList);
    } else if (row.kind == QLatin1String("action")) {
        run(row.key);
    } else {
        openChoices();
    }
}

void SettingsController::openChoices() {
    const QString key = currentRow().key;
    const QList<QJsonValue> options = optionsOf(key);
    const QJsonValue current = values().value(key);
    int item = 0;
    for (int i = 0; i < options.size(); ++i) {
        if (same(options.at(i), current))
            item = i + 1;
    }
    go(kChoices, item);
}

void SettingsController::chooseItem() {
    const QString key = currentRow().key;
    if (m_page == kChoices) {
        const QJsonValue value =
            m_item == 0 ? settingsToJson(Settings()).value(key) : optionsOf(key).at(m_item - 1);
        go(kRows);
        apply({{key, value}});
    } else if (m_page == kList) {
        const QStringList list = listValues();
        if (m_item == 0)
            go(kEntry, 0);
        else if (m_item <= list.size())
            ask(QStringLiteral("remove"), QStringLiteral("Remove %1?").arg(list.at(m_item - 1)),
                QStringLiteral("Remove"));
        else
            ask(QStringLiteral("clear"), QStringLiteral("Remove all %1?").arg(currentRow().label.toLower()),
                QStringLiteral("Remove all"));
    } else if (m_item == 0) {
        go(m_confirmFrom, m_confirmItem);
    } else if (m_item == 2) {
        // "Forget this request": the origin stays untrusted and is no longer offered.
        go(kRows);
        m_service.forgetPendingOrigin();
        setMessage(QStringLiteral("Forgot the request from ") + m_confirmOrigin);
    } else {
        confirmed();
    }
}

void SettingsController::ask(const QString &action, const QString &question, const QString &confirm) {
    m_confirmAction = action;
    m_confirmQuestion = question;
    m_confirmButton = confirm;
    m_confirmFrom = m_page;
    m_confirmItem = m_item;
    m_confirmOther =
        action == QLatin1String("allow_origin") ? QStringLiteral("Forget this request") : QString();
    // Cancel first, and focused.
    go(kConfirm, 0);
}

void SettingsController::confirmed() {
    if (m_confirmAction == QLatin1String("allow_origin")) {
        allowOrigin(m_confirmOrigin);
        return;
    }
    const QString key = currentRow().key;
    if (m_confirmAction == QLatin1String("reset_all")) {
        go(kRows);
        if (apply(settingsToJson(Settings())))
            setMessage(QStringLiteral("Every setting is back to its default"));
        return;
    }
    QStringList list = listValues();
    if (m_confirmAction == QLatin1String("remove"))
        list.removeAt(m_confirmItem - 1);
    else
        list.clear();
    // The cursor goes to the entry that took the removed one's place, else to the one before.
    go(kList, qMin(m_confirmItem, static_cast<int>(list.size())));
    apply({{key, QJsonArray::fromStringList(list)}});
}

void SettingsController::allowOrigin(const QString &origin) {
    go(kRows);
    // The same checks as an origin typed in the list.
    QStringList list = m_store.settings().trustedOrigins;
    if (list.size() >= kMaxTrustedOrigins) {
        setMessage(QStringLiteral("The list of trusted origins is full; remove an entry first"));
        return;
    }
    if (!list.contains(origin))
        list.append(origin);
    if (apply({{QStringLiteral("trusted_origins"), QJsonArray::fromStringList(list)}})) {
        // The row went away with the request.
        m_row = 0;
        Q_EMIT focusChanged();
        setMessage(QStringLiteral("Allowed ") + origin);
    }
}

void SettingsController::run(const QString &action) {
    const UpdateTimer::State updates = m_updates.state();
    const bool installed = updates == UpdateTimer::State::On || updates == UpdateTimer::State::Off;
    const QPointer<SettingsController> self(this);
    if (action == QLatin1String("test_notification")) {
        execute(
            {{QStringLiteral("command"), QStringLiteral("show")},
             {QStringLiteral("key"), QStringLiteral("settings-test")},
             {QStringLiteral("content"),
              QJsonObject{{QStringLiteral("type"), QStringLiteral("notification")},
                          {QStringLiteral("title"), QStringLiteral("Test notification")},
                          {QStringLiteral("message"), QStringLiteral("This is how a notification looks.")},
                          {QStringLiteral("icon"), QStringLiteral("preferences-desktop-notification")}}}},
            QStringLiteral("Test notification shown"));
    } else if (action == QLatin1String("tv_controls")) {
        execute({{QStringLiteral("command"), QStringLiteral("open")},
                 {QStringLiteral("experience"), QStringLiteral("tv-controls")}},
                QStringLiteral("TV controls opened"));
    } else if (action == QLatin1String("reset_all")) {
        ask(action, QStringLiteral("Reset every setting?"), QStringLiteral("Reset"));
    } else if (action == QLatin1String("allow_origin")) {
        m_confirmOrigin = m_service.pendingOrigin();
        ask(action, QStringLiteral("Allow this address?"), QStringLiteral("Allow"));
    } else if (!installed) {
        setMessage(QStringLiteral("The nightly update is not installed here"));
    } else if (action == QLatin1String("auto_update")) {
        const bool on = updates != UpdateTimer::State::On;
        m_updates.setEnabled(on, [self, on](bool ok) {
            if (self)
                self->setMessage(!ok  ? QStringLiteral("%1 refused the change").arg(self->m_updates.manager())
                                 : on ? QStringLiteral("The nightly update is on")
                                      : QStringLiteral("The nightly update is off"));
        });
    } else {
        const QString waiting = m_updates.waiting();
        const QString started =
            waiting.isEmpty()
                ? QStringLiteral("Looking for a newer release; Glance restarts if one is installed")
                : QStringLiteral("Switching to %1; Glance restarts").arg(waiting);
        m_updates.updateNow([self, started](bool ok) {
            if (self)
                self->setMessage(ok ? started
                                    : QStringLiteral("%1 refused the update").arg(self->m_updates.manager()));
        });
    }
}

void SettingsController::execute(const QJsonObject &request, const QString &done) {
    QJsonObject command = request;
    command.insert(QStringLiteral("id"),
                   QStringLiteral("settings-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
    // A notification and the TV controls are never forwarded to Home Assistant, so the answer comes
    // at once, while this object exists.
    m_service.execute(
        QJsonDocument(command).toJson(QJsonDocument::Compact), QString(), [this, done](const QString &text) {
            const QJsonObject reply = QJsonDocument::fromJson(text.toUtf8()).object();
            const QString problem =
                reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
            setMessage(reply.value(QStringLiteral("ok")).toBool() ? done
                                                                  : QStringLiteral("Refused: ") + problem);
        });
}

bool SettingsController::submitText(const QString &text) {
    if (m_page != kEntry)
        return false;
    const bool cameras = currentRow().key == QLatin1String("cameras");
    const QString entry = text.trimmed();
    const QString value = cameras ? (isCameraEntity(entry) ? entry : QString()) : normalizeOrigin(entry);
    QStringList list = listValues();
    if (value.isEmpty()) {
        setMessage(cameras ? QStringLiteral("That is not a camera entity, e.g. camera.front_door")
                           : QStringLiteral("That is not an origin, e.g. https://ha.local:8123"));
        return false;
    }
    if (list.contains(value)) {
        setMessage(QStringLiteral("That is on the list already"));
        return false;
    }
    if (list.size() >= (cameras ? kMaxCameras : kMaxTrustedOrigins)) {
        setMessage(QStringLiteral("The list is full; remove an entry first"));
        return false;
    }
    list.append(value);
    if (!apply({{currentRow().key, QJsonArray::fromStringList(list)}}))
        return false;
    go(kList, static_cast<int>(list.size()));
    setMessage(QStringLiteral("Added ") + value);
    return true;
}

} // namespace glance
