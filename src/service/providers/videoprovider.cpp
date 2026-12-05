#include "videoprovider.h"

#include "media/mediabackend.h"

#include <QVideoFrame>

namespace glance {

VideoProvider::VideoProvider(const Content &content, bool wantsSound, const ProviderContext &context,
                             QObject *parent)
    : ContentProvider(parent), m_content(content), m_wantsSound(wantsSound), m_context(context) {
    connect(&m_frames, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        if (m_sink)
            m_sink->setVideoFrame(frame);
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
    m_backend->play(m_content.url, &m_frames, m_muted);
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
