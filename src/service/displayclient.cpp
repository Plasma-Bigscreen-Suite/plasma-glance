#include "displayclient.h"

#include "logging.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QJsonDocument>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <tuple>
#include <utility>

namespace glance {

namespace {

const QString kService = QStringLiteral("org.bigscreen.ExclusiveDisplay");
const QString kPath = QStringLiteral("/org/bigscreen/ExclusiveDisplay");
const QString kOverlays = QStringLiteral("org.bigscreen.ExclusiveDisplay.Overlays");
const QString kProperties = QStringLiteral("org.freedesktop.DBus.Properties");
constexpr int kTimeoutMs = 3000;

QString text(const QJsonObject &params) {
    return QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact));
}

// The pixels in memory that nobody can change any more, as the service asks for. Not valid when the
// system has none left; the service then refuses the picture.
QVariant sealed(const QImage &picture) {
    const int fd = memfd_create("plasma-glance", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    const char *bytes = reinterpret_cast<const char *>(picture.constBits());
    qsizetype left = picture.sizeInBytes();
    for (ssize_t n = 1; left > 0 && n > 0; left -= n, bytes += n)
        n = qMax<ssize_t>(0, write(fd, bytes, static_cast<size_t>(left)));
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE);
    // It makes its own copy of the descriptor.
    const QDBusUnixFileDescriptor descriptor(fd);
    close(fd);
    return QVariant::fromValue(descriptor);
}

} // namespace

DisplayClient::DisplayClient(const QDBusConnection &bus, QObject *parent)
    : QObject(parent), m_bus(bus),
      m_watcher(new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForOwnerChange, this)) {
    m_bus.connect(kService, kPath, kProperties, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onProperties(QString, QVariantMap, QStringList)));
    m_bus.connect(kService, kPath, kOverlays, QStringLiteral("Dropped"), this,
                  SLOT(onDropped(QString, QString)));
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                // Another owner knows nothing of our images either.
                leave();
                if (!owner.isEmpty())
                    query(kService);
            });
    query(kService);
}

void DisplayClient::query(const QString &interface) {
    QDBusMessage message =
        QDBusMessage::createMethodCall(kService, kPath, kProperties, QStringLiteral("GetAll"));
    message << interface;
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, kTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, interface](QDBusPendingCallWatcher *call) {
                call->deleteLater();
                const QDBusPendingReply<QVariantMap> reply = *call;
                // Nobody is there, or a service without images.
                if (reply.isError())
                    return;
                take(interface, reply.value());
                if (interface == kService)
                    query(kOverlays);
            });
}

void DisplayClient::onProperties(const QString &interface, const QVariantMap &values, const QStringList &) {
    take(interface, values);
}

void DisplayClient::onDropped(const QString &id, const QString &reason) {
    Q_EMIT dropped(id, reason);
}

void DisplayClient::take(const QString &interface, const QVariantMap &values) {
    const auto before = std::tuple(m_present, m_taken, available(), m_info);
    m_present = true;
    if (interface == kService) {
        m_taken = values.value(QStringLiteral("InUse"), m_taken).toBool();
    } else if (interface == kOverlays) {
        m_available = values.value(QStringLiteral("Available"), m_available).toBool();
        if (values.contains(QStringLiteral("Info")))
            m_info = parseFilmInfo(values.value(QStringLiteral("Info")).toString());
    }
    if (before == std::tuple(m_present, m_taken, available(), m_info))
        return;
    qCInfo(lcSurface) << "the display is" << (m_taken ? "a film player's" : "free")
                      << (available() ? "and takes images" : "");
    Q_EMIT changed();
}

void DisplayClient::leave() {
    if (!std::exchange(m_present, false))
        return;
    m_taken = m_available = false;
    m_info = {};
    qCInfo(lcSurface) << "the display service left";
    Q_EMIT changed();
}

void DisplayClient::call(const QString &method, const QVariantList &arguments, Answer answer) {
    QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kOverlays, method);
    message.setArguments(arguments);
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, kTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [answer = std::move(answer)](QDBusPendingCallWatcher *call) {
                call->deleteLater();
                answer(call->isError() ? call->error().name().section(QLatin1Char('.'), -1) : QString());
            });
}

void DisplayClient::submit(const QString &id, const QImage &picture, const QJsonObject &params,
                           Answer answer) {
    call(QStringLiteral("Submit"), {id, sealed(picture), text(params)}, std::move(answer));
}

void DisplayClient::update(const QString &id, const QImage &picture, const QJsonObject &params,
                           Answer answer) {
    call(QStringLiteral("Update"), {id, sealed(picture), text(params)}, std::move(answer));
}

void DisplayClient::touch(const QString &id, const QJsonObject &params, Answer answer) {
    call(QStringLiteral("Touch"), {id, text(params)}, std::move(answer));
}

void DisplayClient::clear(const QString &id) {
    call(QStringLiteral("Clear"), {id}, [](const QString &) {});
}

} // namespace glance
