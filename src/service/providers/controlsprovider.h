// The TV controls panel (plan 4.7): rows of large buttons over what the bridge reports, moved with
// the arrow keys and activated with OK. Back is never consumed: it closes the panel.
#pragma once

#include "controls.h"
#include "provider.h"

#include <QVariantList>

namespace glance {

class ControlsProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(QString nowPlaying READ nowPlaying NOTIFY rowsChanged)
    Q_PROPERTY(int focusRow READ focusRow NOTIFY focusChanged)
    Q_PROPERTY(int focusColumn READ focusColumn NOTIFY focusChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)

public:
    explicit ControlsProvider(const ProviderContext &context, QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;
    bool handleKey(int key) override;

    QVariantList rows() const;
    QString nowPlaying() const;
    int focusRow() const { return m_focus.row; }
    int focusColumn() const { return m_focus.column; }
    // Why the last action failed; empty after one that worked.
    QString message() const { return m_message; }

Q_SIGNALS:
    void rowsChanged();
    void focusChanged();
    void messageChanged();

private:
    void rebuild();
    void setFocus(Focus focus);
    void setMessage(const QString &message);
    void activate();

    ProviderContext m_context;
    QList<ControlRow> m_rows;
    Focus m_focus;
    QString m_message;
};

} // namespace glance
