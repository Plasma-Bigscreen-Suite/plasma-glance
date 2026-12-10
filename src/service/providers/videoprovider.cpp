#include "videoprovider.h"

#include "cards.h"
#include "media/mediabackend.h"

#include <QVideoFrame>

namespace glance {

namespace {

// How long the bar stays after a key while the video plays.
constexpr int kControlsVisibleMs = 3000;

} // namespace

VideoProvider::VideoProvider(const Content &content, bool wantsSound, const ProviderContext &context,
                             QObject *parent)
    : ContentProvider(parent), m_content(content), m_wantsSound(wantsSound), m_context(context) {
    connect(&m_frames, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        if (m_sink)
            m_sink->setVideoFrame(frame);
    });
    m_hideControls.setSingleShot(true);
    m_hideControls.setInterval(kControlsVisibleMs);
    connect(&m_hideControls, &QTimer::timeout, this, [this] {
        m_controlsVisible = m_paused;
        Q_EMIT controlsChanged();
    });
}

QUrl VideoProvider::view() const {
    return viewUrl(QStringLiteral("VideoView.qml"));
}

void VideoProvider::setSink(QVideoSink *sink) {
    if (sink == m_sink)
        return;
    m_sink = sink;
    Q_EMIT sinkChanged();
}

void VideoProvider::start() {
    m_backend = m_context.media(this);
    connect(m_backend, &MediaBackend::firstFrame, this, [this] { setStatus(QStringLiteral("ready")); });
    connect(m_backend, &MediaBackend::failed, this,
            [this] { setStatus(QStringLiteral("error"), QStringLiteral("The video could not be played")); });
    // A person watched it to the end: close it as they would.
    connect(m_backend, &MediaBackend::ended, this,
            [this] { m_context.execute({{QStringLiteral("command"), QStringLiteral("dismiss")}}); });
    connect(m_backend, &MediaBackend::progress, this, [this](qint64 position, qint64 duration) {
        m_positionMs = position;
        m_durationMs = duration;
        Q_EMIT controlsChanged();
    });
    m_backend->play(m_content.url, &m_frames, m_muted);
}

bool VideoProvider::handleKey(int key) {
    if (!m_backend)
        return false;
    switch (videoKey(key)) {
    case VideoKey::TogglePause:
        m_paused = !m_paused;
        m_backend->setPaused(m_paused);
        break;
    case VideoKey::SeekBack:
        m_backend->seekBy(-kVideoSeekMs);
        break;
    case VideoKey::SeekForward:
        m_backend->seekBy(kVideoSeekMs);
        break;
    case VideoKey::None:
        return false;
    }
    m_controlsVisible = true;
    m_hideControls.start();
    Q_EMIT controlsChanged();
    return true;
}

QString VideoProvider::stateIcon() const {
    return m_paused ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start");
}

QString VideoProvider::timeText() const {
    const QString position = clockText(m_positionMs / 1000);
    return m_durationMs > 0 ? position + QStringLiteral(" / ") + clockText(m_durationMs / 1000) : position;
}

double VideoProvider::progress() const {
    return m_durationMs > 0 ? qBound(0.0, double(m_positionMs) / double(m_durationMs), 1.0) : 0.0;
}

void VideoProvider::stop() {
    if (m_backend)
        m_backend->stop();
}

void VideoProvider::setPresentation(Presentation presentation) {
    m_muted = !(m_wantsSound && presentation == Presentation::Fullscreen);
    if (m_backend)
        m_backend->setMuted(m_muted);
}

} // namespace glance
