#include "cameraprovider.h"

#include "geometry.h"
#include "logging.h"
#include "media/hlssource.h"
#include "media/mediabackend.h"
#include "media/mjpegsource.h"
#include "media/snapshotsource.h"
#include "settingsstore.h"

#include <QVideoFrame>

namespace glance {

CameraProvider::CameraProvider(const Camera &camera, bool wantsSound, const ProviderContext &context,
                               QObject *parent, bool fitted)
    : ContentProvider(parent), m_camera(camera), m_wantsSound(wantsSound), m_context(context),
      m_plan(camera.sources), m_fitted(fitted) {
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &CameraProvider::startCurrent);
    connect(&m_frames, &QVideoSink::videoFrameChanged, this, &CameraProvider::onPicture);
}

qint64 CameraProvider::now() const {
    return m_context.clock ? m_context.clock() : 0;
}

void CameraProvider::onPicture(const QVideoFrame &frame) {
    if (m_sink)
        m_sink->setVideoFrame(frame);
    if (!frame.isValid())
        return;
    m_lastPictureAt = now();
    const QSize seen =
        displaySize(frame.size(), frame.surfaceFormat().viewport(), static_cast<int>(frame.rotation()));
    if (seen == m_pictureSize)
        return;
    m_pictureSize = seen;
    Q_EMIT pictureSizeChanged();
}

void CameraProvider::setScreen(const QSize &screen, double overscan) {
    Q_UNUSED(overscan);
    m_screen = screen;
    updateLayout();
}

void CameraProvider::updateLayout() {
    const int height = m_fitted && !m_screen.isEmpty()
                           ? cameraTitleHeight(m_screen, !m_camera.title.isEmpty(), m_presentation)
                           : 0;
    if (height == m_titleHeight)
        return;
    m_titleHeight = height;
    Q_EMIT layoutChanged();
}

CameraProvider::~CameraProvider() {
    release();
}

QUrl CameraProvider::view() const {
    return viewUrl(QStringLiteral("CameraView.qml"));
}

void CameraProvider::setSink(QVideoSink *sink) {
    if (sink == m_sink)
        return;
    m_sink = sink;
    Q_EMIT sinkChanged();
    if (m_sink && m_frames.videoFrame().isValid())
        m_sink->setVideoFrame(m_frames.videoFrame());
}

void CameraProvider::start() {
    m_startedAt = m_lastPictureAt = now();
    if (!m_plan.current()) {
        setStatus(QStringLiteral("error"), QStringLiteral("The camera is not reachable"));
        return;
    }
    startCurrent();
}

void CameraProvider::stop() {
    m_retry.stop();
    release();
}

void CameraProvider::setPresentation(Presentation presentation) {
    // Sound only when asked for and the camera fills the screen.
    m_muted = !(m_wantsSound && presentation == Presentation::Fullscreen);
    if (m_source)
        m_source->setMuted(m_muted);
    m_presentation = presentation;
    updateLayout();
}

QString CameraProvider::currentKind() const {
    return m_source ? m_plan.current()->kind : QString();
}

void CameraProvider::release() {
    if (m_source) {
        m_source->disconnect(this);
        m_source->stop();
        m_source->deleteLater();
        m_source = nullptr;
    }
    if (m_backend) {
        m_backend->deleteLater();
        m_backend = nullptr;
    }
}

void CameraProvider::startCurrent() {
    const CameraSource &source = *m_plan.current();
    m_delivered = false;
    const QStringList trusted = m_context.settings->settings().trustedOrigins;
    if (source.kind == QLatin1String("hls")) {
        m_backend = m_context.media ? m_context.media(this) : nullptr;
        m_source = new HlsSource(m_backend, source.url, m_muted, scaleDelay(kFirstFrameTimeoutMs), this);
    } else if (source.kind == QLatin1String("mjpeg")) {
        auto *mjpeg = new MjpegSource(m_context.network, source.url, trusted, this);
        mjpeg->setTimeouts(scaleDelay(kFirstPartTimeoutMs), scaleDelay(kStallTimeoutMs));
        m_source = mjpeg;
    } else {
        m_source = new SnapshotSource(m_context.network, source.url, trusted,
                                      scaleDelay(m_camera.snapshotInterval * 1000), this);
    }
    connect(m_source, &FrameSource::frame, this, &CameraProvider::onFrame);
    connect(m_source, &FrameSource::failed, this, &CameraProvider::onFailed);
    qCInfo(lcMedia) << "camera source" << source.kind;
    m_source->start(&m_frames);
}

void CameraProvider::onFrame() {
    if (m_delivered)
        return;
    // The first picture of this source.
    m_delivered = true;
    m_shown = true;
    m_plan.succeeded();
    m_roundFailures = m_roundRefusals = 0;
    setStatus(QStringLiteral("ready"));
}

void CameraProvider::onFailed(const QString &reason) {
    qCInfo(lcMedia) << "camera source" << m_plan.current()->kind << "failed:" << reason;
    release();
    static const QStringList refusals{QStringLiteral("http_401"), QStringLiteral("http_403"),
                                      QStringLiteral("http_410")};
    ++m_roundFailures;
    if (refusals.contains(reason))
        ++m_roundRefusals;
    const int wait = m_plan.failed();
    if (wait > 0 && now() - m_lastPictureAt >= kCameraGiveUpMs) {
        // A whole round failed and nothing came for long: the camera is gone. Its overlay must not
        // stay up for ever, also when it was shown until dismissed.
        qCInfo(lcMedia) << "camera gave up";
        setStatus(QStringLiteral("error"), QStringLiteral("The camera is not reachable"));
        Q_EMIT gaveUp();
        return;
    }
    if (wait > 0) {
        // A whole round failed. Every URL refused, or the overlay has been up long enough for
        // signed URLs to run out: ask for new ones (the service decides whether it may).
        const bool expired =
            m_roundRefusals == m_roundFailures || now() - m_startedAt >= kSignedUrlsSuspectMs;
        m_roundFailures = m_roundRefusals = 0;
        if (expired)
            Q_EMIT sourcesExpired();
    }
    // Nothing on screen yet and a whole round failed: say so while waiting; a picture once shown
    // stays up instead.
    if (wait > 0 && !m_shown)
        setStatus(QStringLiteral("error"), QStringLiteral("The camera is not reachable"));
    m_retry.start(scaleDelay(wait));
}

} // namespace glance
