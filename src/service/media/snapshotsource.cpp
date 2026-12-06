#include "snapshotsource.h"

#include "httpfetch.h"
#include "providers/pictureprovider.h"

#include <QImage>

namespace glance {

SnapshotSource::SnapshotSource(QNetworkAccessManager *network, const QUrl &url,
                               const QStringList &trustedOrigins, int intervalMs, QObject *parent)
    : FrameSource(parent), m_fetch(new HttpFetch(network, this)), m_url(url), m_trusted(trustedOrigins) {
    m_next.setSingleShot(true);
    m_next.setInterval(intervalMs);
    connect(&m_next, &QTimer::timeout, this, &SnapshotSource::fetch);
    connect(m_fetch, &HttpFetch::finished, this, &SnapshotSource::onBody);
    connect(m_fetch, &HttpFetch::failed, this, &SnapshotSource::onFailure);
}

void SnapshotSource::start(QVideoSink *sink) {
    m_sink = sink;
    m_failures = 0;
    fetch();
}

void SnapshotSource::stop() {
    m_next.stop();
    m_fetch->abort();
}

void SnapshotSource::fetch() {
    m_fetch->get(m_url, m_trusted);
}

void SnapshotSource::onBody(const QByteArray &body) {
    const QImage image = QImage::fromData(body);
    if (image.isNull()) {
        onFailure(QStringLiteral("decode"));
        return;
    }
    m_failures = 0;
    pushImage(m_sink, image);
    m_next.start();
    Q_EMIT frame();
}

void SnapshotSource::onFailure(const QString &reason) {
    if (++m_failures >= 2) {
        stop();
        Q_EMIT failed(reason);
        return;
    }
    m_next.start();
}

} // namespace glance
