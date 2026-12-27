// settings.json in ~/.config/plasma-glance/, read at start and again whenever it changes, and
// written by the settings window through save().
#pragma once

#include "settings.h"

#include <QFileSystemWatcher>
#include <QObject>

namespace glance {

class SettingsStore : public QObject {
    Q_OBJECT

public:
    // `directory`: where settings.json lives; it need not exist.
    explicit SettingsStore(const QString &directory, QObject *parent = nullptr);
    const Settings &settings() const { return m_settings; }
    QString path() const;
    // Writes `settings` (already checked by changeSettings) and applies them at once. A key whose
    // value is the default is left out of the file; keys this version does not know are kept.
    // `default_pause_media` is left out only while it is not in the file and does not change: the
    // release before this one reads a missing key as false, and an update may be rolled back.
    // false when the file could not be written; then nothing changed.
    bool save(const Settings &settings);

    // ~/.config/plasma-glance, honouring XDG_CONFIG_HOME.
    static QString defaultDirectory();

Q_SIGNALS:
    void changed();

private:
    void reload();

    QString m_directory;
    Settings m_settings;
    QFileSystemWatcher m_watcher;
};

} // namespace glance
