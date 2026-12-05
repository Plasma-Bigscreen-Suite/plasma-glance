// Where a camera's pictures come from: a stream, an MJPEG feed or snapshots. Every source writes
// into a video sink, one path for stills and decoded video.
#pragma once

#include <QObject>
#include <QString>

class QVideoSink;

namespace glance {

class FrameSource : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    // Begins delivering pictures into `sink`.
    virtual void start(QVideoSink *sink) = 0;
    // Releases the network and players; emits nothing afterwards.
    virtual void stop() = 0;
    // Only streams have sound.
    virtual void setMuted(bool muted) { Q_UNUSED(muted); }

Q_SIGNALS:
    // A picture was delivered.
    void frame();
    // The source gave up: http_<status>, timeout, truncated, decode, ended, network, redirect,
    // too_large, unsupported.
    void failed(const QString &reason);
};

} // namespace glance
