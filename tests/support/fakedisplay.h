// A fake org.bigscreen.ExclusiveDisplay on its own connection. It is as strict as the real one: sealed
// images of the right size only, no unknown members, its limits. It keeps the images as the film has them.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>

#include <algorithm>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace testing {

inline const QString kDisplay = QStringLiteral("org.bigscreen.ExclusiveDisplay");
inline const QString kDisplayPath = QStringLiteral("/org/bigscreen/ExclusiveDisplay");

class FakeDisplay : public QDBusVirtualObject {
    Q_OBJECT

public:
    struct Image {
        QImage picture;
        QPoint at;
        double opacity = 1;
        int ttl = 60000;
    };
    struct Call {
        QString method;
        QString id;
        QJsonObject params;
        qint64 at = 0;
    };

    FakeDisplay()
        : m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-display"))) {
        clock.start();
    }
    ~FakeDisplay() override {
        stop();
        QDBusConnection::disconnectFromBus(QStringLiteral("fake-display"));
    }

    bool start() {
        return m_bus.registerVirtualObject(kDisplayPath, this) && m_bus.registerService(kDisplay);
    }
    void stop() {
        m_bus.unregisterService(kDisplay);
        m_bus.unregisterObject(kDisplayPath);
    }

    static QJsonObject info4k() {
        return {{QStringLiteral("width"), 3840},
                {QStringLiteral("height"), 2160},
                {QStringLiteral("scale"), 2.25},
                {QStringLiteral("safe"), QJsonArray{0, 0, 3840, 2160}},
                {QStringLiteral("refresh_hz"), 23.976},
                {QStringLiteral("max_update_hz"), 24},
                {QStringLiteral("motion"), QStringLiteral("full")},
                {QStringLiteral("video"), true},
                {QStringLiteral("white_nits"), 440},
                {QStringLiteral("audio_mode"), QStringLiteral("pcm")},
                {QStringLiteral("format"), QStringLiteral("rgba8888-premultiplied-srgb")},
                {QStringLiteral("limits"),
                 QJsonObject{{QStringLiteral("overlays"), 6}, {QStringLiteral("pixels"), 4000000}}}};
    }

    // Acquire was called: the desktop is about to lose the display.
    void take() {
        inUse = true;
        emitProperties(kDisplay, {{QStringLiteral("InUse"), true},
                                  {QStringLiteral("State"), QStringLiteral("starting")}});
    }
    // A film has it and takes images.
    void play(const QJsonObject &with = info4k()) {
        inUse = available = true;
        info = with;
        emitProperties(
            kDisplay, {{QStringLiteral("InUse"), true}, {QStringLiteral("State"), QStringLiteral("active")}});
        emitProperties(kOverlays, overlayValues());
    }
    // The display goes back to the desktop.
    void returning() {
        drop(QStringLiteral("display"));
        available = false;
        info = {};
        emitProperties(kOverlays, overlayValues());
    }
    void free() {
        inUse = false;
        emitProperties(kDisplay,
                       {{QStringLiteral("InUse"), false}, {QStringLiteral("State"), QStringLiteral("free")}});
    }
    void drop(const QString &reason) {
        const QStringList ids = images.keys();
        images.clear();
        for (const QString &id : ids) {
            QDBusMessage signal = QDBusMessage::createTargetedSignal(m_caller, kDisplayPath, kOverlays,
                                                                     QStringLiteral("Dropped"));
            signal << id << reason;
            m_bus.send(signal);
        }
    }

    int count(const QString &method) const {
        return static_cast<int>(std::count_if(calls.begin(), calls.end(),
                                              [&](const Call &call) { return call.method == method; }));
    }
    bool has(const QString &id = QStringLiteral("card")) const { return images.contains(id); }
    Image image() const { return images.value(QStringLiteral("card")); }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        const QList<QVariant> arguments = message.arguments();
        const QString first = arguments.value(0).toString();
        if (message.member() == QLatin1String("GetAll")) {
            if (first == kOverlays && !hasOverlays)
                bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"),
                                                  first));
            else
                bus.send(message.createReply(
                    first == kOverlays
                        ? overlayValues()
                        : QVariantMap{{QStringLiteral("Protocol"), 1u}, {QStringLiteral("InUse"), inUse}}));
            return true;
        }
        m_caller = message.service();
        const bool pixels =
            message.member() == QLatin1String("Submit") || message.member() == QLatin1String("Update");
        const QJsonObject params =
            QJsonDocument::fromJson(arguments.value(pixels ? 2 : 1).toString().toUtf8()).object();
        calls.append({message.member(), first, params, clock.elapsed()});
        if (silent)
            return true;
        const QString error = take(message.member(), first, params, arguments);
        if (error.isEmpty())
            bus.send(pixels ? message.createReply(QStringLiteral("{\"serial\": 1}")) : message.createReply());
        else
            bus.send(message.createErrorReply(error == QLatin1String("InvalidArgs")
                                                  ? QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs")
                                                  : kDisplay + QStringLiteral(".Error.") + error,
                                              QStringLiteral("refused")));
        return true;
    }

    bool inUse = false;
    bool available = false;
    // A service without the interface for images.
    bool hasOverlays = true;
    // Takes calls and never answers.
    bool silent = false;
    // The error for the next Submit.
    QString refuse;
    QJsonObject info;
    QMap<QString, Image> images;
    QList<Call> calls;
    QElapsedTimer clock;

private:
    static inline const QString kOverlays = kDisplay + QStringLiteral(".Overlays");

    QVariantMap overlayValues() const {
        return {
            {QStringLiteral("Available"), available},
            {QStringLiteral("Info"), QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact))}};
    }

    void emitProperties(const QString &interface, const QVariantMap &values) {
        QDBusMessage signal =
            QDBusMessage::createSignal(kDisplayPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                       QStringLiteral("PropertiesChanged"));
        signal << interface << values << QStringList();
        m_bus.send(signal);
    }

    static bool known(const QJsonObject &params, const QStringList &names) {
        const QStringList keys = params.keys();
        return std::all_of(keys.begin(), keys.end(), [&](const QString &key) { return names.contains(key); });
    }

    // The picture in the descriptor, or nothing where the real service refuses it.
    static QImage read(const QVariant &argument, const QSize &size) {
        const int fd = argument.value<QDBusUnixFileDescriptor>().fileDescriptor();
        constexpr int seals = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
        QImage picture(size, QImage::Format_RGBA8888_Premultiplied);
        struct stat file{};
        if ((fcntl(fd, F_GET_SEALS) & seals) != seals || fstat(fd, &file) != 0 ||
            file.st_size != picture.sizeInBytes() ||
            pread(fd, picture.bits(), static_cast<size_t>(picture.sizeInBytes()), 0) != picture.sizeInBytes())
            return {};
        return picture;
    }

    // The error's name, or nothing.
    QString take(const QString &method, const QString &id, const QJsonObject &params,
                 const QList<QVariant> &arguments) {
        if (method == QLatin1String("Clear")) {
            images.remove(id);
            return {};
        }
        if (!available)
            return QStringLiteral("Unavailable");
        const QStringList places{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("opacity"),
                                 QStringLiteral("ttl_ms")};
        for (const QString &whole : {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("ttl_ms")}) {
            if (params.value(whole).toDouble() != params.value(whole).toInt())
                return QStringLiteral("InvalidArgs");
        }
        if (method == QLatin1String("Submit")) {
            if (!refuse.isEmpty())
                return std::exchange(refuse, QString());
            if (!known(params, places + QStringList{QStringLiteral("width"), QStringLiteral("height")}))
                return QStringLiteral("InvalidArgs");
            const QSize size(params.value(QStringLiteral("width")).toInt(),
                             params.value(QStringLiteral("height")).toInt());
            const QImage picture = read(arguments.value(1), size);
            if (picture.isNull())
                return QStringLiteral("BadImage");
            if (size.width() * size.height() > 4000000)
                return QStringLiteral("Limit");
            images[id] = Image{picture, {}, 1, 60000};
        } else {
            if (!images.contains(id))
                return QStringLiteral("NotFound");
            if (!known(params,
                       method == QLatin1String("Touch") ? places : QStringList{QStringLiteral("ttl_ms")}))
                return QStringLiteral("InvalidArgs");
            if (method == QLatin1String("Update")) {
                const QImage picture = read(arguments.value(1), images[id].picture.size());
                if (picture.isNull())
                    return QStringLiteral("BadImage");
                images[id].picture = picture;
            }
        }
        Image &image = images[id];
        image.at.setX(params.value(QStringLiteral("x")).toInt(image.at.x()));
        image.at.setY(params.value(QStringLiteral("y")).toInt(image.at.y()));
        image.opacity = params.value(QStringLiteral("opacity")).toDouble(image.opacity);
        image.ttl = params.value(QStringLiteral("ttl_ms")).toInt(image.ttl);
        return {};
    }

    QDBusConnection m_bus;
    QString m_caller;
};

} // namespace testing
