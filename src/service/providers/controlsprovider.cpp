#include "controlsprovider.h"

#include "controlsbackend.h"

#include <QPointer>

namespace glance {

namespace {

QVariantMap itemMap(const ControlItem &item, bool group) {
    return {{QStringLiteral("id"), item.id},         {QStringLiteral("label"), item.label},
            {QStringLiteral("icon"), item.icon},     {QStringLiteral("enabled"), item.enabled},
            {QStringLiteral("reason"), item.reason}, {QStringLiteral("active"), item.active},
            {QStringLiteral("group"), group}};
}

bool isOk(int key) {
    return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Select;
}

bool isArrow(int key) {
    return key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right;
}

bool isBack(int key) {
    return key == Qt::Key_Escape || key == Qt::Key_Back;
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

void ControlsProvider::setScreen(const QSize &screen, double overscan) {
    m_layout = menuLayout(screen, overscan);
    place(m_focus);
}

const QList<ControlItem> &ControlsProvider::level() const {
    return m_group >= 0 ? m_menu.at(m_group).children : m_top;
}

int ControlsProvider::index() const {
    return gridIndex(static_cast<int>(level().size()), kMenuColumns, m_focus);
}

void ControlsProvider::rebuild() {
    m_menu = buildMenu(m_context.controls->input());
    m_top.clear();
    for (const MenuTile &tile : std::as_const(m_menu))
        m_top.append(tile.item);
    // The open group lost its last tile (the applications went away): back to the first level.
    if (m_group >= 0 && m_menu.at(m_group).children.isEmpty()) {
        m_group = -1;
        m_firstRow = 0;
        m_focus = m_topFocus;
    }
    // Tiles come and go with the bridge's status; the focus stays inside them, and until the person
    // moves it, it is on the first tile that does something.
    place(m_moved ? m_focus : gridFocusAt(kMenuColumns, firstEnabled(level())));
}

void ControlsProvider::place(GridFocus focus) {
    const int count = static_cast<int>(level().size());
    m_focus = moveGridFocus(count, kMenuColumns, focus, 0);
    const int rows = (count + kMenuColumns - 1) / kMenuColumns;
    m_firstRow = firstVisibleRow(rows, m_layout.rowsFit, m_focus.row, m_firstRow);
    Q_EMIT changed();
}

QVariantList ControlsProvider::tiles() const {
    QVariantList tiles;
    const QList<ControlItem> &items = level();
    const qsizetype first = static_cast<qsizetype>(m_firstRow) * kMenuColumns;
    const qsizetype end = qMin(items.size(), first + static_cast<qsizetype>(m_layout.rowsFit) * kMenuColumns);
    for (qsizetype i = first; i < end; ++i)
        tiles.append(itemMap(items.at(i), m_group < 0 && m_menu.at(i).group()));
    return tiles;
}

int ControlsProvider::focusIndex() const {
    return index() - m_firstRow * kMenuColumns;
}

bool ControlsProvider::moreBelow() const {
    return (m_firstRow + m_layout.rowsFit) * kMenuColumns < level().size();
}

QString ControlsProvider::title() const {
    return m_group >= 0 ? m_menu.at(m_group).item.label : QStringLiteral("Quick menu");
}

QString ControlsProvider::nowPlaying() const {
    return m_context.controls ? nowPlayingText(m_context.controls->input()) : QString();
}

QString ControlsProvider::hint() const {
    if (!m_message.isEmpty())
        return m_message;
    const QList<ControlItem> &items = level();
    const QString reason = items.isEmpty() ? QString() : items.at(index()).reason;
    if (reason.isEmpty() && m_group >= 0)
        return QStringLiteral("Back returns to the quick menu");
    return reason;
}

QVariantMap ControlsProvider::metrics() const {
    return {{QStringLiteral("padding"), m_layout.padding},
            {QStringLiteral("headerHeight"), m_layout.headerHeight},
            {QStringLiteral("footerHeight"), m_layout.footerHeight},
            {QStringLiteral("spacing"), m_layout.spacing},
            {QStringLiteral("tileWidth"), m_layout.tileWidth},
            {QStringLiteral("tileHeight"), m_layout.tileHeight},
            {QStringLiteral("gap"), m_layout.gap},
            {QStringLiteral("columns"), m_layout.columns},
            {QStringLiteral("scale"), m_layout.scale}};
}

bool ControlsProvider::handleKey(int key) {
    if (m_menu.isEmpty())
        return false;
    m_moved = true;
    if (isArrow(key)) {
        m_message.clear();
        place(moveGridFocus(static_cast<int>(level().size()), kMenuColumns, m_focus, key));
        return true;
    }
    if (isBack(key)) {
        // On the first level Back closes the menu (the window's way back); here it goes up.
        if (m_group < 0)
            return false;
        m_group = -1;
        m_firstRow = 0;
        m_message.clear();
        place(m_topFocus);
        return true;
    }
    if (!isOk(key))
        return false;
    const int current = index();
    if (m_group < 0 && m_menu.at(current).group()) {
        // A disabled group shows its reason; OK on it does nothing.
        if (!m_menu.at(current).item.enabled)
            return true;
        m_topFocus = m_focus;
        m_group = current;
        m_firstRow = 0;
        m_message.clear();
        place(gridFocusAt(kMenuColumns, firstEnabled(level())));
        return true;
    }
    activate(level().at(current).id);
    return true;
}

void ControlsProvider::setMessage(const QString &message) {
    if (message == m_message)
        return;
    m_message = message;
    Q_EMIT changed();
}

void ControlsProvider::activate(const QString &itemId) {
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
