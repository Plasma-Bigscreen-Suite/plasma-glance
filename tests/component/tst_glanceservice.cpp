#include "cardspecs.h"
#include "fakebridge.h"
#include "fakescreensaver.h"
#include "geometry.h"
#include "harness.h"

#include <QJsonArray>
#include <QLoggingCategory>
#include <QPointer>
#include <QUuid>

using namespace testing;

namespace {

// An entity-only camera: only Home Assistant can resolve it.
QJsonObject cameraRequest(const QString &id) {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("command"), QStringLiteral("open")},
        {QStringLiteral("experience"), QStringLiteral("camera")},
        {QStringLiteral("params"), QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.door")}}}};
}

// The same camera, resolved to a stream the settings trust.
QJsonObject resolvedCamera(const QString &id) {
    const QJsonObject source{
        {QStringLiteral("kind"), QStringLiteral("mjpeg")},
        {QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/api/camera_proxy_stream/camera.door")}};
    const QJsonObject camera{{QStringLiteral("type"), QStringLiteral("camera")},
                             {QStringLiteral("entity"), QStringLiteral("camera.door")},
                             {QStringLiteral("sources"), QJsonArray{source}}};
    return {{QStringLiteral("id"), id},
            {QStringLiteral("command"), QStringLiteral("show")},
            {QStringLiteral("content"), camera}};
}

const QByteArray kTrustHa = "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}";

// The OverlayEvent payloads, also as "event:reason overlay_id".
struct EventLog {
    explicit EventLog(glance::GlanceService *service) {
        QObject::connect(
            service, &glance::GlanceService::overlayEvent, service, [this](const QJsonObject &event) {
                const QString reason = event.value(QStringLiteral("reason")).toString();
                names.append(event.value(QStringLiteral("event")).toString() +
                             (reason.isEmpty() ? QString() : QLatin1Char(':') + reason) + QLatin1Char(' ') +
                             event.value(QStringLiteral("overlay_id")).toString());
                all.append(event);
            });
    }
    QStringList take() { return std::exchange(names, {}); }

    QStringList names;
    QList<QJsonObject> all;
};

QJsonObject keyed(const QString &id, const QString &key, const QJsonObject &extra = {}) {
    QJsonObject request = notify(id, extra);
    request.insert(QStringLiteral("key"), key);
    return request;
}

// A list of films to choose from, with 60 seconds to do it.
QJsonObject filmCard(const QString &id, const QJsonObject &extra = {}, int count = 3) {
    QJsonObject request = command(id, QStringLiteral("show"), extra);
    request.insert(QStringLiteral("content"),
                   cardJson(QStringLiteral("list"), films(count), {{QStringLiteral("expires"), 60}}));
    return request;
}

// A card of posters with the keyboard, under the key "films"; `first` is the letter of its first
// reference (films() begins with B).
QJsonObject posterCard(const QString &id, int count = 3, char first = 'B', const QJsonObject &extra = {}) {
    QJsonArray items = films(count);
    for (int i = 0; i < count; ++i) {
        QJsonObject item = items.at(i).toObject();
        item.insert(QStringLiteral("ref"), QString(22, QLatin1Char(first + i)));
        items[i] = item;
    }
    QJsonObject more{{QStringLiteral("key"), QStringLiteral("films")},
                     {QStringLiteral("duration"), 0},
                     {QStringLiteral("presentation"), QStringLiteral("interactive")}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        more.insert(it.key(), it.value());
    QJsonObject request = command(id, QStringLiteral("show"), more);
    request.insert(
        QStringLiteral("content"),
        cardJson(QStringLiteral("poster_grid"), items,
                 {{QStringLiteral("expires"), 60},
                  {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("More"), 'x')}}}));
    return request;
}

QString footerOf(const Harness &h) {
    return h.window.provider->property("footerText").toString();
}

const QString kNoAnswer = QStringLiteral("Home Assistant did not answer");

// The first letter of the reference in every request the bridge got.
QString refsSent(const FakeBridge &bridge) {
    QString refs;
    for (const QString &request : bridge.requests)
        refs += QJsonDocument::fromJson(request.toUtf8())
                    .object()
                    .value(QStringLiteral("arguments"))
                    .toObject()
                    .value(QStringLiteral("ref"))
                    .toString()
                    .left(1);
    return refs;
}

QStringList g_log;

void capture(QtMsgType, const QMessageLogContext &, const QString &message) {
    g_log.append(message);
}

} // namespace

class GlanceServiceTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    void getStateShape() {
        Harness h;
        const QJsonObject reply = h.run(command(QStringLiteral("s1"), QStringLiteral("get_state")));
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(reply.value(QStringLiteral("id")).toString(), QStringLiteral("s1"));
        const QJsonObject state = resultOf(reply);
        QCOMPARE(state.value(QStringLiteral("protocol")).toInt(), 1);
        QCOMPARE(state.value(QStringLiteral("component")).toString(), QStringLiteral("glance"));
        QCOMPARE(state.value(QStringLiteral("version")).toString(), QStringLiteral("1.2.3"));
        QCOMPARE(state.value(QStringLiteral("ready")).toBool(), true);
        QCOMPARE(state.value(QStringLiteral("state")).toString(), QStringLiteral("idle"));
        QCOMPARE(state.value(QStringLiteral("capabilities")).toArray(),
                 QJsonArray::fromStringList(glance::commandNames()));
        QVERIFY(state.value(QStringLiteral("active")).isNull());
        QCOMPARE(state.value(QStringLiteral("queued")).toInt(), 0);
        QVERIFY(state.value(QStringLiteral("experience")).isNull());
        QCOMPARE(state.value(QStringLiteral("experiences")).toArray().size(), 7);
        QCOMPARE(state.value(QStringLiteral("interruption")).toBool(), false);
        QCOMPARE(state.value(QStringLiteral("features")).toArray(),
                 (QJsonArray{QStringLiteral("key_targets"), QStringLiteral("overlay_events"),
                             QStringLiteral("sound_takeover"), QStringLiteral("cards"),
                             QStringLiteral("card_select")}));
        QVERIFY(state.contains(QStringLiteral("sound")) && state.value(QStringLiteral("sound")).isNull());
        QVERIFY(state.value(QStringLiteral("last_dismissed")).isNull());
        QCOMPARE(h.service->stateJson(), state);
    }

    void showReturnsOverlayIdAndMaps() {
        Harness h;
        QSignalSpy names(h.service.get(), &glance::GlanceService::stateNameChanged);
        const QJsonObject reply = h.run(notify(QStringLiteral("a")));
        QCOMPARE(resultOf(reply).value(QStringLiteral("overlay_id")).toString(), QStringLiteral("t-1"));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        QCOMPARE(names.size(), 1);
        QCOMPARE(names.first().first().toString(), QStringLiteral("passive"));
        QVERIFY(h.window.shown);
        QCOMPARE(calls(),
                 (QStringList{QStringLiteral("surface.attach"), QStringLiteral("surface.configure passive"),
                              QStringLiteral("window.content notification"), QStringLiteral("window.show")}));
        // Notifications have their own height: 120 px at 1080p without a message.
        QCOMPARE(h.surface.last.size.height(), 120);
        QCOMPARE(&h.service->engine(), &h.service->engine());
    }

    void repeatedIdDoesNothingAgain() {
        Harness h;
        const QJsonObject first = h.run(notify(QStringLiteral("same")));
        const QJsonObject second = h.run(notify(QStringLiteral("same"), {{QStringLiteral("priority"), 99}}));
        QCOMPARE(second, first);
        QCOMPARE(h.service->engine().queue().size(), 0);
        // An error is remembered too.
        const QJsonObject bad = h.run(command(QStringLiteral("e"), QStringLiteral("dismiss"),
                                              {{QStringLiteral("overlay_id"), QStringLiteral("t-9")}}));
        QCOMPARE(codeOf(bad), QStringLiteral("not_found"));
        h.run(notify(QStringLiteral("other"), {{QStringLiteral("priority"), 90}}));
        QCOMPARE(h.run(command(QStringLiteral("e"), QStringLiteral("expand"))), bad);
    }

    void cacheKeeps128() {
        Harness h;
        const QJsonObject first = h.run(command(QStringLiteral("0"), QStringLiteral("toggle")));
        QCOMPARE(codeOf(first), QStringLiteral("not_found"));
        for (int i = 1; i <= 128; ++i)
            h.run(command(QString::number(i), QStringLiteral("get_state")));
        h.run(notify(QStringLiteral("x")));
        // The first id was evicted: the toggle runs again and now finds the overlay.
        QCOMPARE(h.run(command(QStringLiteral("0"), QStringLiteral("toggle")))
                     .value(QStringLiteral("ok"))
                     .toBool(),
                 true);
    }

    void errorWithoutIdHasEmptyId() {
        Harness h;
        const QJsonObject reply = h.run(QByteArray("not json"));
        QCOMPARE(reply.value(QStringLiteral("id")).toString(), QString());
        QCOMPARE(codeOf(reply), QStringLiteral("invalid_request"));
    }

    void stateChangedOnlyOnRealChange() {
        Harness h;
        QSignalSpy spy(h.service.get(), &glance::GlanceService::stateChanged);
        h.run(command(QStringLiteral("1"), QStringLiteral("get_state")));
        h.run(command(QStringLiteral("2"), QStringLiteral("get_state")));
        QCOMPARE(spy.size(), 0);
        h.run(notify(QStringLiteral("3")));
        QCOMPARE(spy.size(), 1);
        h.run(command(QStringLiteral("4"), QStringLiteral("minimize")));
        QCOMPARE(spy.size(), 1);
    }

    void expiryDismisses() {
        Harness h;
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("duration"), 1}}));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        // The timer fires before the clock moved: nothing expires and the timer is set again.
        QTest::qWait(1100);
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        h.now += 1000;
        QTRY_COMPARE_WITH_TIMEOUT(h.service->state(), QStringLiteral("idle"), 3000);
        QVERIFY(!h.window.shown);
    }

    void lockedRefusesAndDismisses() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        Harness h;
        h.run(notify(QStringLiteral("a")));
        QTRY_COMPARE(h.service->state(), QStringLiteral("passive"));
        saver.setActive(true);
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QCOMPARE(codeOf(h.run(notify(QStringLiteral("b")))), QStringLiteral("locked"));
        const QJsonObject camera{
            {QStringLiteral("id"), QStringLiteral("c")},
            {QStringLiteral("command"), QStringLiteral("open")},
            {QStringLiteral("experience"), QStringLiteral("camera")},
            {QStringLiteral("params"), QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.d")}}}};
        QCOMPARE(codeOf(h.run(camera)), QStringLiteral("locked"));
        saver.setActive(false);
        QTRY_VERIFY(!h.lock->locked());
        QVERIFY(h.run(notify(QStringLiteral("d"))).value(QStringLiteral("ok")).toBool());
    }

    void startsLocked() {
        FakeScreenSaver saver(true);
        QVERIFY(saver.start());
        Harness h;
        QTRY_VERIFY(h.lock->locked());
        QCOMPARE(codeOf(h.run(notify(QStringLiteral("a")))), QStringLiteral("locked"));
    }

    void untrustedUrl() {
        Harness h;
        const QJsonObject image{{QStringLiteral("type"), QStringLiteral("image")},
                                {QStringLiteral("url"), QStringLiteral("https://ha.lan:8123/a.jpg")}};
        QJsonObject request = notify(QStringLiteral("a"));
        request.insert(QStringLiteral("content"), image);
        QCOMPARE(codeOf(h.run(request)), QStringLiteral("untrusted"));
    }

    // A camera from an origin that is not trusted: the reply names it, Glance remembers it as waiting
    // to be allowed (never trusting it), and a card says so, at most once per origin in ten minutes.
    void untrustedCameraIsRememberedAndExplained() {
        Harness h;
        QSignalSpy pending(h.service.get(), &glance::GlanceService::pendingOriginChanged);
        QCOMPARE(h.service->pendingOrigin(), QString());
        QJsonObject reply = h.run(resolvedCamera(QStringLiteral("a")));
        QCOMPARE(codeOf(reply), QStringLiteral("untrusted"));
        QCOMPARE(reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("origin")).toString(),
                 QStringLiteral("http://127.0.0.1:1"));
        QCOMPARE(h.service->pendingOrigin(), QStringLiteral("http://127.0.0.1:1"));
        QCOMPARE(pending.size(), 1);
        QVERIFY(h.settings->settings().trustedOrigins.isEmpty());
        const QJsonObject active = h.service->stateJson().value(QStringLiteral("active")).toObject();
        QCOMPARE(active.value(QStringLiteral("key")).toString(), QStringLiteral("camera-blocked"));
        QCOMPARE(active.value(QStringLiteral("title")).toString(), QStringLiteral("Camera blocked"));
        QCOMPARE(active.value(QStringLiteral("content_type")).toString(), QStringLiteral("notification"));
        QCOMPARE(h.service->engine().active()->spec.content.message,
                 QStringLiteral("Open Glance Settings to allow http://127.0.0.1:1."));
        // The same origin again: no new card while the first one is recent.
        h.run(command(QStringLiteral("d1"), QStringLiteral("dismiss")));
        QCOMPARE(codeOf(h.run(resolvedCamera(QStringLiteral("b")))), QStringLiteral("untrusted"));
        QVERIFY(h.service->stateJson().value(QStringLiteral("active")).isNull());
        QCOMPARE(pending.size(), 1);
        // Ten minutes later it may be shown again.
        h.now += glance::kBlockedCardIntervalMs;
        QCOMPARE(codeOf(h.run(resolvedCamera(QStringLiteral("c")))), QStringLiteral("untrusted"));
        QCOMPARE(
            h.service->stateJson().value(QStringLiteral("active")).toObject().value(QStringLiteral("key")),
            QJsonValue(QStringLiteral("camera-blocked")));
        // A picture from an untrusted origin is refused as before, without an origin or a card.
        h.run(command(QStringLiteral("d2"), QStringLiteral("dismiss")));
        QJsonObject image = notify(QStringLiteral("e"));
        image.insert(QStringLiteral("content"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("image")},
                                 {QStringLiteral("url"), QStringLiteral("https://pictures.lan/a.jpg")}});
        reply = h.run(image);
        QCOMPARE(codeOf(reply), QStringLiteral("untrusted"));
        QVERIFY(!reply.value(QStringLiteral("error")).toObject().contains(QStringLiteral("origin")));
        QCOMPARE(h.service->pendingOrigin(), QStringLiteral("http://127.0.0.1:1"));
        QVERIFY(h.service->stateJson().value(QStringLiteral("active")).isNull());
        // Forgetting clears it once.
        h.service->forgetPendingOrigin();
        h.service->forgetPendingOrigin();
        QCOMPARE(h.service->pendingOrigin(), QString());
        QCOMPARE(pending.size(), 2);
    }

    void blockedCardsAreBounded() {
        Harness h;
        for (int i = 0; i <= glance::kMaxBlockedCards; ++i) {
            QJsonObject request = resolvedCamera(QStringLiteral("r%1").arg(i));
            QJsonObject content = request.value(QStringLiteral("content")).toObject();
            content.insert(QStringLiteral("sources"),
                           QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("snapshot")},
                                                  {QStringLiteral("url"),
                                                   QStringLiteral("http://ha%1.lan:8123/api/x").arg(i)}}});
            request.insert(QStringLiteral("content"), content);
            QCOMPARE(codeOf(h.run(request)), QStringLiteral("untrusted"));
            QCOMPARE(h.service->pendingOrigin(), QStringLiteral("http://ha%1.lan:8123").arg(i));
            const bool card = !h.service->stateJson().value(QStringLiteral("active")).isNull();
            QCOMPARE(card, i < glance::kMaxBlockedCards);
            h.run(command(QStringLiteral("d%1").arg(i), QStringLiteral("dismiss")));
        }
    }

    void noBlockedCardWhileLocked() {
        FakeScreenSaver saver(true);
        QVERIFY(saver.start());
        Harness h;
        QTRY_VERIFY(h.lock->locked());
        QCOMPARE(codeOf(h.run(resolvedCamera(QStringLiteral("a")))), QStringLiteral("untrusted"));
        QCOMPARE(h.service->pendingOrigin(), QStringLiteral("http://127.0.0.1:1"));
        QCOMPARE(h.service->state(), QStringLiteral("idle"));
        // Unlocked, the next refusal shows it: none was counted while locked.
        saver.setActive(false);
        QTRY_VERIFY(!h.lock->locked());
        QCOMPARE(codeOf(h.run(resolvedCamera(QStringLiteral("b")))), QStringLiteral("untrusted"));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
    }

    void trustingThePendingOriginClearsIt() {
        Harness h;
        QCOMPARE(codeOf(h.run(resolvedCamera(QStringLiteral("a")))), QStringLiteral("untrusted"));
        QSignalSpy changed(h.settings.get(), &glance::SettingsStore::changed);
        // Another origin trusted: still waiting.
        h.writeSettings("{\"trusted_origins\": [\"http://ha.lan:8123\"]}");
        QVERIFY(changed.wait(5000));
        QCOMPARE(h.service->pendingOrigin(), QStringLiteral("http://127.0.0.1:1"));
        h.writeSettings(kTrustHa);
        QVERIFY(changed.wait(5000));
        QCOMPARE(h.service->pendingOrigin(), QString());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(h.run(resolvedCamera(QStringLiteral("b"))).value(QStringLiteral("ok")).toBool());
        QCOMPARE(
            h.service->stateJson().value(QStringLiteral("active")).toObject().value(QStringLiteral("camera")),
            QJsonValue(QStringLiteral("camera.door")));
    }

    void settingsReloadChangesTrust() {
        Harness h;
        QJsonObject request{
            {QStringLiteral("id"), QStringLiteral("a")},
            {QStringLiteral("command"), QStringLiteral("open")},
            {QStringLiteral("experience"), QStringLiteral("image")},
            {QStringLiteral("params"),
             QJsonObject{{QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/a.png")}}}};
        QCOMPARE(codeOf(h.run(request)), QStringLiteral("untrusted"));
        QSignalSpy changed(h.settings.get(), &glance::SettingsStore::changed);
        h.writeSettings("{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        QVERIFY(changed.wait(5000));
        request.insert(QStringLiteral("id"), QStringLiteral("b"));
        QCOMPARE(codeOf(h.run(request)), QString());
        // The picture provider loads it (here: nothing listens, so it fails).
        QTRY_VERIFY(h.window.provider);
        QCOMPARE(h.window.provider->view().fileName(), QStringLiteral("PictureView.qml"));
        QTRY_COMPARE(h.window.provider->status(), QStringLiteral("error"));
    }

    void originFromSender() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        // A person's fullscreen experience is never preempted ...
        QJsonObject controls = command(QStringLiteral("a"), QStringLiteral("open"),
                                       {{QStringLiteral("experience"), QStringLiteral("tv-controls")}});
        h.run(controls, QStringLiteral(":1.500"));
        h.run(notify(QStringLiteral("b"), {{QStringLiteral("priority"), 100}}), bridge.uniqueName());
        QCOMPARE(h.service->engine().active()->spec.content.type, QStringLiteral("tv-controls"));
        // ... an automation's is.
        h.run(command(QStringLiteral("c"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        controls.insert(QStringLiteral("id"), QStringLiteral("d"));
        h.run(controls, bridge.uniqueName());
        h.run(notify(QStringLiteral("e"), {{QStringLiteral("priority"), 100}}), bridge.uniqueName());
        QTRY_COMPARE(h.service->engine().active()->spec.content.type, QStringLiteral("notification"));
    }

    void queueNinthIsBusy() {
        Harness h;
        for (int i = 0; i < 9; ++i)
            QVERIFY(h.run(notify(QString::number(i))).value(QStringLiteral("ok")).toBool());
        QCOMPARE(codeOf(h.run(notify(QStringLiteral("9")))), QStringLiteral("busy"));
        QCOMPARE(resultOf(h.run(command(QStringLiteral("s"), QStringLiteral("get_state"))))
                     .value(QStringLiteral("queued"))
                     .toInt(),
                 8);
    }

    void commandsReachTheEngine() {
        Harness h;
        const QString id =
            resultOf(h.run(notify(QStringLiteral("a")))).value(QStringLiteral("overlay_id")).toString();
        QVERIFY(h.run(command(QStringLiteral("b"), QStringLiteral("expand"),
                              {{QStringLiteral("overlay_id"), id}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        h.run(command(QStringLiteral("c"), QStringLiteral("toggle")));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QCOMPARE(h.service->state(), QStringLiteral("idle"));
    }

    void forwardedCameraIsAPersonsRequest() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa);
        QTRY_VERIFY(h.bridge->present());
        const QJsonObject reply = h.run(cameraRequest(QStringLiteral("f1")));
        QCOMPARE(reply.value(QStringLiteral("ok")).toBool(), true);
        QVERIFY(resultOf(reply).value(QStringLiteral("overlay_id")).isNull());
        QCOMPARE(resultOf(reply).value(QStringLiteral("forwarded")).toBool(), true);
        QCOMPARE(bridge.requests.size(), 1);
        const QJsonObject payload = QJsonDocument::fromJson(bridge.requests.first().toUtf8()).object();
        QCOMPARE(payload.value(QStringLiteral("request_id")).toString(), QStringLiteral("f1"));
        QCOMPARE(payload.value(QStringLiteral("command")).toString(), QStringLiteral("open"));
        QVERIFY(payload.value(QStringLiteral("arguments")).isObject());
        // Home Assistant answers through the bridge with the resolved stream: a person's request.
        h.run(resolvedCamera(QStringLiteral("r1")), bridge.uniqueName());
        QCOMPARE(h.service->engine().active()->person, true);
        // A second answer for the same camera is an automation's.
        h.run(command(QStringLiteral("x"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        h.run(resolvedCamera(QStringLiteral("r2")), bridge.uniqueName());
        QCOMPARE(h.service->engine().active()->person, false);
    }

    void forwardWithoutBridgeIsUnavailable() {
        Harness h(200);
        QCOMPARE(codeOf(h.run(cameraRequest(QStringLiteral("f")))), QStringLiteral("unavailable"));
    }

    void forwardErrorIsPassedOn() {
        FakeBridge bridge;
        bridge.requestsReply = QStringLiteral(
            "{\"id\":\"\",\"ok\":false,\"error\":{\"code\":\"unavailable\",\"message\":\"no\"}}");
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        QCOMPARE(codeOf(h.run(cameraRequest(QStringLiteral("f")))), QStringLiteral("unavailable"));
        // An error is not a delivery: nothing to give up on later.
        QTest::qWait(50);
        QVERIFY(!h.service->engine().active());
    }

    void forwardGivesUpAndShowsCameraUnavailable() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa, 100);
        QTRY_VERIFY(h.bridge->present());
        QVERIFY(h.run(cameraRequest(QStringLiteral("f"))).value(QStringLiteral("ok")).toBool());
        QTRY_VERIFY(h.service->engine().active());
        const glance::Overlay *overlay = h.service->engine().active();
        QCOMPARE(overlay->spec.content.type, QStringLiteral("notification"));
        QCOMPARE(overlay->spec.content.title, QStringLiteral("Camera unavailable"));
        QCOMPARE(overlay->spec.content.message, QStringLiteral("camera.door"));
        // The late answer no longer counts as the person's.
        h.run(resolvedCamera(QStringLiteral("r")), bridge.uniqueName());
        QTRY_COMPARE(h.service->engine().active()->spec.content.type, QStringLiteral("notification"));
    }

    void answeredForwardDoesNotGiveUp() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa, 100);
        QTRY_VERIFY(h.bridge->present());
        h.run(cameraRequest(QStringLiteral("f")));
        h.run(resolvedCamera(QStringLiteral("r")), bridge.uniqueName());
        QTest::qWait(300);
        QCOMPARE(h.service->engine().active()->spec.content.type, QStringLiteral("camera"));
        QCOMPARE(h.service->engine().queue().size(), 0);
    }

    void forwardsAreLimited() {
        FakeBridge bridge;
        bridge.requestsReply = QStringLiteral("org.silent");
        QVERIFY(bridge.start());
        Harness h(2000);
        QTRY_VERIFY(h.bridge->present());
        QList<QJsonObject> replies;
        for (int i = 0; i < 5; ++i)
            h.service->execute(QJsonDocument(cameraRequest(QString::number(i))).toJson(),
                               QStringLiteral(":1.9"), [&](const QString &reply) {
                                   replies.append(QJsonDocument::fromJson(reply.toUtf8()).object());
                               });
        // The fifth is refused at once; the first is still running.
        QCOMPARE(replies.size(), 1);
        QCOMPARE(codeOf(replies.first()), QStringLiteral("busy"));
        QCOMPARE(codeOf(h.run(cameraRequest(QStringLiteral("0")))), QStringLiteral("busy"));
        QTRY_COMPARE_WITH_TIMEOUT(replies.size(), 5, 5000);
        QCOMPARE(codeOf(replies.last()), QStringLiteral("timeout"));
    }

    void backKeyGoesOneStepBack() {
        Harness h;
        h.run(notify(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_COMPARE(h.service->state(), QStringLiteral("fullscreen"));
        h.window.pressBack();
        QTRY_COMPARE(h.service->state(), QStringLiteral("passive"));
    }

    void backClosesTvControls() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(command(QStringLiteral("a"), QStringLiteral("open"),
                      {{QStringLiteral("experience"), QStringLiteral("tv-controls")}}));
        QTRY_VERIFY(h.window.provider);
        QCOMPARE(h.window.provider->view().fileName(), QStringLiteral("ControlsView.qml"));
        QCOMPARE(h.window.provider->status(), QStringLiteral("ready"));
        QVERIFY(h.controls->active());
        // The panel does not take Back: it closes the experience.
        QVERIFY(!h.window.provider->handleKey(Qt::Key_Escape));
        h.window.pressBack();
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QVERIFY(!h.controls->active());
    }

    // A remote button pressed twice, each press with a new request id: one menu, placed as a side
    // panel on the left inside the overscan-safe margin.
    void tvControlsTwiceIsOneMenu() {
        Harness h;
        const QJsonObject first =
            h.run(command(QStringLiteral("a"), QStringLiteral("open"),
                          {{QStringLiteral("experience"), QStringLiteral("tv-controls")}}));
        const QJsonObject second =
            h.run(command(QStringLiteral("b"), QStringLiteral("open"),
                          {{QStringLiteral("experience"), QStringLiteral("tv-controls")}}));
        QVERIFY(second.value(QStringLiteral("ok")).toBool());
        QCOMPARE(resultOf(second).value(QStringLiteral("overlay_id")),
                 resultOf(first).value(QStringLiteral("overlay_id")));
        QCOMPARE(h.service->stateJson().value(QStringLiteral("queued")).toInt(), 0);
        QTRY_VERIFY(h.window.provider);
        QCOMPARE(h.surface.last.anchors, Qt::TopEdge | Qt::LeftEdge);
        QCOMPARE(h.surface.last.margins, QMargins(96, 54, 0, 0));
        QCOMPARE(h.surface.last.size, QSize(glance::menuLayout(QSize(1920, 1080), 0.05).panel.size()));
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        h.window.pressBack();
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
    }

    // Plasma Assist's cards: shown above the application, closed by Back, refused while locked.
    void timerAndWeatherCards() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        Harness h;
        const QJsonObject timer{{QStringLiteral("ends_at"), 1'700'000'300},
                                {QStringLiteral("duration"), 300},
                                {QStringLiteral("label"), QStringLiteral("Tea")}};
        QVERIFY(h.run(command(QStringLiteral("t"), QStringLiteral("open"),
                              {{QStringLiteral("experience"), QStringLiteral("timer")},
                               {QStringLiteral("params"), timer},
                               {QStringLiteral("presentation"), QStringLiteral("interactive")}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QTRY_VERIFY(h.window.provider);
        QCOMPARE(h.service->state(), QStringLiteral("interactive"));
        QCOMPARE(h.window.provider->view().fileName(), QStringLiteral("TimerView.qml"));
        QCOMPARE(h.window.provider->property("text").toString(), QStringLiteral("05:00"));
        QCOMPARE(h.window.provider->property("title").toString(), QStringLiteral("Tea"));
        // A card, not the whole screen.
        QVERIFY(h.surface.last.size.width() < 1920);
        QCOMPARE(resultOf(h.run(command(QStringLiteral("s"), QStringLiteral("get_state"))))
                     .value(QStringLiteral("active"))
                     .toObject()
                     .value(QStringLiteral("content_type"))
                     .toString(),
                 QStringLiteral("timer"));
        h.window.pressBack();
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));

        const QJsonObject weather{
            {QStringLiteral("current"), QJsonObject{{QStringLiteral("condition"), QStringLiteral("sunny")},
                                                    {QStringLiteral("temperature"), 21},
                                                    {QStringLiteral("unit"), QStringLiteral("°C")}}}};
        QVERIFY(h.run(command(QStringLiteral("w"), QStringLiteral("open"),
                              {{QStringLiteral("experience"), QStringLiteral("weather")},
                               {QStringLiteral("params"), weather}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QTRY_VERIFY(h.window.provider);
        QCOMPARE(h.service->stateJson().value(QStringLiteral("experience")).toString(),
                 QStringLiteral("weather"));
        QCOMPARE(h.window.provider->view().fileName(), QStringLiteral("WeatherView.qml"));
        QCOMPARE(h.window.provider->property("temperature").toString(), QStringLiteral("21°C"));

        saver.setActive(true);
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QCOMPARE(codeOf(h.run(command(QStringLiteral("w2"), QStringLiteral("open"),
                                      {{QStringLiteral("experience"), QStringLiteral("weather")},
                                       {QStringLiteral("params"), weather}}))),
                 QStringLiteral("locked"));
        QCOMPARE(codeOf(h.run(command(QStringLiteral("t2"), QStringLiteral("open"),
                                      {{QStringLiteral("experience"), QStringLiteral("timer")},
                                       {QStringLiteral("params"), timer}}))),
                 QStringLiteral("locked"));
    }

    void refreshAsksAgainUnderTheOverlaysKey() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa);
        QTRY_VERIFY(h.bridge->features().requests);
        const QString id = resultOf(h.run(resolvedCamera(QStringLiteral("a"))))
                               .value(QStringLiteral("overlay_id"))
                               .toString();
        QTRY_VERIFY(h.window.provider);
        Q_EMIT h.window.provider->sourcesExpired();
        QTRY_COMPARE(bridge.requests.size(), 1);
        const QJsonObject payload = QJsonDocument::fromJson(bridge.requests.first().toUtf8()).object();
        QCOMPARE(payload.value(QStringLiteral("command")).toString(), QStringLiteral("show"));
        const QJsonObject arguments = payload.value(QStringLiteral("arguments")).toObject();
        QCOMPARE(arguments.value(QStringLiteral("key")).toString(), QStringLiteral("glance.") + id);
        const QJsonObject content = arguments.value(QStringLiteral("content")).toObject();
        QCOMPARE(content.value(QStringLiteral("entity")).toString(), QStringLiteral("camera.door"));
        QVERIFY(!content.contains(QStringLiteral("sources")));
        // The overlay is still up, untouched, until Home Assistant answers.
        QCOMPARE(h.service->engine().active()->id, id);
        // The answer replaces it in place and counts as the person's.
        QJsonObject answer = resolvedCamera(QStringLiteral("r1"));
        answer.insert(QStringLiteral("key"), QStringLiteral("glance.") + id);
        QCOMPARE(resultOf(h.run(answer, bridge.uniqueName())).value(QStringLiteral("overlay_id")).toString(),
                 id);
        QCOMPARE(h.service->engine().active()->revision, 1);
        QVERIFY(h.service->engine().active()->person);
    }

    void refreshIsRateLimited() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa);
        QTRY_VERIFY(h.bridge->features().requests);
        QJsonObject request = resolvedCamera(QStringLiteral("a"));
        request.insert(QStringLiteral("duration"), 0);
        const QString id = resultOf(h.run(request)).value(QStringLiteral("overlay_id")).toString();
        QTRY_VERIFY(h.window.provider);
        // Once a minute ...
        Q_EMIT h.presenter->sourcesExpired(id);
        Q_EMIT h.presenter->sourcesExpired(id);
        QTRY_COMPARE(bridge.requests.size(), 1);
        h.now += glance::kRefreshIntervalMs - 1;
        Q_EMIT h.presenter->sourcesExpired(id);
        QTest::qWait(100);
        QCOMPARE(bridge.requests.size(), 1);
        // ... five times per overlay.
        for (int i = 2; i <= 6; ++i) {
            h.now += glance::kRefreshIntervalMs;
            Q_EMIT h.presenter->sourcesExpired(id);
            QTRY_COMPARE(bridge.requests.size(), qMin(i, glance::kMaxRefreshes));
        }
        QTest::qWait(100);
        QCOMPARE(bridge.requests.size(), glance::kMaxRefreshes);
        // Until dismissed: forever.
        QCOMPARE(QJsonDocument::fromJson(bridge.requests.last().toUtf8())
                     .object()
                     .value(QStringLiteral("arguments"))
                     .toObject()
                     .value(QStringLiteral("duration"))
                     .toInt(),
                 0);
        // A new overlay starts afresh.
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        const QString next = resultOf(h.run(resolvedCamera(QStringLiteral("b"))))
                                 .value(QStringLiteral("overlay_id"))
                                 .toString();
        Q_EMIT h.presenter->sourcesExpired(next);
        QTRY_COMPARE(bridge.requests.size(), glance::kMaxRefreshes + 1);
    }

    void noRefreshWithoutBridge() {
        BridgeInterfaces interfaces;
        interfaces.requests = false;
        FakeBridge bridge(interfaces);
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa);
        QTRY_VERIFY(h.bridge->features().interruptions);
        const QString id = resultOf(h.run(resolvedCamera(QStringLiteral("a"))))
                               .value(QStringLiteral("overlay_id"))
                               .toString();
        Q_EMIT h.presenter->sourcesExpired(id);
        bridge.stop();
        QTRY_VERIFY(!h.bridge->present());
        Q_EMIT h.presenter->sourcesExpired(id);
        QTest::qWait(100);
        QVERIFY(!has(QStringLiteral("bridge.Requests")));
        QCOMPARE(h.service->engine().queue().size(), 0);
    }

    void refreshOnlyForTheVisibleCamera() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h(1500, kTrustHa);
        QTRY_VERIFY(h.bridge->features().requests);
        // Not the visible overlay.
        Q_EMIT h.presenter->sourcesExpired(QStringLiteral("t-9"));
        const QString id =
            resultOf(h.run(notify(QStringLiteral("n")))).value(QStringLiteral("overlay_id")).toString();
        Q_EMIT h.presenter->sourcesExpired(QStringLiteral("t-9"));
        // Not a camera.
        Q_EMIT h.presenter->sourcesExpired(id);
        QTest::qWait(100);
        QVERIFY(bridge.requests.isEmpty());
    }

    // A doorbell overlay from Home Assistant stays until it is dismissed, and every step of it is
    // told, with why it went away.
    void doorbellLifecycleFromHomeAssistant() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        EventLog log(h.service.get());
        const QJsonObject shown =
            h.run(keyed(QStringLiteral("a"), QStringLiteral("doorbell"), {{QStringLiteral("duration"), 0}}),
                  bridge.uniqueName());
        QCOMPARE(resultOf(shown).value(QStringLiteral("overlay_id")).toString(), QStringLiteral("t-1"));
        QCOMPARE(log.take(), QStringList{QStringLiteral("shown t-1")});
        // No timer: an hour later it is still there.
        QVERIFY(resultOf(h.run(command(QStringLiteral("s"), QStringLiteral("get_state"))))
                    .value(QStringLiteral("active"))
                    .toObject()
                    .value(QStringLiteral("expires_at"))
                    .isNull());
        h.now += 3600 * 1000;
        QCOMPARE(h.service->engine().msUntilExpiry(), -1);
        // Someone rings again: the same overlay, updated.
        h.run(keyed(QStringLiteral("b"), QStringLiteral("doorbell"), {{QStringLiteral("duration"), 0}}),
              bridge.uniqueName());
        QCOMPARE(log.take(), QStringList{QStringLiteral("updated t-1")});
        QVERIFY(h.run(command(QStringLiteral("c"), QStringLiteral("expand"),
                              {{QStringLiteral("key"), QStringLiteral("doorbell")}}),
                      bridge.uniqueName())
                    .value(QStringLiteral("ok"))
                    .toBool());
        QTRY_COMPARE(h.service->state(), QStringLiteral("fullscreen"));
        QCOMPARE(log.take(), QStringList{QStringLiteral("expanded t-1")});
        h.window.pressBack();
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        QCOMPARE(log.take(), QStringList{QStringLiteral("minimized t-1")});
        QVERIFY(h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"),
                              {{QStringLiteral("key"), QStringLiteral("doorbell")}}),
                      bridge.uniqueName())
                    .value(QStringLiteral("ok"))
                    .toBool());
        QCOMPARE(log.take(), QStringList{QStringLiteral("dismissed:command t-1")});
        const QJsonObject last = resultOf(h.run(command(QStringLiteral("e"), QStringLiteral("get_state"))))
                                     .value(QStringLiteral("last_dismissed"))
                                     .toObject();
        QCOMPARE(last.value(QStringLiteral("overlay_id")).toString(), QStringLiteral("t-1"));
        QCOMPARE(last.value(QStringLiteral("key")).toString(), QStringLiteral("doorbell"));
        QCOMPARE(last.value(QStringLiteral("reason")).toString(), QStringLiteral("command"));
        QCOMPARE(last.value(QStringLiteral("event")).toString(), QStringLiteral("dismissed"));
        QCOMPARE(last.value(QStringLiteral("at")).toInteger(), h.now / 1000);
    }

    void reasons() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        Harness h;
        EventLog log(h.service.get());
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("duration"), 1}}));
        h.now += 1000;
        QTRY_COMPARE_WITH_TIMEOUT(h.service->state(), QStringLiteral("idle"), 3000);
        QCOMPARE(log.take(),
                 (QStringList{QStringLiteral("shown t-1"), QStringLiteral("dismissed:timeout t-1")}));
        // A person: a command from the remote or the command line, and Back on an experience.
        h.run(notify(QStringLiteral("b")));
        h.run(command(QStringLiteral("c"), QStringLiteral("dismiss")));
        QCOMPARE(log.take(),
                 (QStringList{QStringLiteral("shown t-2"), QStringLiteral("dismissed:user t-2")}));
        h.run(command(QStringLiteral("d"), QStringLiteral("open"),
                      {{QStringLiteral("experience"), QStringLiteral("tv-controls")}}));
        h.window.pressBack();
        QCOMPARE(log.take(),
                 (QStringList{QStringLiteral("shown t-3"), QStringLiteral("dismissed:user t-3")}));
        // A higher priority overlay hides the one shown until it is gone.
        h.run(notify(QStringLiteral("e")));
        h.run(notify(QStringLiteral("f"), {{QStringLiteral("priority"), 90}}));
        QCOMPARE(log.take(), (QStringList{QStringLiteral("shown t-4"), QStringLiteral("hidden:preempted t-4"),
                                          QStringLiteral("shown t-5")}));
        saver.setActive(true);
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QCOMPARE(log.take(), (QStringList{QStringLiteral("dismissed:locked t-5"),
                                          QStringLiteral("dismissed:locked t-4")}));
    }

    void keyTargets() {
        Harness h;
        EventLog log(h.service.get());
        h.run(keyed(QStringLiteral("a"), QStringLiteral("doorbell")));
        h.run(keyed(QStringLiteral("b"), QStringLiteral("parcel"), {{QStringLiteral("priority"), 10}}));
        const QJsonObject unknown = h.run(command(QStringLiteral("c"), QStringLiteral("expand"),
                                                  {{QStringLiteral("key"), QStringLiteral("garden")}}));
        QCOMPARE(codeOf(unknown), QStringLiteral("not_found"));
        QCOMPARE(
            unknown.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString(),
            QStringLiteral("no overlay has this key"));
        const QJsonObject waiting = h.run(command(QStringLiteral("d"), QStringLiteral("minimize"),
                                                  {{QStringLiteral("key"), QStringLiteral("parcel")}}));
        QCOMPARE(codeOf(waiting), QStringLiteral("not_found"));
        QCOMPARE(
            waiting.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString(),
            QStringLiteral("the overlay is waiting, not shown"));
        log.take();
        // A waiting overlay is dismissed by its key, and nothing on screen changes.
        QVERIFY(h.run(command(QStringLiteral("e"), QStringLiteral("dismiss"),
                              {{QStringLiteral("key"), QStringLiteral("parcel")}}))
                    .value(QStringLiteral("ok"))
                    .toBool());
        QCOMPARE(log.take(), QStringList{QStringLiteral("dismissed:user t-2")});
        QCOMPARE(h.service->engine().active()->id, QStringLiteral("t-1"));
        // `all` dismisses everything, whatever the key.
        QVERIFY(
            h.run(command(QStringLiteral("f"), QStringLiteral("dismiss"),
                          {{QStringLiteral("key"), QStringLiteral("garden")}, {QStringLiteral("all"), true}}))
                .value(QStringLiteral("ok"))
                .toBool());
        QCOMPARE(h.service->state(), QStringLiteral("idle"));
    }

    // A camera that is gone does not keep a card up for ever, also one shown until dismissed.
    void cameraThatGivesUpIsDismissed() {
        Harness h(1500, kTrustHa);
        EventLog log(h.service.get());
        QJsonObject request = resolvedCamera(QStringLiteral("a"));
        request.insert(QStringLiteral("duration"), 0);
        h.run(request);
        QTRY_VERIFY(h.window.provider);
        // Only the overlay on screen goes.
        Q_EMIT h.presenter->contentGaveUp(QStringLiteral("t-9"));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        Q_EMIT h.window.provider->gaveUp();
        QCOMPARE(h.service->state(), QStringLiteral("idle"));
        QCOMPARE(log.take(),
                 (QStringList{QStringLiteral("shown t-1"), QStringLiteral("dismissed:error t-1")}));
        QCOMPARE(log.all.last().value(QStringLiteral("camera")).toString(), QStringLiteral("camera.door"));
        Q_EMIT h.presenter->contentGaveUp(QStringLiteral("t-1"));
        QVERIFY(log.take().isEmpty());
    }

    // What get_state says about cards: all seven layouts, and that a choice on them comes back.
    void cardStateAdvertised() {
        Harness h;
        const QJsonObject state = h.service->stateJson();
        QCOMPARE(state.value(QStringLiteral("card_schema")).toInt(), 1);
        QCOMPARE(state.value(QStringLiteral("card_layouts")).toArray(),
                 (QJsonArray{QStringLiteral("text"), QStringLiteral("key_value"), QStringLiteral("list"),
                             QStringLiteral("poster_grid"), QStringLiteral("chart"),
                             QStringLiteral("comparison"), QStringLiteral("steps")}));
        const QJsonArray features = state.value(QStringLiteral("features")).toArray();
        QVERIFY(features.contains(QStringLiteral("cards")));
        QVERIFY(features.contains(QStringLiteral("card_select")));
    }

    void cardRefusedWhileLocked() {
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        Harness h;
        EventLog log(h.service.get());
        const auto show = [&h](const QString &id) {
            return h.run(command(id, QStringLiteral("show"),
                                 {{QStringLiteral("content"),
                                   cardJson(QStringLiteral("text"), textItems({QStringLiteral("Hi")}))}}));
        };
        QVERIFY(show(QStringLiteral("a")).value(QStringLiteral("ok")).toBool());
        QTRY_VERIFY(h.window.provider);
        QCOMPARE(h.window.provider->view().fileName(), QStringLiteral("CardTextView.qml"));
        saver.setActive(true);
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QCOMPARE(log.take(),
                 (QStringList{QStringLiteral("shown t-1"), QStringLiteral("dismissed:locked t-1")}));
        QCOMPARE(codeOf(show(QStringLiteral("b"))), QStringLiteral("locked"));
        QVERIFY(log.take().isEmpty());
    }

    // Back takes an expanded card to its corner, and closes one that was shown with the keyboard.
    void backDismisses() {
        Harness h;
        EventLog log(h.service.get());
        h.run(filmCard(QStringLiteral("a"), {{QStringLiteral("duration"), 0}}));
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_VERIFY(h.window.presentation == glance::Presentation::Fullscreen);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Down));
        QVERIFY(!h.window.provider->handleKey(Qt::Key_Escape));
        h.window.pressBack();
        QTRY_COMPARE(h.service->state(), QStringLiteral("passive"));
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), -1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        log.take();
        for (const char *presentation : {"interactive", "fullscreen"}) {
            h.run(filmCard(QString::fromLatin1(presentation),
                           {{QStringLiteral("presentation"), QString::fromLatin1(presentation)}}));
            QTRY_VERIFY(h.window.shown && h.window.provider);
            QCOMPARE(h.window.provider->property("focusIndex").toInt(), 0);
            h.window.pressBack();
            QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
            QVERIFY(!h.window.shown);
            QVERIFY(log.take().last().startsWith(QStringLiteral("dismissed:user ")));
        }
    }

    // At `expires` a card goes, in whatever state it is, and the event says why.
    void expiryDismissesWithTimeout_data() {
        QTest::addColumn<QString>("state");
        for (const char *state : {"passive", "expanded", "queued", "suspended"})
            QTest::newRow(state) << QString::fromLatin1(state);
    }

    void expiryDismissesWithTimeout() {
        QFETCH(QString, state);
        Harness h;
        EventLog log(h.service.get());
        const QJsonObject forever{{QStringLiteral("duration"), 0}};
        if (state == QLatin1String("queued"))
            h.run(notify(QStringLiteral("n"),
                         {{QStringLiteral("duration"), 0}, {QStringLiteral("priority"), 90}}));
        QJsonObject extra = forever;
        if (state == QLatin1String("suspended"))
            extra.insert(QStringLiteral("presentation"), QStringLiteral("fullscreen"));
        h.run(filmCard(QStringLiteral("c"), extra));
        if (state == QLatin1String("expanded"))
            h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        if (state == QLatin1String("suspended"))
            h.run(notify(QStringLiteral("n"),
                         {{QStringLiteral("duration"), 0},
                          {QStringLiteral("priority"), 90},
                          {QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        const QString card = QStringLiteral("t-%1").arg(state == QLatin1String("queued") ? 2 : 1);
        const bool below = state == QLatin1String("queued") || state == QLatin1String("suspended");
        QCOMPARE(h.service->engine().queue().size(), below ? 1 : 0);
        log.take();
        // As after a sleep: the clock moved, and nothing else tells the service.
        h.now += 60000;
        QTRY_COMPARE(log.names, QStringList{QStringLiteral("dismissed:timeout ") + card});
        QVERIFY(h.service->engine().queue().isEmpty());
        QCOMPARE(h.service->state() == QLatin1String("idle"), !below);
        QCOMPARE(h.service->stateJson()
                     .value(QStringLiteral("last_dismissed"))
                     .toObject()
                     .value(QStringLiteral("reason"))
                     .toString(),
                 QStringLiteral("timeout"));
        for (const QJsonObject &event : std::as_const(log.all))
            QVERIFY(!QJsonDocument(event).toJson().contains(QByteArray(22, 'B')));
    }

    // Looking at the clock now and then changes nothing before the time has come.
    void cardStaysUntilItExpires() {
        Harness h;
        h.run(filmCard(QStringLiteral("c"), {{QStringLiteral("duration"), 0}}));
        EventLog log(h.service.get());
        QSignalSpy states(h.service.get(), &glance::GlanceService::stateChanged);
        clearCalls();
        h.now += 59999;
        QTest::qWait(3000);
        QVERIFY(log.names.isEmpty());
        QCOMPARE(states.size(), 0);
        QCOMPARE(calls(), QStringList());
        h.now += 1;
        QTRY_COMPARE(log.names, QStringList{QStringLiteral("dismissed:timeout t-1")});
    }

    // Other content under the same key: the same overlay, on its first page, with its time anew.
    void keyedShowReplacesTheCardInPlace() {
        Harness h;
        EventLog log(h.service.get());
        const QJsonObject key{{QStringLiteral("key"), QStringLiteral("films")},
                              {QStringLiteral("duration"), 0}};
        h.run(filmCard(QStringLiteral("a"), key, 9));
        h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_VERIFY(h.window.provider && h.window.presentation == glance::Presentation::Fullscreen);
        for (int i = 0; i < 7; ++i)
            h.window.provider->handleKey(Qt::Key_Down);
        QCOMPARE(h.window.provider->property("pageText").toString(), QStringLiteral("2 / 2"));
        log.take();
        h.now += 50000;
        const QJsonObject reply = h.run(filmCard(QStringLiteral("b"), key, 2));
        QCOMPARE(resultOf(reply).value(QStringLiteral("overlay_id")).toString(), QStringLiteral("t-1"));
        QCOMPARE(log.take(), QStringList{QStringLiteral("updated t-1")});
        QTRY_VERIFY(h.window.provider && column(*h.window.provider, QStringLiteral("label")).size() == 2);
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 0);
        QCOMPARE(h.service->engine().msUntilExpiry(), 60000);
    }

    // Exactly what the bridge takes, once, also for a double press; nothing about it is told elsewhere.
    void selectSendsOneRequest() {
        FakeBridge bridge;
        bridge.requestsReply = QStringLiteral("org.silent");
        QVERIFY(bridge.start());
        Harness h(300);
        QVERIFY(h.meetBridge());
        EventLog log(h.service.get());
        QLoggingCategory::setFilterRules(QStringLiteral("glance.*.debug=true"));
        g_log.clear();
        const QtMessageHandler previous = qInstallMessageHandler(capture);
        h.run(posterCard(QStringLiteral("a")));
        const bool shown = QTest::qWaitFor([&] { return h.window.shown; });
        h.window.provider->handleKey(Qt::Key_Down);
        const bool taken = h.window.provider->handleKey(Qt::Key_Return);
        const bool again = h.window.provider->handleKey(Qt::Key_Return);
        const bool failed = QTest::qWaitFor([&] { return footerOf(h) == kNoAnswer; });
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
        QVERIFY(shown && taken && again && failed);
        QCOMPARE(bridge.requests.size(), 1);
        const QJsonObject request = QJsonDocument::fromJson(bridge.requests.first().toUtf8()).object();
        QCOMPARE(request.keys(), (QStringList{QStringLiteral("arguments"), QStringLiteral("command"),
                                              QStringLiteral("request_id")}));
        QCOMPARE(request.value(QStringLiteral("command")).toString(), QStringLiteral("select"));
        QCOMPARE(request.value(QStringLiteral("arguments")).toObject(),
                 (QJsonObject{{QStringLiteral("overlay_id"), QStringLiteral("t-1")},
                              {QStringLiteral("ref"), QString(22, QLatin1Char('C'))}}));
        const QString first = request.value(QStringLiteral("request_id")).toString();
        QCOMPARE(first.size(), 36);
        QVERIFY(!QUuid(first).isNull());
        // Another press is another choice.
        h.window.provider->handleKey(Qt::Key_Return);
        QTRY_COMPARE(bridge.requests.size(), 2);
        const QString second = QJsonDocument::fromJson(bridge.requests.last().toUtf8())
                                   .object()
                                   .value(QStringLiteral("request_id"))
                                   .toString();
        QVERIFY(!QUuid(second).isNull() && second != first);
        const QString secret(22, QLatin1Char('C'));
        const QString said = g_log.join(QLatin1Char('\n'));
        QVERIFY(said.contains(QStringLiteral("a choice on a card was \"timeout\"")));
        QVERIFY(!said.contains(secret) && !said.contains(first));
        QVERIFY(!QJsonDocument(h.service->stateJson()).toJson().contains(secret.toUtf8()));
        for (const QJsonObject &event : std::as_const(log.all))
            QVERIFY(!QJsonDocument(event).toJson().contains(secret.toUtf8()));
    }

    void deliveredDismissesWithReasonUser_data() {
        QTest::addColumn<bool>("expanded");
        QTest::newRow("interactive") << false;
        QTest::newRow("expanded") << true;
    }

    void deliveredDismissesWithReasonUser() {
        QFETCH(bool, expanded);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        EventLog log(h.service.get());
        h.run(posterCard(QStringLiteral("a"), 3, 'B',
                         expanded ? QJsonObject{{QStringLiteral("presentation"), QStringLiteral("passive")}}
                                  : QJsonObject()),
              bridge.uniqueName());
        if (expanded)
            h.run(command(QStringLiteral("e"), QStringLiteral("expand")));
        QTRY_VERIFY(h.window.shown && h.window.presentation != glance::Presentation::Passive);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QVERIFY(!h.window.shown);
        QCOMPARE(refsSent(bridge), QStringLiteral("B"));
        QCOMPARE(log.take().last(), QStringLiteral("dismissed:user t-1"));
        QCOMPARE(h.service->stateJson()
                     .value(QStringLiteral("last_dismissed"))
                     .toObject()
                     .value(QStringLiteral("reason"))
                     .toString(),
                 QStringLiteral("user"));
    }

    void undeliveredKeepsTheCardAndSaysSo_data() {
        QTest::addColumn<QString>("answer");
        const auto refusal = [](const char *code) {
            return QStringLiteral(R"({"id":"","ok":false,"error":{"code":"%1","message":"no"}})")
                .arg(QLatin1String(code));
        };
        QTest::newRow("unavailable") << refusal("unavailable");
        QTest::newRow("unsupported") << refusal("unsupported");
        // An older bridge.
        QTest::newRow("invalid_request") << refusal("invalid_request");
        QTest::newRow("not an envelope") << QStringLiteral("[]");
        QTest::newRow("no answer") << QStringLiteral("org.silent");
        QTest::newRow("D-Bus error") << QStringLiteral("org.freedesktop.DBus.Error.Failed");
    }

    void undeliveredKeepsTheCardAndSaysSo() {
        QFETCH(QString, answer);
        FakeBridge bridge;
        const QString delivered = std::exchange(bridge.requestsReply, answer);
        QVERIFY(bridge.start());
        Harness h(300);
        QVERIFY(h.meetBridge());
        h.run(posterCard(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        h.window.provider->handleKey(Qt::Key_Down);
        h.window.provider->handleKey(Qt::Key_Return);
        QTRY_COMPARE(footerOf(h), kNoAnswer);
        QCOMPARE(h.service->state(), QStringLiteral("interactive"));
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 1);
        // Pressed again it is asked again, and what was said goes.
        bridge.requestsReply = delivered;
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        QCOMPARE(footerOf(h), QString());
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QCOMPARE(refsSent(bridge), QStringLiteral("CC"));
    }

    void selectWithoutBridgeRequestsInterfaceSaysSo_data() {
        QTest::addColumn<bool>("present");
        QTest::newRow("a bridge without it") << true;
        QTest::newRow("no bridge") << false;
    }

    void selectWithoutBridgeRequestsInterfaceSaysSo() {
        QFETCH(bool, present);
        BridgeInterfaces interfaces;
        interfaces.requests = false;
        FakeBridge bridge(interfaces);
        if (present)
            QVERIFY(bridge.start());
        Harness h;
        if (present)
            QVERIFY(h.meetBridge());
        h.run(posterCard(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        QTRY_COMPARE(footerOf(h), kNoAnswer);
        QCOMPARE(h.service->state(), QStringLiteral("interactive"));
    }

    // OK acts on what is on the screen: after a replace on the new content, never on the old.
    void okAfterAReplace() {
        FakeBridge bridge;
        bridge.requestsReply = QStringLiteral("[]");
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(posterCard(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        h.window.provider->handleKey(Qt::Key_Down);
        // Other films: the first is in focus.
        h.run(posterCard(QStringLiteral("b"), 3, 'K'));
        QTRY_VERIFY(h.window.shown && h.window.provider);
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 0);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        QTRY_COMPARE(refsSent(bridge), QStringLiteral("K"));
        QTRY_COMPARE(footerOf(h), kNoAnswer);
        // The same films in another order: the one in focus stays in focus.
        h.window.provider->handleKey(Qt::Key_Down);
        h.run(posterCard(QStringLiteral("c"), 3, 'J'));
        QTRY_VERIFY(h.window.shown && h.window.provider);
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 2);
        QCOMPARE(footerOf(h), QString());
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        QTRY_COMPARE(refsSent(bridge), QStringLiteral("KL"));
        QTRY_COMPARE(footerOf(h), kNoAnswer);
        // The button stays in focus too, with whatever it hands back now.
        h.window.provider->handleKey(Qt::Key_Down);
        h.run(posterCard(QStringLiteral("d"), 2, 'P'));
        QTRY_VERIFY(h.window.shown && h.window.provider);
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 2);
        // Another card has nothing to do with it.
        h.run(command(QStringLiteral("e"), QStringLiteral("dismiss")));
        h.run(posterCard(QStringLiteral("f"), 2, 'P'));
        QTRY_VERIFY(h.window.shown && h.window.provider);
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 0);
    }

    // The new content waits for the bridge and the old is still on the screen: its references are void.
    void okWhileNewContentWaits() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(posterCard(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        const QPointer<glance::ContentProvider> old = h.window.provider;
        bridge.holdBegin = true;
        h.run(posterCard(QStringLiteral("b"), 3, 'K',
                         {{QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        QTRY_COMPARE(bridge.pending(), 1);
        QVERIFY(h.window.provider == old && h.window.shown);
        QVERIFY(old->handleKey(Qt::Key_Return));
        QTest::qWait(100);
        QVERIFY(bridge.requests.isEmpty());
        bridge.release();
        QTRY_VERIFY(h.window.presentation == glance::Presentation::Fullscreen);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        QTRY_COMPARE(refsSent(bridge), QStringLiteral("K"));
    }

    // The answer to a choice on the old content does not take the new one away.
    void deliveredAfterAReplace() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        h.run(posterCard(QStringLiteral("a")));
        QTRY_VERIFY(h.window.shown);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        h.run(posterCard(QStringLiteral("b"), 3, 'K'));
        QTRY_COMPARE(refsSent(bridge), QStringLiteral("B"));
        QTest::qWait(200);
        QCOMPARE(h.service->state(), QStringLiteral("interactive"));
        QCOMPARE(footerOf(h), QString());
    }

    // Once its time is over nothing can be chosen on a card, also before the timer looked at the clock,
    // and what comes after it is not chosen from either.
    void okAfterExpiry() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        EventLog log(h.service.get());
        h.run(posterCard(QStringLiteral("a")));
        h.run(
            posterCard(QStringLiteral("b"), 3, 'K',
                       {{QStringLiteral("key"), QStringLiteral("next")}, {QStringLiteral("priority"), 10}}));
        QTRY_VERIFY(h.window.shown);
        h.now += 30000;
        h.run(
            posterCard(QStringLiteral("c"), 3, 'K',
                       {{QStringLiteral("key"), QStringLiteral("next")}, {QStringLiteral("priority"), 10}}));
        log.take();
        const QPointer<glance::ContentProvider> old = h.window.provider;
        h.now += 30000;
        QVERIFY(old->handleKey(Qt::Key_Return));
        QCOMPARE(log.take().first(), QStringLiteral("dismissed:timeout t-1"));
        QTRY_VERIFY(h.window.shown && h.window.provider && h.window.provider != old);
        QTest::qWait(100);
        QVERIFY(bridge.requests.isEmpty());
        QCOMPARE(h.service->state(), QStringLiteral("interactive"));
        QCOMPARE(footerOf(h), QString());
    }

    // Nothing of a card stays behind once its overlay is gone, whichever way it went.
    void goneCardIsForgotten_data() {
        QTest::addColumn<QString>("end");
        for (const char *end : {"dismissed", "back", "chosen", "expired", "locked", "expired below",
                                "replaced", "replaced, after the bridge answered"})
            QTest::newRow(end) << QString::fromLatin1(end);
    }

    void goneCardIsForgotten() {
        QFETCH(QString, end);
        FakeScreenSaver saver;
        QVERIFY(saver.start());
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QVERIFY(h.meetBridge());
        // From an automation, so that another overlay can interrupt it.
        h.run(posterCard(QStringLiteral("a")), bridge.uniqueName());
        QTRY_VERIFY(h.window.shown);
        QVERIFY(h.window.provider->handleKey(Qt::Key_Down));
        QCOMPARE(h.cards->last.overlayId, QStringLiteral("t-1"));
        QCOMPARE(h.cards->last.card.items.size(), 3);
        QCOMPARE(h.presenter->placed().content.title, QStringLiteral("Tonight"));
        QCOMPARE(h.presenter->placed().content.card.items.size(), 3);
        const bool replaced = end.startsWith(QLatin1String("replaced"));
        if (replaced) {
            // The same overlay goes on with something else. Full screen, that waits for the bridge, and
            // the card takes keys meanwhile.
            const bool waits = end != QLatin1String("replaced");
            bridge.holdBegin = waits;
            h.run(notify(QStringLiteral("n"),
                         {{QStringLiteral("key"), QStringLiteral("films")},
                          {QStringLiteral("presentation"),
                           waits ? QStringLiteral("fullscreen") : QStringLiteral("interactive")}}),
                  bridge.uniqueName());
            if (waits) {
                QTRY_COMPARE(bridge.pending(), 1);
                QVERIFY(h.window.provider->handleKey(Qt::Key_Down));
                QCOMPARE(h.cards->last.overlayId, QStringLiteral("t-1"));
                bridge.release();
            }
            QTRY_COMPARE(h.presenter->placed().content.title, QStringLiteral("Hello"));
            QVERIFY(h.service->engine().find(QStringLiteral("t-1")));
        } else if (end == QLatin1String("dismissed")) {
            h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        } else if (end == QLatin1String("back")) {
            h.window.pressBack();
        } else if (end == QLatin1String("chosen")) {
            QVERIFY(h.window.provider->handleKey(Qt::Key_Return));
        } else if (end == QLatin1String("locked")) {
            saver.setActive(true);
        } else {
            if (end == QLatin1String("expired below")) {
                // Interrupted, and still on screen while the other one waits for the bridge.
                bridge.holdBegin = true;
                h.run(notify(QStringLiteral("n"),
                             {{QStringLiteral("priority"), 90},
                              {QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
                QTRY_COMPARE(bridge.pending(), 1);
                QVERIFY(h.window.provider->handleKey(Qt::Key_Down));
                QCOMPARE(h.cards->last.overlayId, QStringLiteral("t-1"));
            }
            h.now += 60000;
        }
        if (!replaced) {
            QTRY_VERIFY(!h.service->engine().find(QStringLiteral("t-1")));
            QCOMPARE(h.presenter->placed().content.type, QString());
            QCOMPARE(h.presenter->placed().content.title, QString());
            QCOMPARE(h.presenter->placed().key, QString());
        }
        QVERIFY(h.presenter->placed().content.card == glance::Card());
        QVERIFY(h.cards->last.overlayId.isEmpty());
        QVERIFY(h.cards->last.card == glance::Card());
        QVERIFY(h.cards->last.cursor == glance::CardCursor());
        bridge.release();
    }

    // A card that waits below another overlay still exists: it comes back where it was.
    void interruptedCardKeepsItsPlace() {
        Harness h;
        h.run(posterCard(QStringLiteral("a"), 3, 'B',
                         {{QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        QTRY_VERIFY(h.window.shown);
        h.window.provider->handleKey(Qt::Key_Down);
        h.window.provider->handleKey(Qt::Key_Down);
        h.run(notify(QStringLiteral("n"), {{QStringLiteral("priority"), 90},
                                           {QStringLiteral("presentation"), QStringLiteral("fullscreen")}}));
        QTRY_COMPARE(h.window.spec.content.type, QStringLiteral("notification"));
        QCOMPARE(h.cards->last.overlayId, QStringLiteral("t-1"));
        h.window.pressBack();
        QTRY_COMPARE(h.window.spec.content.type, QStringLiteral("card"));
        QCOMPARE(h.window.provider->property("focusIndex").toInt(), 2);
    }
};

QTEST_MAIN(GlanceServiceTest)
#include "tst_glanceservice.moc"
