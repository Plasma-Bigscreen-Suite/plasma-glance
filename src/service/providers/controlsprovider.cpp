#include "controlsprovider.h"

#include "controlsbackend.h"

#include <QPointer>

namespace glance {

namespace {

QVariantMap itemMap(const ControlItem &item) {
    return {{QStringLiteral("id"), item.id},         {QStringLiteral("label"), item.label},
            {QStringLiteral("icon"), item.icon},     {QStringLiteral("enabled"), item.enabled},
            {QStringLiteral("reason"), item.reason}, {QStringLiteral("active"), item.active}};
}

bool isOk(int key) {
    return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Select;
}

bool isArrow(int key) {
    return key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right;
}

QJsonObject dismiss() {
    return {{QStringLiteral("command"), QStringLiteral("dismiss")}};
}

} // namespace

ControlsProvider::ControlsProvider(const ProviderContext &context, QObject *parent)
    : ContentProvider(parent), m_context(context) {}

QUrl ControlsProvider::view() const {
    return viewUrl(QStringLiteral("ControlsView.qml"));
}

void ControlsProvider::start() {
    if (!m_context.controls) {
        setStatus(QStringLiteral("error"), QStringLiteral("The TV controls are not available"));
        return;
    }
    connect(m_context.controls, &ControlsBackend::changed, this, &ControlsProvider::rebuild);
    m_context.controls->setActive(true);
    rebuild();
    setStatus(QStringLiteral("ready"));
}

void ControlsProvider::stop() {
    if (!m_context.controls)
        return;
    disconnect(m_context.controls, nullptr, this, nullptr);
    m_context.controls->setActive(false);
}

void ControlsProvider::rebuild() {
    m_rows = buildControls(m_context.controls->input());
    Q_EMIT rowsChanged();
    // Rows come and go with the bridge's status; the focus stays inside them.
    setFocus(moveFocus(m_rows, m_focus, 0));
}

QVariantList ControlsProvider::rows() const {
    QVariantList rows;
    for (const ControlRow &row : m_rows) {
        QVariantList items;
        for (const ControlItem &item : row.items)
            items.append(itemMap(item));
        rows.append(QVariantMap{{QStringLiteral("id"), row.id},
                                {QStringLiteral("title"), row.title},
                                {QStringLiteral("items"), items}});
    }
    return rows;
}

QString ControlsProvider::nowPlaying() const {
    return m_context.controls ? nowPlayingText(m_context.controls->input()) : QString();
}

bool ControlsProvider::handleKey(int key) {
    if (m_rows.isEmpty())
        return false;
    if (isArrow(key)) {
        setFocus(moveFocus(m_rows, m_focus, key));
        return true;
    }
    if (isOk(key)) {
        activate();
        return true;
    }
    return false;
}

void ControlsProvider::setFocus(Focus focus) {
    if (focus == m_focus)
        return;
    m_focus = focus;
    Q_EMIT focusChanged();
}

void ControlsProvider::setMessage(const QString &message) {
    if (message == m_message)
        return;
    m_message = message;
    Q_EMIT messageChanged();
}

void ControlsProvider::activate() {
    const QString itemId = m_rows.at(m_focus.row).items.at(m_focus.column).id;
    const ControlAction action = actionFor(m_context.controls->input(), itemId);
    // A disabled item shows its reason; OK on it does nothing.
    if (action.kind == ControlAction::None)
        return;
    setMessage(QString());
    // Closing the panel removes this provider: keep what is needed afterwards.
    const auto execute = m_context.execute;
    ControlsBackend *controls = m_context.controls;
    switch (action.kind) {
    case ControlAction::OpenCamera:
        execute(dismiss());
        execute({{QStringLiteral("command"), QStringLiteral("open")},
                 {QStringLiteral("experience"), QStringLiteral("camera")},
                 {QStringLiteral("params"), QJsonObject{{QStringLiteral("entity"), action.entity}}}});
        return;
    case ControlAction::AmbientStart:
        execute(dismiss());
        controls->run(action, [](const std::optional<Error> &) {});
        return;
    default:
        break;
    }
    const QPointer<ControlsProvider> self(this);
    const bool closes = action.closesPanel;
    controls->run(action, [self, closes, execute](const std::optional<Error> &error) {
        if (!self)
            return;
        if (error) {
            QString text = error->message;
            if (!text.isEmpty())
                text[0] = text.at(0).toUpper();
            self->setMessage(text);
            return;
        }
        if (closes)
            execute(dismiss());
    });
}

} // namespace glance
