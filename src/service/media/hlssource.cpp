#include "hlssource.h"

#include "mediabackend.h"

namespace glance {

HlsSource::HlsSource(MediaBackend *backend, const QUrl &url, bool muted, int firstFrameTimeoutMs,
                     QObject *parent)
    : FrameSource(parent), m_backend(backend), m_url(url), m_muted(muted),
      m_firstFrameMs(firstFrameTimeoutMs) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(QStringLiteral("timeout")); });
    if (!m_backend)
        return;
    connect(m_backend, &MediaBackend::firstFrame, this, [this] {
        m_playing = true;
        m_timeout.start(m_stallMs);
        Q_EMIT frame();
    });
    connect(m_backend, &MediaBackend::progress, this, [this] {
        if (m_playing)
            m_timeout.start(m_stallMs);
    });
    connect(m_backend, &MediaBackend::failed, this, &HlsSource::fail);
    connect(m_backend, &MediaBackend::ended, this, [this] { fail(QStringLiteral("ended")); });
}

void HlsSource::start(QVideoSink *sink) {
    if (!m_backend) {
        // Queued, so the caller has finished starting before it hears of the failure.
        QMetaObject::invokeMethod(
            this, [this] { Q_EMIT failed(QStringLiteral("unsupported")); }, Qt::QueuedConnection);
        return;
    }
    m_playing = false;
    m_timeout.start(m_firstFrameMs);
    m_backend->play(m_url, sink, m_muted);
}

void HlsSource::stop() {
    m_playing = false;
    m_timeout.stop();
    if (m_backend)
        m_backend->stop();
}

void HlsSource::setMuted(bool muted) {
    m_muted = muted;
    if (m_backend)
        m_backend->setMuted(muted);
}

void HlsSource::fail(const QString &reason) {
    stop();
    Q_EMIT failed(reason);
}

} // namespace glance
