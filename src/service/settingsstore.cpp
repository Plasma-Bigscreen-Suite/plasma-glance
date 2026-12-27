#include "settingsstore.h"

#include "logging.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace glance {

namespace {

constexpr qint64 kMaxSettingsBytes = 64 * 1024;
const QString kPauseMedia = QStringLiteral("default_pause_media");

} // namespace

SettingsStore::SettingsStore(const QString &directory, QObject *parent)
    : QObject(parent), m_directory(directory) {
    // The directory is watched too, so a file created or replaced later (editors write a new file
    // and rename it) is seen.
    QDir().mkpath(m_directory);
    m_watcher.addPath(m_directory);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &SettingsStore::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &SettingsStore::reload);
    reload();
}

QString SettingsStore::defaultDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/plasma-glance");
}

QString SettingsStore::path() const {
    return m_directory + QStringLiteral("/settings.json");
}

bool SettingsStore::save(const Settings &settings) {
    QJsonObject object;
    QFile current(path());
    if (current.open(QIODevice::ReadOnly) && current.size() <= kMaxSettingsBytes)
        object = QJsonDocument::fromJson(current.readAll()).object();
    const QJsonObject values = settingsToJson(settings);
    QJsonObject defaults = settingsToJson(Settings());
    if (object.contains(kPauseMedia) || settings.defaultPauseMedia != m_settings.defaultPauseMedia)
        defaults.remove(kPauseMedia); // always written
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        if (it.value() == defaults.value(it.key()))
            object.remove(it.key());
        else
            object.insert(it.key(), it.value());
    }
    QSaveFile file(path());
    const bool written = file.open(QIODevice::WriteOnly) &&
                         file.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) >= 0 &&
                         file.commit();
    if (!written) {
        qCWarning(lcService) << "cannot write the settings";
        return false;
    }
    qCInfo(lcService) << "settings saved";
    reload();
    return true;
}

void SettingsStore::reload() {
    QFile file(path());
    QByteArray text;
    if (file.open(QIODevice::ReadOnly)) {
        text = file.read(kMaxSettingsBytes + 1);
        if (!m_watcher.files().contains(path()))
            m_watcher.addPath(path());
    }
    Settings settings = text.size() > kMaxSettingsBytes ? Settings() : parseSettings(text);
    if (text.size() > kMaxSettingsBytes)
        settings.warnings.append(
            QStringLiteral("settings: the file is larger than 64 KiB; using the defaults"));
    for (const QString &warning : std::as_const(settings.warnings))
        qCWarning(lcService) << qPrintable(warning);
    m_settings = settings;
    Q_EMIT changed();
}

} // namespace glance
