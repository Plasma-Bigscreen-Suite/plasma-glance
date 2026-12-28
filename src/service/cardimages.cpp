#include "cardimages.h"

#include "media/httpfetch.h"
#include "settingsstore.h"
#include "urls.h"

#include <QBuffer>
#include <QFutureWatcher>
#include <QImageReader>
#include <QPromise>
#include <QThreadPool>

namespace glance {

namespace {

// Only these are ever given to a decoder, each to its own: no SVG and nothing else that is more than
// pixels.
QByteArray rasterFormat(const QByteArray &bytes) {
    if (bytes.startsWith("\xff\xd8\xff"))
        return "jpeg";
    if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
        return "png";
    if (bytes.startsWith("RIFF") && bytes.sliced(4).indexOf("WEBP") == 4)
        return "webp";
    return {};
}

} // namespace

QImage decodeCardImage(const QByteArray &bytes) {
    const QByteArray format = rasterFormat(bytes);
    if (format.isEmpty())
        return {};
    // Every pass starts with this marker, which its data cannot contain.
    if (format == "jpeg" && bytes.count("\xff\xda") > kMaxCardImageScans)
        return {};
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    const QSize size = reader.size();
    if (size.isEmpty() || qMax(size.width(), size.height()) > kMaxCardImageSide ||
        qint64(size.width()) * size.height() > kMaxCardImagePixels)
        return {};
    const QSize kept(kCardImageKeptSide, kCardImageKeptSide);
    if (size.width() > kept.width() || size.height() > kept.height())
        reader.setScaledSize(size.scaled(kept, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    return reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

void CardPictures::insert(const QString &id, const QImage &image) {
    const QMutexLocker lock(&m_mutex);
    m_images.insert(id, image);
}

void CardPictures::remove(const QString &id) {
    const QMutexLocker lock(&m_mutex);
    m_images.remove(id);
}

QImage CardPictures::value(const QString &id) const {
    const QMutexLocker lock(&m_mutex);
    return m_images.value(id);
}

int CardPictures::size() const {
    const QMutexLocker lock(&m_mutex);
    return static_cast<int>(m_images.size());
}

QImage CardImages::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    QImage image = m_pictures->value(id);
    if (image.isNull()) {
        // The card went while its view was still loading.
        image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
    }
    *size = image.size();
    if (requestedSize.isEmpty() || image.size().boundedTo(requestedSize) == image.size())
        return image;
    return image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

CardArtwork::CardArtwork(QNetworkAccessManager *network, const SettingsStore *settings,
                         std::shared_ptr<CardPictures> pictures, QObject *parent)
    : QObject(parent), m_network(network), m_settings(settings), m_pictures(std::move(pictures)) {
    static quint64 cards = 0;
    m_card = QString::number(++cards);
}

CardArtwork::~CardArtwork() {
    stop();
}

QString CardArtwork::id(int index) const {
    return QStringLiteral("%1/%2").arg(m_card).arg(index);
}

QString CardArtwork::source(int index) const {
    return m_loaded.contains(index) ? QStringLiteral("image://card/") + id(index) : QString();
}

void CardArtwork::load(int index, const QUrl &url) {
    if (url.isEmpty() || m_asked.contains(index))
        return;
    m_asked.insert(index);
    m_waiting.append({index, url});
    next();
}

void CardArtwork::next() {
    while (!m_waiting.isEmpty() && m_working.size() < kCardImagesAtOnce) {
        const Wanted wanted = m_waiting.takeFirst();
        // The parser judged it when the card came. The list may have changed since.
        const QStringList &trusted = m_settings->settings().trustedOrigins;
        if (checkUrl(wanted.url.toString(QUrl::FullyEncoded), trusted) != UrlVerdict::Ok)
            continue;
        auto *fetch = new HttpFetch(m_network, this);
        m_working.append(fetch);
        connect(fetch, &HttpFetch::finished, this, [this, fetch, wanted](const QByteArray &bytes) {
            decode(wanted.index, bytes);
            finish(fetch);
        });
        connect(fetch, &HttpFetch::failed, this, [this, fetch] { finish(fetch); });
        fetch->get(wanted.url, trusted, {kMaxCardImageBytes, kCardImageTimeoutMs, 0, true});
    }
}

void CardArtwork::decode(int index, const QByteArray &bytes) {
    auto *watcher = new QFutureWatcher<QImage>(this);
    m_working.append(watcher);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, index] {
        const QImage image = watcher->result();
        if (!image.isNull()) {
            m_pictures->insert(id(index), image);
            m_loaded.insert(index);
        }
        finish(watcher);
        if (!image.isNull())
            Q_EMIT loaded(index);
    });
    QPromise<QImage> promise;
    watcher->setFuture(promise.future());
    promise.start();
    QThreadPool::globalInstance()->start([promise = std::move(promise), bytes]() mutable {
        promise.addResult(decodeCardImage(bytes));
        promise.finish();
    });
}

void CardArtwork::finish(QObject *work) {
    m_working.removeOne(work);
    work->deleteLater();
    next();
}

void CardArtwork::stop() {
    m_waiting.clear();
    qDeleteAll(std::exchange(m_working, {}));
    for (const int index : std::exchange(m_loaded, {}))
        m_pictures->remove(id(index));
}

} // namespace glance
