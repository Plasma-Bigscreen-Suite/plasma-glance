// SIGTERM and SIGINT end the event loop cleanly (self-pipe), so systemd stops are orderly.
#pragma once

#include <QObject>

class QSocketNotifier;

namespace glance {

class UnixSignals : public QObject {
    Q_OBJECT

public:
    explicit UnixSignals(QObject *parent = nullptr);
    ~UnixSignals() override;

Q_SIGNALS:
    void quitRequested();

private:
    QSocketNotifier *m_notifier = nullptr;
};

} // namespace glance
