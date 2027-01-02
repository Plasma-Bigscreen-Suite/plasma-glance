// org.bigscreen.ExclusiveDisplay: whether a film player has the whole display, and the images that it
// draws into the film for other programs (interface Overlays). Glance never starts that service: while
// nobody owns the name the display is free and nothing here does anything.
#pragma once

#include "film.h"

#include <QDBusConnection>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QVariantMap>

#include <functional>

class QDBusServiceWatcher;

namespace glance {

class DisplayClient : public QObject {
    Q_OBJECT

public:
    // The error's name without the interface's prefix ("NotFound"); empty when it went well.
    using Answer = std::function<void(const QString &error)>;

    explicit DisplayClient(const QDBusConnection &bus, QObject *parent = nullptr);

    bool present() const { return m_present; }
    // The desktop has no display, or is about to lose it or to get it back.
    bool taken() const { return m_taken; }
    // A film takes images now, as info() says.
    bool available() const { return m_available && m_info.valid(); }
    const FilmInfo &info() const { return m_info; }

    // Shows or replaces image `id`. `picture`: Format_RGBA8888_Premultiplied.
    void submit(const QString &id, const QImage &picture, const QJsonObject &params, Answer answer);
    // New pixels of the same size.
    void update(const QString &id, const QImage &picture, const QJsonObject &params, Answer answer);
    // No pixels: moves it, fades it, or only says that it is still wanted.
    void touch(const QString &id, const QJsonObject &params, Answer answer);
    void clear(const QString &id);

Q_SIGNALS:
    void changed();
    // The player took the image out of the film by itself.
    void dropped(const QString &id, const QString &reason);

private Q_SLOTS:
    void onProperties(const QString &interface, const QVariantMap &values, const QStringList &stale);
    void onDropped(const QString &id, const QString &reason);

private:
    void query(const QString &interface);
    void take(const QString &interface, const QVariantMap &values);
    void leave();
    void call(const QString &method, const QVariantList &arguments, Answer answer);

    QDBusConnection m_bus;
    QDBusServiceWatcher *m_watcher;
    bool m_present = false;
    bool m_taken = false;
    bool m_available = false;
    FilmInfo m_info;
};

} // namespace glance
