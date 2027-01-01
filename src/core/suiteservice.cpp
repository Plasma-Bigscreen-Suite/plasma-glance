#include "suiteservice.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

namespace glance {

SuiteUnit parseSuiteUnit(int code, const QByteArray &json) {
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    SuiteUnit unit;
    // 0: it is up, 3: it is not.
    unit.installed =
        object.value(QLatin1String("load")).toString() == QLatin1String("loaded") && (code == 0 || code == 3);
    unit.enabled = unit.installed && object.value(QLatin1String("enabled")).toBool();
    return unit;
}

QString suiteCommand() {
    return QDir::homePath() + QStringLiteral("/.local/bin/bigscreen-suite");
}

} // namespace glance
