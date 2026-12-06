#include "settingswindow.h"

#include "iconimages.h"
#include "lockmonitor.h"
#include "logging.h"
#include "provider.h"
#include "updatetimer.h"

#include <QQmlEngine>
#include <QQuickView>

namespace glance {

SettingsWindow::SettingsWindow(SettingsStore &store, GlanceService &service, BridgeClient &bridge,
                               UpdateTimer &updates, LockMonitor &lock, QObject *parent)
    : QObject(parent), m_store(store), m_service(service), m_bridge(bridge), m_updates(updates),
      m_lock(lock) {
    connect(&m_lock, &LockMonitor::lockedChanged, this, [this](bool locked) {
        if (locked)
            close();
    });
}

SettingsWindow::~SettingsWindow() {
    close();
}

bool SettingsWindow::open() {
    if (m_lock.locked()) {
        qCInfo(lcService) << "not opening the settings while the session is locked";
        return false;
    }
    if (m_view) {
        m_view->raise();
        m_view->requestActivate();
        return true;
    }
    // Whether the nightly update is on may have changed since the last time.
    m_updates.refresh();
    m_model = std::make_unique<SettingsController>(m_store, m_service, m_bridge, m_updates);
    // Closing from inside a key handler of the view: the view goes once the handler is done.
    connect(m_model.get(), &SettingsController::closeRequested, this, &SettingsWindow::close,
            Qt::QueuedConnection);
    m_view = new QQuickView;
    m_view->setTitle(QStringLiteral("Glance Settings"));
    m_view->setColor(QColor(0x0d, 0x10, 0x16));
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    m_view->engine()->addImageProvider(QStringLiteral("icon"), new IconImages);
    m_view->setInitialProperties(
        {{QStringLiteral("settings"), QVariant::fromValue<QObject *>(m_model.get())}});
    m_view->setSource(viewUrl(QStringLiteral("Settings.qml")));
    m_view->showFullScreen();
    m_view->requestActivate();
    qCInfo(lcService) << "settings shown";
    Q_EMIT openChanged(true);
    return true;
}

void SettingsWindow::close() {
    if (!m_view)
        return;
    delete m_view;
    m_view = nullptr;
    m_model.reset();
    qCInfo(lcService) << "settings closed";
    Q_EMIT openChanged(false);
}

} // namespace glance
