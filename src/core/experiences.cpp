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

    ExperienceInfo entry;
    entry.dismissal = QStringLiteral("back");
    entry.refusedWhileLocked = true;

    entry.id = entry.contentType = QStringLiteral("camera");
    entry.params = camera;
    entry.requiredParams = {QStringLiteral("entity")};
    entry.presentations = any;
    entry.needsKeyboard = false;
    entry.interruption = QStringLiteral("optional_off");
    entry.audio = QStringLiteral("muted");
    m_entries.append(entry);

    entry.id = entry.contentType = QStringLiteral("cameras");
    entry.params = entry.requiredParams = {QStringLiteral("cameras")};
    entry.audio = QStringLiteral("none");
    m_entries.append(entry);

    entry.id = entry.contentType = QStringLiteral("tv-controls");
    entry.params = entry.requiredParams = {};
    entry.presentations = focused;
    entry.needsKeyboard = true;
    entry.interruption = QStringLiteral("never");
    m_entries.append(entry);

    entry.id = entry.contentType = QStringLiteral("image");
    entry.params = media;
    entry.requiredParams = {QStringLiteral("url")};
    entry.presentations = any;
    entry.needsKeyboard = false;
    m_entries.append(entry);

    entry.id = entry.contentType = QStringLiteral("video");
    entry.interruption = QStringLiteral("optional_on");
    entry.audio = QStringLiteral("on");
    m_entries.append(entry);

    if (webEngine) {
        entry.id = entry.contentType = QStringLiteral("dashboard");
        entry.params = {QStringLiteral("url")};
        entry.presentations = focused;
        entry.needsKeyboard = true;
        entry.interruption = QStringLiteral("optional_off");
        entry.audio = QStringLiteral("muted");
        m_entries.append(entry);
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
