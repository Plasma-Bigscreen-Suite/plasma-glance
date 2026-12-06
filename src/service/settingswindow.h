// The settings window: an ordinary fullscreen window (not a layer-shell surface), one at a time,
// opened through org.bigscreen.Glance.Local OpenSettings (the command line's `settings` and the
// "Glance Settings" launcher entry), never while the session is locked, and closed by Back at its
// top level or by the lock.
#pragma once

#include "settingscontroller.h"

#include <QObject>

#include <memory>

class QQuickView;
class QWindow;

namespace glance {

class LockMonitor;

class SettingsWindow : public QObject {
    Q_OBJECT

public:
    SettingsWindow(SettingsStore &store, GlanceService &service, BridgeClient &bridge, UpdateTimer &updates,
                   LockMonitor &lock, QObject *parent = nullptr);
    ~SettingsWindow() override;

    // Shows the window, or raises the one that is open. false while the session is locked.
    bool open();
    void close();

    QQuickView *view() const { return m_view; }
    SettingsController *model() const { return m_model.get(); }

Q_SIGNALS:
    void openChanged(bool open);

private:
    SettingsStore &m_store;
    GlanceService &m_service;
    BridgeClient &m_bridge;
    UpdateTimer &m_updates;
    LockMonitor &m_lock;
    std::unique_ptr<SettingsController> m_model;
    QQuickView *m_view = nullptr;
};

} // namespace glance
