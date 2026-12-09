// The quick menu (the tv-controls experience): a side panel with a grid of wide tiles over what the
// bridge reports, moved with the arrow keys and activated with OK. A group tile opens its second
// level in the same panel; Back there goes up one level. Back on the first level is not consumed:
// it closes the menu.
#pragma once

#include "controls.h"
#include "geometry.h"
#include "provider.h"

#include <QVariantList>
#include <QVariantMap>

namespace glance {

class ControlsProvider : public ContentProvider {
    Q_OBJECT
    // The tiles on the page (all of the first level; of a long second level, the rows that fit).
    Q_PROPERTY(QVariantList tiles READ tiles NOTIFY changed)
    Q_PROPERTY(int focusIndex READ focusIndex NOTIFY changed)
    // "Quick menu", or the group's name on the second level.
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(bool secondLevel READ secondLevel NOTIFY changed)
    Q_PROPERTY(QString nowPlaying READ nowPlaying NOTIFY changed)
    // What the footer says: why the last action failed, else why the focused tile is disabled.
    Q_PROPERTY(QString hint READ hint NOTIFY changed)
    Q_PROPERTY(bool moreAbove READ moreAbove NOTIFY changed)
    Q_PROPERTY(bool moreBelow READ moreBelow NOTIFY changed)
    // Pixel sizes from core/geometry: padding, headerHeight, footerHeight, spacing, tileWidth,
    // tileHeight, gap, columns.
    Q_PROPERTY(QVariantMap metrics READ metrics NOTIFY changed)

public:
    explicit ControlsProvider(const ProviderContext &context, QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;
    bool handleKey(int key) override;
    void setScreen(const QSize &screen, double overscan) override;

    QVariantList tiles() const;
    int focusIndex() const;
    QString title() const;
    bool secondLevel() const { return m_group >= 0; }
    QString nowPlaying() const;
    QString hint() const;
    bool moreAbove() const { return m_firstRow > 0; }
    bool moreBelow() const;
    QVariantMap metrics() const;
    // Why the last action failed; empty after one that worked.
    QString message() const { return m_message; }

Q_SIGNALS:
    void changed();

private:
    const QList<ControlItem> &level() const;
    int index() const;
    void rebuild();
    void setMessage(const QString &message);
    void place(GridFocus focus);
    void activate(const QString &itemId);

    ProviderContext m_context;
    QList<MenuTile> m_menu;
    // The tiles of the first level, as items.
    QList<ControlItem> m_top;
    // The open group, or -1 on the first level.
    int m_group = -1;
    GridFocus m_focus;
    // Where the focus was on the first level while a group is open.
    GridFocus m_topFocus;
    int m_firstRow = 0;
    // Until the person moves the focus, it follows the first useful tile as the status arrives.
    bool m_moved = false;
    MenuLayout m_layout = menuLayout(QSize(1920, 1080), 0.05);
    QString m_message;
};

} // namespace glance
