// settings.json in ~/.config/plasma-glance/, read at start and again whenever it changes.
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
