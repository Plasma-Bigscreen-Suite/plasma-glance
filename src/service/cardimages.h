// Pictures on a card. A card may name the address of one for each of its posters; this is all a card
// can make Glance fetch. Only addresses on the trusted list are asked, without following a redirect and
// without saying anything about this television. What comes is decoded away from the GUI thread, kept in
// memory for as long as the card is shown, and handed to the view as image://card/<card>/<index>. A
// picture that does not come leaves the tile with its text.
#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QQuickImageProvider>
#include <QSet>
#include <QUrl>

#include <memory>

class QNetworkAccessManager;

namespace glance {

class SettingsStore;

inline constexpr qint64 kMaxCardImageBytes = 256 * 1024;
// For one picture, from the request to its last byte.
inline constexpr int kCardImageTimeoutMs = 2000;
// Of one card. The others wait, and their time starts with their request.
inline constexpr int kCardImagesAtOnce = 4;
// A picture that says it is larger is not decoded.
inline constexpr int kMaxCardImageSide = 4096;
inline constexpr qint64 kMaxCardImagePixels = 8'000'000;
// Nor is a JPEG that comes in more passes over its pixels. Each can be a few bytes and costs as much time
// as the whole picture; encoders write about ten.
inline constexpr int kMaxCardImageScans = 32;
// Larger ones are made smaller while they are decoded.
inline constexpr int kCardImageKeptSide = 1024;

// The picture in `bytes`: JPEG, PNG or WebP by its first bytes, whatever the server called it, and of
// an animation the first frame. Null for anything else.
QImage decodeCardImage(const QByteArray &bytes);

// The decoded pictures. Any thread may ask.
class CardPictures {
public:
    void insert(const QString &id, const QImage &image);
    void remove(const QString &id);
    QImage value(const QString &id) const;
    int size() const;

private:
    mutable QMutex m_mutex;
    QHash<QString, QImage> m_images;
};

// image://card/...
class CardImages : public QQuickImageProvider {
public:
    explicit CardImages(std::shared_ptr<const CardPictures> pictures)
        : QQuickImageProvider(QQuickImageProvider::Image), m_pictures(std::move(pictures)) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    std::shared_ptr<const CardPictures> m_pictures;
};

// The pictures of one card.
class CardArtwork : public QObject {
    Q_OBJECT

public:
    CardArtwork(QNetworkAccessManager *network, const SettingsStore *settings,
                std::shared_ptr<CardPictures> pictures, QObject *parent = nullptr);
    ~CardArtwork() override;

    // Fetches the picture of item `index`, once.
    void load(int index, const QUrl &url);
    // Ends every transfer and forgets the pictures, without a signal.
    void stop();
    // What an Image shows for item `index`; empty while there is no picture.
    QString source(int index) const;

Q_SIGNALS:
    void loaded(int index);

private:
    struct Wanted {
        int index;
        QUrl url;
    };

    void next();
    void decode(int index, const QByteArray &bytes);
    // A picture came or did not: another one may start.
    void finish(QObject *work);
    QString id(int index) const;

    QNetworkAccessManager *m_network;
    const SettingsStore *m_settings;
    std::shared_ptr<CardPictures> m_pictures;
    // Another one for every card, so no view shows the picture of an earlier card.
    QString m_card;
    QSet<int> m_asked;
    QSet<int> m_loaded;
    QList<Wanted> m_waiting;
    // The fetches and decodings under way.
    QList<QObject *> m_working;
};

} // namespace glance
