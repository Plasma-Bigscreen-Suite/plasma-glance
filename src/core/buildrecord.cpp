#include "buildrecord.h"

#include "update.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace glance {

namespace {

QString failedBuildPath(const QString &dataDir) {
    return dataDir + QStringLiteral("/build-failed");
}

} // namespace

QString firstLine(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readLine()).trimmed();
}

QString builtHereReason(const QString &dataDir, const QString &version) {
    return firstLine(dataDir + QStringLiteral("/releases/") + releaseDirectoryName(version) +
                     QStringLiteral("/share/plasma-glance/BUILT_HERE"));
}

QString failedBuildReason(const QString &dataDir, const QString &version) {
    QFile file(failedBuildPath(dataDir));
    if (!file.open(QIODevice::ReadOnly) ||
        QString::fromUtf8(file.readLine()).trimmed() != releaseDirectoryName(version))
        return QString();
    const QString reason = QString::fromUtf8(file.readLine()).trimmed();
    return reason.isEmpty() ? QStringLiteral("building it failed") : reason;
}

void forgetFailedBuild(const QString &dataDir) {
    if (!dataDir.isEmpty())
        QFile::remove(failedBuildPath(dataDir));
}

QString withBuiltHere(const QString &answer, const QString &dataDir) {
    QJsonObject object = QJsonDocument::fromJson(answer.toUtf8()).object();
    QJsonObject state = object.value(QStringLiteral("result")).toObject();
    const QString version = state.value(QStringLiteral("version")).toString();
    const QString why = version.isEmpty() ? QString() : builtHereReason(dataDir, version);
    if (why.isEmpty())
        return answer;
    state.insert(QStringLiteral("built_here"), why);
    object.insert(QStringLiteral("result"), state);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

} // namespace glance
