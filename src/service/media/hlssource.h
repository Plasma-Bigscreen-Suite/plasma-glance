// An HLS stream through the media backend. Fails without a first picture in 8 s, when the playback
// stops moving for 15 s after it, on a backend error and at the end of the stream (a live camera
// never ends).
#pragma once

#include "framesource.h"

#include <QTimer>
#include <QUrl>

namespace glance {

class MediaBackend;

inline constexpr int kFirstFrameTimeoutMs = 8000;
// A camera or server that stops answering leaves the player waiting without an error: no progress
// for this long after the first picture is a failure.
inline constexpr int kHlsStallTimeoutMs = 15000;

class HlsSource : public FrameSource {
    Q_OBJECT

public:
    // `backend` may be null (a build or test without a player): the source then fails at once.
    HlsSource(MediaBackend *backend, const QUrl &url, bool muted,
              int firstFrameTimeoutMs = kFirstFrameTimeoutMs, QObject *parent = nullptr);

    void start(QVideoSink *sink) override;
    void stop() override;
    void setMuted(bool muted) override;
    void setStallTimeout(int ms) { m_stallMs = ms; }

private:
    void fail(const QString &reason);

    MediaBackend *m_backend;
    QUrl m_url;
    bool m_muted;
    int m_firstFrameMs;
    int m_stallMs = kHlsStallTimeoutMs;
    // The first picture came: the timeout is the stall limit.
    bool m_playing = false;
    QTimer m_timeout;
};

} // namespace glance
