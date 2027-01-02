#include "glanceservice.h"

#include "bridgeclient.h"
#include "lockmonitor.h"
#include "logging.h"
#include "presenter.h"
#include "request.h"
#include "settingsstore.h"
#include "urls.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>

#include <algorithm>

namespace glance {

namespace {

// How often to look at the clock while something has a deadline.
constexpr qint64 kClockCheckMs = 2000;

QStringList entitiesOf(const Request &request) {
    QStringList entities;
    for (const Camera &camera : request.show.content.cameras)
        entities.append(camera.entity);
    entities.sort();
    return entities;
}

} // namespace

GlanceService::GlanceService(ServiceDeps deps, QObject *parent)
    : QObject(parent), m_deps(std::move(deps)), m_registry(m_deps.webEngine),
      m_engine(m_deps.clock, m_deps.idPrefix) {
    m_expiry.setSingleShot(true);
    m_expiry.setTimerType(Qt::PreciseTimer);
    connect(&m_expiry, &QTimer::timeout, this, [this] {
        if (m_engine.expire())
            changed(reason::timeout);
        else
            schedule(); // too early, or only a look at the clock
    });
    m_deps.presenter->setEngine(&m_engine);
    connect(m_deps.presenter, &Presenter::interruptionChanged, this, &GlanceService::announce);
    connect(m_deps.presenter, &Presenter::bridgeAnswered, this, &GlanceService::carriedOut);
    connect(m_deps.presenter, &Presenter::displayChanged, this, &GlanceService::carriedOut);
    connect(m_deps.presenter, &Presenter::backRequested, this, [this] {
        m_engine.back(m_deps.presenter->applied().overlayId);
        changed(reason::user);
    });
    connect(m_deps.presenter, &Presenter::contentGaveUp, this, [this](const QString &overlayId) {
        if (!m_engine.active() || m_engine.active()->id != overlayId)
            return;
        m_engine.dismiss(overlayId, false);
        changed(reason::error);
    });
    connect(m_deps.presenter, &Presenter::sourcesExpired, this, &GlanceService::refreshSources);
    connect(m_deps.lock, &LockMonitor::lockedChanged, this, [this](bool locked) {
        m_engine.setLocked(locked);
        changed(reason::locked);
    });
    m_engine.setLocked(m_deps.lock->locked());
    m_deps.cards->overlayId = [this] { return m_engine.active() ? m_engine.active()->id : QString(); };
    m_deps.cards->select = [this](const QString &ref, const std::function<void()> &failed) {
        select(ref, failed);
    };
    // An origin that became trusted (in the settings window or the file) is no longer waiting.
    connect(m_deps.settings, &SettingsStore::changed, this, [this] {
        if (m_deps.settings->settings().trustedOrigins.contains(m_pendingOrigin))
            forgetPendingOrigin();
    });
    m_announced = QString::fromUtf8(QJsonDocument(stateJson()).toJson(QJsonDocument::Compact));
}

QJsonObject GlanceService::stateJson() const {
    QJsonObject state = m_engine.stateJson();
    state.insert(QStringLiteral("protocol"), kProtocol);
    state.insert(QStringLiteral("component"), QStringLiteral("glance"));
    state.insert(QStringLiteral("version"), m_deps.version);
    state.insert(QStringLiteral("ready"), true);
    state.insert(QStringLiteral("capabilities"), QJsonArray::fromStringList(commandNames()));
    state.insert(QStringLiteral("experiences"), m_registry.toJson());
    state.insert(QStringLiteral("interruption"), m_deps.presenter->holdsInterruption());
    const QString sound = m_deps.presenter->sound();
    state.insert(QStringLiteral("sound"), sound.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(sound));
    // What this build adds within protocol 1: `key` on expand, minimize and dismiss, the
    // OverlayEvent signal with `last_dismissed`, taking the sound output before a fullscreen overlay,
    // with `sound`, and cards in all seven layouts, whose choices go back to Home Assistant.
    state.insert(QStringLiteral("features"),
                 QJsonArray{QStringLiteral("key_targets"), QStringLiteral("overlay_events"),
                            QStringLiteral("sound_takeover"), QStringLiteral("cards"),
                            QStringLiteral("card_select")});
    state.insert(QStringLiteral("card_schema"), 1);
    state.insert(QStringLiteral("card_layouts"), QJsonArray::fromStringList(cardLayoutNames()));
    state.insert(QStringLiteral("last_dismissed"), m_lastDismissed);
    return state;
}

void GlanceService::execute(const QByteArray &text, const QString &sender, Reply reply) {
    const Settings &settings = m_deps.settings->settings();
    const ParseResult parsed =
        parseRequest(text, ParseContext{settings.trustedOrigins, &m_registry, settings.defaultPosition,
                                        settings.defaultDuration, settings.defaultPauseMedia});
    if (!parsed.id.isEmpty()) {
        if (const QString *first = m_cache.find(parsed.id)) {
            reply(*first);
            return;
        }
        if (m_pending.contains(parsed.id)) {
            reply(encodeReply(
                errorReply(parsed.id, {ErrorCode::Busy, QStringLiteral("this request is still running")})));
            return;
        }
    }
    if (parsed.error) {
        const QString origin = parsed.error->code == ErrorCode::Untrusted
                                   ? untrustedCameraOrigin(parsed.request.command, parsed.request.arguments,
                                                           settings.trustedOrigins)
                                   : QString();
        if (origin.isEmpty()) {
            finish(parsed.id, errorReply(parsed.id, *parsed.error), reply);
            return;
        }
        finish(parsed.id, errorReply(parsed.id, *parsed.error, origin), reply);
        cameraRefused(origin);
        return;
    }
    dispatch(parsed, originOf(sender, parsed.request), reply);
}

void GlanceService::runOwn(QJsonObject request) {
    request.insert(QStringLiteral("id"), QStringLiteral("own-%1").arg(++m_ownRequests));
    execute(QJsonDocument(request).toJson(QJsonDocument::Compact), QString(), [](const QString &) {});
}

Origin GlanceService::originOf(const QString &sender, const Request &request) {
    if (!m_deps.bridge->isBridge(sender))
        return Origin::Person;
    // The answer to a request a person made on the television (D7) counts as theirs.
    const QStringList entities = entitiesOf(request);
    for (qsizetype i = 0; i < m_forwards.size(); ++i) {
        if (!entities.isEmpty() && m_forwards.at(i).entities == entities) {
            m_forwards.removeAt(i);
            return Origin::Person;
        }
    }
    return Origin::Automation;
}

void GlanceService::dispatch(const ParseResult &parsed, Origin origin, Reply reply) {
    const Request &request = parsed.request;
    QString overlayId = request.overlayId;
    if (!request.key.isEmpty() && !request.all) {
        overlayId = m_engine.idOfKey(request.key);
        if (overlayId.isEmpty()) {
            finish(parsed.id,
                   errorReply(parsed.id, {ErrorCode::NotFound, QStringLiteral("no overlay has this key")}),
                   reply);
            return;
        }
    }
    Outcome outcome;
    switch (request.command) {
    case Command::Show:
    case Command::Open:
        if (request.needsResolve) {
            forward(parsed, reply);
            return;
        }
        outcome = m_engine.show(request.show, origin);
        break;
    case Command::Expand:
        outcome = m_engine.expand(overlayId, origin);
        break;
    case Command::Minimize:
        outcome = m_engine.minimize(overlayId);
        break;
    case Command::Dismiss:
        outcome = m_engine.dismiss(overlayId, request.all);
        break;
    case Command::Toggle:
        outcome = m_engine.toggle(origin);
        break;
    case Command::GetState:
        outcome.result = stateJson();
        break;
    }
    finish(parsed.id,
           outcome.error ? errorReply(parsed.id, *outcome.error) : okReply(parsed.id, outcome.result), reply);
    changed(origin == Origin::Person ? reason::user : reason::command);
}

void GlanceService::forward(const ParseResult &parsed, Reply reply) {
    const Request &request = parsed.request;
    if (m_engine.locked() && refusedWhileLocked(request.show.content)) {
        finish(parsed.id, errorReply(parsed.id, {ErrorCode::Locked, QStringLiteral("the session is locked")}),
               reply);
        return;
    }
    if (m_pending.size() >= kMaxForwards) {
        finish(parsed.id,
               errorReply(parsed.id,
                          {ErrorCode::Busy, QStringLiteral("too many requests wait for Home Assistant")}),
               reply);
        return;
    }
    m_pending.insert(parsed.id);
    const QJsonObject payload{
        {QStringLiteral("request_id"), parsed.id},
        {QStringLiteral("command"), commandNames().at(static_cast<int>(request.command))},
        {QStringLiteral("arguments"), request.arguments}};
    const QString id = parsed.id;
    const QStringList entities = entitiesOf(request);
    m_deps.bridge->forward(payload, [this, id, entities, reply](std::optional<Error> error) {
        m_pending.remove(id);
        if (error) {
            finish(id, errorReply(id, *error), reply);
            return;
        }
        const quint64 serial = ++m_serial;
        m_forwards.append({entities, serial});
        QTimer::singleShot(m_deps.forwardGiveUpMs, this, [this, serial] { giveUp(serial); });
        qCInfo(lcService) << "asked Home Assistant to resolve a camera";
        finish(id,
               okReply(id, {{QStringLiteral("overlay_id"), QJsonValue::Null},
                            {QStringLiteral("forwarded"), true}}),
               reply);
    });
}

void GlanceService::select(const QString &ref, const std::function<void()> &failed) {
    const Visible shown = m_deps.presenter->applied();
    // The time of a card can be over before the timer looked at the clock.
    if (m_engine.expire())
        changed(reason::timeout);
    const auto stillThere = [this, shown] {
        const Overlay *overlay = m_engine.find(shown.overlayId);
        return overlay && overlay->revision == shown.revision;
    };
    // The card is gone, or stays on screen only until its new content is.
    if (!stillThere())
        return;
    const QJsonObject arguments{{QStringLiteral("overlay_id"), shown.overlayId},
                                {QStringLiteral("ref"), ref}};
    const QJsonObject request{
        {QStringLiteral("request_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("command"), QStringLiteral("select")},
        {QStringLiteral("arguments"), arguments}};
    m_deps.bridge->forward(request, [this, shown, stillThere, failed](std::optional<Error> error) {
        qCInfo(lcService) << "a choice on a card was"
                          << (error ? errorCodeName(error->code) : QStringLiteral("delivered"));
        if (error) {
            failed();
        } else if (stillThere()) {
            m_engine.dismiss(shown.overlayId, false);
            changed(reason::user);
        }
    });
}

void GlanceService::giveUp(quint64 serial) {
    const auto it = std::find_if(m_forwards.begin(), m_forwards.end(),
                                 [serial](const Forward &forward) { return forward.serial == serial; });
    if (it == m_forwards.end())
        return; // Home Assistant answered in time.
    ShowSpec spec;
    spec.pauseMedia = m_deps.settings->settings().defaultPauseMedia;
    spec.content.type = QStringLiteral("notification");
    spec.content.title = QStringLiteral("Camera unavailable");
    spec.content.message = it->entities.join(QStringLiteral(", "));
    spec.content.icon = QStringLiteral("camera-off");
    spec.duration = 10;
    m_forwards.erase(it);
    qCInfo(lcService) << "Home Assistant did not answer a camera request in time";
    m_engine.show(spec, Origin::Person);
    changed(reason::user);
}

void GlanceService::cameraRefused(const QString &origin) {
    // Remembered as it would be stored, so allowing it is exactly this origin.
    if (normalizeOrigin(origin) != origin)
        return;
    if (m_pendingOrigin != origin) {
        m_pendingOrigin = origin;
        Q_EMIT pendingOriginChanged();
    }
    qCInfo(lcService) << "refused a camera from an origin that is not trusted";
    if (m_engine.locked())
        return;
    const qint64 now = m_deps.clock();
    for (auto it = m_blockedCards.begin(); it != m_blockedCards.end();) {
        if (now - it.value() >= kBlockedCardIntervalMs)
            it = m_blockedCards.erase(it);
        else
            ++it;
    }
    if (m_blockedCards.contains(origin) || m_blockedCards.size() >= kMaxBlockedCards)
        return;
    m_blockedCards.insert(origin, now);
    ShowSpec spec;
    spec.pauseMedia = m_deps.settings->settings().defaultPauseMedia;
    spec.content.type = QStringLiteral("notification");
    spec.content.title = QStringLiteral("Camera blocked");
    spec.content.message = QStringLiteral("Open Glance Settings to allow %1.").arg(origin);
    spec.content.icon = QStringLiteral("camera-off");
    spec.aspect = QStringLiteral("auto");
    spec.duration = 15;
    spec.key = QStringLiteral("camera-blocked");
    m_engine.show(spec, Origin::Person);
    changed(reason::user);
}

void GlanceService::forgetPendingOrigin() {
    if (m_pendingOrigin.isEmpty())
        return;
    m_pendingOrigin.clear();
    Q_EMIT pendingOriginChanged();
}

void GlanceService::finish(const QString &id, const QJsonObject &reply, const Reply &callback) {
    const QString text = encodeReply(reply);
    if (!id.isEmpty())
        m_cache.insert(id, text);
    callback(text);
}

void GlanceService::refreshSources(const QString &overlayId) {
    const Overlay *overlay = m_engine.active();
    if (!overlay || overlay->id != overlayId || !m_deps.bridge->present() ||
        !m_deps.bridge->features().requests)
        return;
    const auto request = refreshRequest(overlay->spec, overlay->key(), m_engine.msLeft());
    if (!request)
        return;
    Refresh &refresh = m_refreshes[overlayId];
    const qint64 now = m_deps.clock();
    if (refresh.count >= kMaxRefreshes || (refresh.count > 0 && now - refresh.at < kRefreshIntervalMs))
        return;
    refresh = {now, refresh.count + 1};
    qCInfo(lcService) << "asking Home Assistant again for a camera's signed addresses";
    // Forwarded like a person's entity-only request, so the answer replaces the overlay in place.
    runOwn(*request);
}

void GlanceService::changed(const QString &reason) {
    const Snapshot now = snapshotOf(m_engine);
    const QList<QJsonObject> events = overlayEvents(m_snapshot, now, reason);
    m_snapshot = now;
    for (const QJsonObject &event : events) {
        if (event.value(QStringLiteral("event")) == QLatin1String("dismissed")) {
            QJsonObject last = event;
            last.insert(QStringLiteral("at"), m_deps.clock() / 1000);
            m_lastDismissed = last;
        }
        Q_EMIT overlayEvent(event);
    }
    // Forget the refreshes of overlays that are gone.
    for (auto it = m_refreshes.begin(); it != m_refreshes.end();) {
        if (m_engine.active() && m_engine.active()->id == it.key())
            ++it;
        else
            it = m_refreshes.erase(it);
    }
    // An overlay's time starts when it is on screen.
    m_engine.setCounting(!m_deps.presenter->waits());
    // State (and StateChanged) go out before a surface that takes the keyboard is mapped, so the
    // bridge keeps reporting the application underneath as the active one (contracts, section 9).
    announce();
    m_deps.presenter->reconcile();
    // Only now: the view of a card takes keys until the presenter took it off.
    forgetCard();
    schedule();
    announce();
}

void GlanceService::carriedOut() {
    m_engine.setCounting(!m_deps.presenter->waits());
    // A card that was still on screen took keys until now.
    forgetCard();
    schedule();
    announce();
}

void GlanceService::forgetCard() {
    const Overlay *overlay = m_engine.find(m_deps.cards->last.overlayId);
    if (!overlay || overlay->spec.content.type != QLatin1String("card"))
        m_deps.cards->last = {};
}

void GlanceService::schedule() {
    const qint64 left = m_engine.msUntilNextExpiry();
    if (left < 0) {
        m_expiry.stop();
        return;
    }
    // A deadline holds by the clock, also when that was set or the machine slept, and a timer stands
    // still in a sleep.
    const qint64 longest = m_engine.hasDeadline() ? kClockCheckMs : 24 * 3600 * 1000LL;
    m_expiry.start(static_cast<int>(qMin(left, longest)));
}

void GlanceService::announce() {
    const QString text = QString::fromUtf8(QJsonDocument(stateJson()).toJson(QJsonDocument::Compact));
    if (text == m_announced)
        return;
    m_announced = text;
    Q_EMIT stateChanged();
    const QString name = state();
    if (name != m_announcedState) {
        m_announcedState = name;
        Q_EMIT stateNameChanged(name);
    }
}

} // namespace glance
