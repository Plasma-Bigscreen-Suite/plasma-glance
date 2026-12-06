#include "client.h"

#include <QDBusMessage>
#include <QJsonDocument>
#include <QUuid>

namespace glance::cli {

ClientResult runExecute(const QDBusConnection &bus, QJsonObject request, int timeoutMs) {
    request.insert(QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.bigscreen.Glance"), QStringLiteral("/org/bigscreen/Glance"),
        QStringLiteral("org.bigscreen.Glance"), QStringLiteral("Execute"));
    message << QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
    const QDBusMessage reply = bus.call(message, QDBus::Block, timeoutMs);
    ClientResult result;
    if (reply.type() != QDBusMessage::ReplyMessage) {
        result.error =
            QStringLiteral("plasma-glance is not running or did not answer (%1)").arg(reply.errorName());
        return result;
    }
    result.output = reply.arguments().value(0).toString();
    const QJsonObject answer = QJsonDocument::fromJson(result.output.toUtf8()).object();
    if (answer.value(QStringLiteral("ok")).toBool()) {
        result.exitCode = 0;
        return result;
    }
    result.exitCode = 1;
    const QJsonObject error = answer.value(QStringLiteral("error")).toObject();
    result.error = error.value(QStringLiteral("code")).toString() + QStringLiteral(": ") +
                   error.value(QStringLiteral("message")).toString();
    return result;
}

namespace {

QDBusMessage callLocal(const QDBusConnection &bus, const QString &method, int timeoutMs) {
    const QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.bigscreen.Glance"), QStringLiteral("/org/bigscreen/Glance"),
        QStringLiteral("org.bigscreen.Glance.Local"), method);
    return bus.call(message, QDBus::Block, timeoutMs);
}

} // namespace

ClientResult runCloseSettings(const QDBusConnection &bus, int timeoutMs) {
    const QDBusMessage reply = callLocal(bus, QStringLiteral("CloseSettings"), timeoutMs);
    ClientResult result;
    if (reply.type() == QDBusMessage::ReplyMessage)
        result.exitCode = 0;
    else
        result.error =
            QStringLiteral("plasma-glance is not running or did not answer (%1)").arg(reply.errorName());
    return result;
}

ClientResult runOpenSettings(const QDBusConnection &bus, int timeoutMs) {
    const QDBusMessage reply = callLocal(bus, QStringLiteral("OpenSettings"), timeoutMs);
    ClientResult result;
    if (reply.type() == QDBusMessage::ReplyMessage) {
        result.exitCode = 0;
    } else if (reply.errorName() == QLatin1String("org.bigscreen.Glance.Error.Locked")) {
        result.exitCode = 1;
        result.error = QStringLiteral("locked: ") + reply.errorMessage();
    } else {
        result.error =
            QStringLiteral("plasma-glance is not running or did not answer (%1)").arg(reply.errorName());
    }
    return result;
}

} // namespace glance::cli
