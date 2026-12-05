#include "experiences.h"

#include <QJsonObject>

namespace glance {

ExperienceRegistry::ExperienceRegistry(bool webEngine) : m_webEngine(webEngine) {
    const QStringList any{QStringLiteral("passive"), QStringLiteral("interactive"),
                          QStringLiteral("fullscreen")};
    const QStringList focused{QStringLiteral("interactive"), QStringLiteral("fullscreen")};
    const QStringList camera{QStringLiteral("entity"), QStringLiteral("title"), QStringLiteral("sources"),
                             QStringLiteral("snapshot_interval")};
    const QStringList media{QStringLiteral("url"), QStringLiteral("title")};
    const QString back = QStringLiteral("back");
    m_entries = {
        {QStringLiteral("camera"),
         QStringLiteral("camera"),
         camera,
         {QStringLiteral("entity")},
         any,
         false,
         QStringLiteral("optional_off"),
         QStringLiteral("muted"),
         back,
         true},
        {QStringLiteral("cameras"),
         QStringLiteral("cameras"),
         {QStringLiteral("cameras")},
         {QStringLiteral("cameras")},
         any,
         false,
         QStringLiteral("optional_off"),
         QStringLiteral("none"),
         back,
         true},
        {QStringLiteral("tv-controls"),
         QStringLiteral("tv-controls"),
         {},
         {},
         focused,
         true,
         QStringLiteral("never"),
         QStringLiteral("none"),
         back,
         true},
        {QStringLiteral("image"),
         QStringLiteral("image"),
         media,
         {QStringLiteral("url")},
         any,
         false,
         QStringLiteral("never"),
         QStringLiteral("none"),
         back,
         true},
        {QStringLiteral("video"),
         QStringLiteral("video"),
         media,
         {QStringLiteral("url")},
         any,
         false,
         QStringLiteral("optional_on"),
         QStringLiteral("on"),
         back,
         true},
    };
    if (webEngine) {
        m_entries.append({QStringLiteral("dashboard"),
                          QStringLiteral("dashboard"),
                          {QStringLiteral("url")},
                          {QStringLiteral("url")},
                          focused,
                          true,
                          QStringLiteral("optional_off"),
                          QStringLiteral("muted"),
                          back,
                          true});
    }
}

const ExperienceInfo *ExperienceRegistry::find(const QString &id) const {
    for (const ExperienceInfo &entry : m_entries) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

bool ExperienceRegistry::leftOut(const QString &id) const {
    return !m_webEngine && id == QLatin1String("dashboard");
}

QJsonArray ExperienceRegistry::toJson() const {
    QJsonArray list;
    for (const ExperienceInfo &entry : m_entries) {
        list.append(
            QJsonObject{{QStringLiteral("id"), entry.id},
                        {QStringLiteral("presentations"), QJsonArray::fromStringList(entry.presentations)},
                        {QStringLiteral("params"), QJsonArray::fromStringList(entry.params)}});
    }
    return list;
}

} // namespace glance
