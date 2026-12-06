// An HLS stream through the media backend. Fails without a first picture in 8 s, on a backend
// error and at the end of the stream (a live camera never ends).
#pragma once

#include "framesource.h"

#include <QTimer>
#include <QUrl>

namespace glance {

class MediaBackend;

inline constexpr int kFirstFrameTimeoutMs = 8000;

class HlsSource : public FrameSource {
    Q_OBJECT

public:
    // `backend` may be null (a build or test without a player): the source then fails at once.
    HlsSource(MediaBackend *backend, const QUrl &url, bool muted,
              int firstFrameTimeoutMs = kFirstFrameTimeoutMs, QObject *parent = nullptr);

    void start(QVideoSink *sink) override;
    void stop() override;
    void setMuted(bool muted) override;

private:
    void fail(const QString &reason);

    MediaBackend *m_backend;
    QUrl m_url;
    bool m_muted;
    QTimer m_timeout;
};

} // namespace glance
