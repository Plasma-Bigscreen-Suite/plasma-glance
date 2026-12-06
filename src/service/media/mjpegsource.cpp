#include "mjpegsource.h"

#include "httpfetch.h"
#include "providers/pictureprovider.h"

#include <QImage>

namespace glance {

MjpegSource::MjpegSource(QNetworkAccessManager *network, const QUrl &url, const QStringList &trustedOrigins,
                         QObject *parent)
    : FrameSource(parent), m_fetch(new HttpFetch(network, this)), m_url(url), m_trusted(trustedOrigins) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(QStringLiteral("timeout")); });
    connect(m_fetch, &HttpFetch::response, this, &MjpegSource::onResponse);
    connect(m_fetch, &HttpFetch::data, this, &MjpegSource::onData);
    connect(m_fetch, &HttpFetch::failed, this, &MjpegSource::fail);
}

void MjpegSource::setTimeouts(int firstPartMs, int stallMs) {
    m_firstPartMs = firstPartMs;
    m_stallMs = stallMs;
}

void MjpegSource::start(QVideoSink *sink) {
    m_sink = sink;
    m_parser.reset();
    m_timeout.start(m_firstPartMs);
    m_fetch->stream(m_url, m_trusted);
}

void MjpegSource::stop() {
    m_timeout.stop();
    m_fetch->abort();
}

void MjpegSource::onResponse(const QByteArray &contentType) {
    const QByteArray boundary = MjpegParser::boundaryFrom(contentType);
    if (boundary.isEmpty()) {
        fail(QStringLiteral("decode"));
        return;
    }
    m_parser = std::make_unique<MjpegParser>(boundary);
}

void MjpegSource::onData(const QByteArray &chunk) {
    if (!m_parser->feed(chunk)) {
        fail(QStringLiteral("decode"));
        return;
    }
    for (const QByteArray &part : m_parser->takeParts()) {
        const QImage image = QImage::fromData(part, "JPEG");
        if (image.isNull()) {
            fail(QStringLiteral("decode"));
            return;
        }
        pushImage(m_sink, image);
        m_timeout.start(m_stallMs);
        Q_EMIT frame();
    }
}

void MjpegSource::fail(const QString &reason) {
    stop();
    Q_EMIT failed(reason);
}

} // namespace glance
