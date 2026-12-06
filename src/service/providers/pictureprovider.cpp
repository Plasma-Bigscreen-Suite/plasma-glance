#include "pictureprovider.h"

#include "media/httpfetch.h"
#include "settingsstore.h"

#include <QVideoFrame>

namespace glance {

void pushImage(QVideoSink *sink, const QImage &image) {
    if (sink && !image.isNull())
        sink->setVideoFrame(QVideoFrame(image));
}

PictureProvider::PictureProvider(const Content &content, QNetworkAccessManager *network,
                                 const SettingsStore *settings, QObject *parent)
    : ContentProvider(parent), m_content(content), m_settings(settings),
      m_fetch(new HttpFetch(network, this)) {
    connect(m_fetch, &HttpFetch::finished, this, &PictureProvider::show);
    connect(m_fetch, &HttpFetch::failed, this, [this] {
        setStatus(QStringLiteral("error"), QStringLiteral("The picture could not be loaded"));
    });
}

QUrl PictureProvider::view() const {
    return viewUrl(QStringLiteral("PictureView.qml"));
}

void PictureProvider::start() {
    m_fetch->get(m_content.url, m_settings->settings().trustedOrigins);
}

void PictureProvider::stop() {
    m_fetch->abort();
}

void PictureProvider::setSink(QVideoSink *sink) {
    if (sink == m_sink)
        return;
    m_sink = sink;
    Q_EMIT sinkChanged();
    push();
}

void PictureProvider::show(const QByteArray &bytes) {
    m_image = QImage::fromData(bytes);
    if (m_image.isNull()) {
        setStatus(QStringLiteral("error"), QStringLiteral("The picture could not be loaded"));
        return;
    }
    push();
    setStatus(QStringLiteral("ready"));
}

void PictureProvider::push() {
    pushImage(m_sink, m_image);
}

} // namespace glance
