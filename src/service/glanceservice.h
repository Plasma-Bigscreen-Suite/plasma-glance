// Execute: parse, answer repeats from the cache, run the command on the engine, keep get_state
// and the State property current (contracts, sections 1 and 2).
#pragma once

#include "carddesk.h"
#include "engine.h"
#include "events.h"
#include "experiences.h"
#include "protocol.h"
#include "request.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <functional>

namespace glance {

class BridgeClient;
class LockMonitor;
class Presenter;
class SettingsStore;

inline constexpr int kMaxForwards = 4;
// After the bridge delivered a request, how long Glance waits for Home Assistant's answer before it
// shows the camera as unavailable (contracts, section 6).
inline constexpr int kForwardGiveUpMs = 10000;
// Asking Home Assistant again for a camera overlay's signed URLs: at most once a minute, at most
// five times per overlay.
inline constexpr qint64 kRefreshIntervalMs = 60000;
inline constexpr int kMaxRefreshes = 5;
// The "Camera blocked" card: at most once per origin in this time, for at most this many origins.
inline constexpr qint64 kBlockedCardIntervalMs = 10 * 60 * 1000;
inline constexpr int kMaxBlockedCards = 16;

struct ServiceDeps {
    Clock clock;
    SettingsStore *settings = nullptr;
    LockMonitor *lock = nullptr;
    BridgeClient *bridge = nullptr;
    Presenter *presenter = nullptr;
    bool webEngine = false;
    QString version;
    QString idPrefix;
    int forwardGiveUpMs = kForwardGiveUpMs;
    // The one the card providers use.
    std::shared_ptr<CardDesk> cards = std::make_shared<CardDesk>();
};

class GlanceService : public QObject {
    Q_OBJECT

public:
    using Reply = std::function<void(const QString &json)>;

    explicit GlanceService(ServiceDeps deps, QObject *parent = nullptr);

    // Always answers through `reply`: at once, except for requests forwarded to Home Assistant.
    void execute(const QByteArray &request, const QString &sender, Reply reply);
    // A command from Glance's own content (a video that ended, the TV controls): it runs as a
    // person's, with a fresh id, and its reply is dropped.
    void runOwn(QJsonObject request);
    // idle, passive, interactive or fullscreen.
    QString state() const { return m_engine.stateName(); }
    // The whole get_state result.
    QJsonObject stateJson() const;
    Engine &engine() { return m_engine; }
    // The origin of the last camera that was refused because its origin is not trusted, until it is
    // trusted or forgotten; empty when there is none. Kept in memory only, and never trusted by
    // itself: the person allows it in the settings window (contracts, section 2).
    QString pendingOrigin() const { return m_pendingOrigin; }
    void forgetPendingOrigin();

Q_SIGNALS:
    // The get_state result really changed.
    void stateChanged();
    void stateNameChanged(const QString &state);
    void pendingOriginChanged();
    // An overlay was shown, updated, expanded, minimized, hidden or dismissed (events.h).
    void overlayEvent(const QJsonObject &event);

private:
    struct Forward {
        QStringList entities;
        quint64 serial = 0;
    };
    struct Refresh {
        qint64 at = 0;
        int count = 0;
    };

    void dispatch(const ParseResult &parsed, Origin origin, Reply reply);
    void forward(const ParseResult &parsed, Reply reply);
    Origin originOf(const QString &sender, const Request &request);
    void finish(const QString &id, const QJsonObject &reply, const Reply &callback);
    // `reason`: why overlays that are gone now were dismissed (events.h).
    void changed(const QString &reason);
    // What waited for the bridge or the display is on screen now, or has to wait.
    void carriedOut();
    // Empties the desk once the overlay of its card is gone or shows something else.
    void forgetCard();
    // Sets the timer for the next overlay whose time runs out, shown or waiting.
    void schedule();
    void announce();
    void giveUp(quint64 serial);
    void refreshSources(const QString &overlayId);
    void cameraRefused(const QString &origin);
    // What CardDesk::select does.
    void select(const QString &ref, const std::function<void()> &failed);

    ServiceDeps m_deps;
    ExperienceRegistry m_registry;
    Engine m_engine;
    ReplyCache m_cache;
    QSet<QString> m_pending;
    QList<Forward> m_forwards;
    QHash<QString, Refresh> m_refreshes;
    quint64 m_serial = 0;
    quint64 m_ownRequests = 0;
    QTimer m_expiry;
    QString m_announced;
    QString m_announcedState = QStringLiteral("idle");
    QString m_pendingOrigin;
    // What was shown and waiting after the last change, and the last overlay dismissed.
    Snapshot m_snapshot;
    QJsonValue m_lastDismissed = QJsonValue(QJsonValue::Null);
    // When the "Camera blocked" card was last shown, by origin.
    QHash<QString, qint64> m_blockedCards;
};

} // namespace glance
