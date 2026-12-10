#include "fakebridge.h"
#include "harness.h"

#include <QGuiApplication>
#include <QJsonArray>

using namespace testing;

namespace {

// Records State changes in the same sequence as the fakes' calls.
void recordStates(Harness &h) {
    QObject::connect(h.service.get(), &glance::GlanceService::stateNameChanged,
                     [](const QString &state) { record(QStringLiteral("state ") + state); });
}

QJsonObject fullscreen(const QString &id, bool pauseMedia) {
    return notify(id, {{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                       {QStringLiteral("pause_media"), pauseMedia}});
}

// A camera whose picture size the test sets.
class FakeCamera : public glance::ContentProvider {
public:
    using ContentProvider::ContentProvider;
    QUrl view() const override { return {}; }
    void start() override {}
    void stop() override {}
    QSize pictureSize() const override { return picture; }
    void setPicture(const QSize &size) {
        picture = size;
        Q_EMIT pictureSizeChanged();
    }

    QSize picture;
};

QJsonObject camera(const QString &id, const QString &entity, const QJsonObject &extra = {}) {
    const QJsonObject source{{QStringLiteral("kind"), QStringLiteral("snapshot")},
                             {QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/snapshot")}};
    QJsonObject request{
        {QStringLiteral("id"), id},
        {QStringLiteral("command"), QStringLiteral("show")},
        {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("camera")},
                                                {QStringLiteral("entity"), entity},
                                                {QStringLiteral("sources"), QJsonArray{source}}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

void fakeCameras(Harness &h) {
    h.providers.add(QStringLiteral("camera"), [](const glance::ShowSpec &, const glance::ProviderContext &,
                                                 QObject *parent) { return new FakeCamera(parent); });
}

bool before(const QString &first, const QString &second) {
    const qsizetype a = indexOf(first);
    const qsizetype b = indexOf(second);
    if (a < 0 || b < 0 || a >= b) {
        qWarning() << "calls:" << calls();
        return false;
    }
    return true;
}

} // namespace

class PresenterTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    // Contracts, sections 5 and 9: State, then the interruption's reply, then the surface that
    // takes the keyboard.
    void stateAndGuardBeforeExclusiveMap() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        recordStates(h);
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a")));
        clearCalls();
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_COMPARE(bridge.pending(), 1);
        // Nothing takes the keyboard while the bridge has not answered.
        QVERIFY(!has(QStringLiteral("surface.configure exclusive")));
        QVERIFY(!has(QStringLiteral("window.hide")));
        QCOMPARE(h.service->state(), QStringLiteral("fullscreen"));
        bridge.release();
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(before(QStringLiteral("state fullscreen"), QStringLiteral("bridge.Guard")));
        QVERIFY(before(QStringLiteral("bridge.Guard"), QStringLiteral("window.hide")));
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("surface.configure exclusive")));
        QVERIFY(before(QStringLiteral("surface.configure exclusive"), QStringLiteral("window.show")));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(resultOf(h.run(command(QStringLiteral("s"), QStringLiteral("get_state"))))
                     .value(QStringLiteral("interruption"))
                     .toBool(),
                 true);
        QCOMPARE(h.presenter->applied().presentation, glance::Presentation::Fullscreen);
    }

    void pauseMediaBegins() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(before(QStringLiteral("bridge.Begin"), QStringLiteral("surface.configure exclusive")));
        QVERIFY(!has(QStringLiteral("bridge.Guard")));
    }

    void endAfterKeyboardGivenBack() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("window.hide"), QStringLiteral("bridge.End i1")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void minimizeEndsAfterPassiveMap() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        clearCalls();
        h.run(command(QStringLiteral("c"), QStringLiteral("minimize")));
        QTRY_VERIFY(has(QStringLiteral("bridge.End")));
        QVERIFY(before(QStringLiteral("surface.configure passive"), QStringLiteral("bridge.End")));
        QVERIFY(before(QStringLiteral("window.show"), QStringLiteral("bridge.End")));
    }

    void minimizeThenExpandTakesANewGuard() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("c"), QStringLiteral("minimize")));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("expand")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(bridge.interruptions, 2);
        QVERIFY(indexOf(QStringLiteral("bridge.End i1")) <
                calls().lastIndexOf(QStringLiteral("bridge.Guard")));
        QCOMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
    }

    void toggleFromFullscreenEnds() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a")));
        h.run(command(QStringLiteral("b"), QStringLiteral("toggle")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("c"), QStringLiteral("toggle")));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
    }

    // The kit's g2 checks toggle back before the bridge has answered the Guard.
    void toggleBackBeforeTheGuardAnswersEnds() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a")));
        bridge.holdBegin = true;
        h.run(command(QStringLiteral("b"), QStringLiteral("toggle")));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("c"), QStringLiteral("toggle")));
        QCOMPARE(h.service->state(), QStringLiteral("passive"));
        bridge.holdBegin = false;
        bridge.release();
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("toggle")));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        QCOMPARE(bridge.interruptions, 2);
        h.run(command(QStringLiteral("e"), QStringLiteral("minimize")));
        QTRY_COMPARE(bridge.ended, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    }

    void guardBecomesPause() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("presentation"), QStringLiteral("interactive")},
                                           {QStringLiteral("key"), QStringLiteral("k")}}));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        // The same key, now fullscreen with media paused: a new revision, a pause, the guard ended.
        QJsonObject paused = fullscreen(QStringLiteral("b"), true);
        paused.insert(QStringLiteral("key"), QStringLiteral("k"));
        h.run(paused);
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(before(QStringLiteral("bridge.Guard"), QStringLiteral("bridge.Begin")));
        QVERIFY(before(QStringLiteral("bridge.Begin"), QStringLiteral("bridge.End i1")));
        QVERIFY(h.presenter->holdsInterruption());
        QCOMPARE(h.presenter->applied().interruption, glance::Interruption::Pause);
    }

    void expandingAFocusedOverlayOnlyConfigures() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("presentation"), QStringLiteral("interactive")}}));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        clearCalls();
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QCOMPARE(calls(), (QStringList{QStringLiteral("surface.configure exclusive"),
                                       QStringLiteral("window.content notification")}));
        QCOMPARE(h.window.presentation, glance::Presentation::Fullscreen);
    }

    void commandsDuringBeginAreCoalesced() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        bridge.holdBegin = true;
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_COMPARE(bridge.pending(), 1);
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        bridge.holdBegin = false;
        bridge.release();
        // The outdated target is never mapped and the interruption is ended again.
        QTRY_COMPARE(bridge.ended, QStringList{QStringLiteral("i1")});
        QVERIFY(!has(QStringLiteral("surface.configure exclusive")));
        QVERIFY(!has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void noBridgeCarriesOn() {
        Harness h;
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(has(QStringLiteral("surface.configure exclusive")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void unknownOwnerCarriesOn() {
        FakeBridge bridge;
        bridge.beginError = QStringLiteral("org.bigscreen.Bridge.Error.UnknownOwner");
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void silentBridgeTimesOut() {
        FakeBridge bridge;
        bridge.silentBegin = true;
        QVERIFY(bridge.start());
        Harness h(300);
        QTRY_VERIFY(h.bridge->present());
        h.run(fullscreen(QStringLiteral("a"), false));
        QTest::qWait(100);
        QVERIFY(!has(QStringLiteral("window.show")));
        QTRY_VERIFY_WITH_TIMEOUT(has(QStringLiteral("window.show")), 3000);
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void bridgeWithoutGuardCarriesOn() {
        BridgeInterfaces interfaces;
        interfaces.guard = false;
        FakeBridge bridge(interfaces);
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(fullscreen(QStringLiteral("a"), false));
        QTRY_VERIFY(has(QStringLiteral("window.show")));
        QVERIFY(!h.presenter->holdsInterruption());
    }

    void bridgeLeavingForgetsInterruptions() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        Harness h;
        QTRY_VERIFY(h.bridge->present());
        h.run(fullscreen(QStringLiteral("a"), true));
        QTRY_VERIFY(h.presenter->holdsInterruption());
        bridge.stop();
        QTRY_VERIFY(!h.presenter->holdsInterruption());
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QTest::qWait(50);
        QVERIFY(bridge.ended.isEmpty());
    }

    void lostWindowComesBack() {
        Harness h;
        h.run(notify(QStringLiteral("a")));
        QVERIFY(h.window.shown);
        clearCalls();
        h.window.lose();
        QVERIFY(!h.presenter->applied().shown());
        QCOMPARE(h.window.provider, nullptr);
        // Commands while suspended change nothing on screen ...
        h.run(notify(QStringLiteral("b"), {{QStringLiteral("priority"), 90}}));
        QVERIFY(!has(QStringLiteral("window.show")));
        // ... until an output is back.
        Q_EMIT qGuiApp->screenAdded(nullptr);
        QVERIFY(h.window.shown);
        // The retry timer finds nothing left to do.
        QTest::qWait(100);
        QCOMPARE(h.presenter->applied().overlayId, h.service->engine().active()->id);
        // Losing a window that shows nothing does nothing.
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        clearCalls();
        h.window.lose();
        QVERIFY(calls().isEmpty());
    }

    void contentWithoutProviderSaysUnavailable() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        // A build without a provider for pictures.
        h.providers = glance::ProviderRegistry();
        const QJsonObject image{{QStringLiteral("type"), QStringLiteral("image")},
                                {QStringLiteral("url"), QStringLiteral("http://127.0.0.1:1/a.png")}};
        QJsonObject request = notify(QStringLiteral("a"));
        request.insert(QStringLiteral("content"), image);
        QVERIFY(h.run(request).value(QStringLiteral("ok")).toBool());
        QVERIFY(h.window.provider);
        QCOMPARE(h.window.provider->status(), QStringLiteral("error"));
        QCOMPARE(h.window.provider->errorText(), QStringLiteral("This content is not available"));
        QVERIFY(h.window.provider->view().isEmpty());
        QCOMPARE(h.window.provider->autoHeight(), 0);
        QVERIFY(!h.window.provider->handleKey(Qt::Key_Return));
        h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QVERIFY(!h.window.provider);
    }

    void textSizeAndDefaultsFromTheSettings() {
        Harness h(1500, R"({"text_scale": 1.5, "default_position": "bottom_left", "overscan": 0})");
        h.run(notify(QStringLiteral("a")));
        QCOMPARE(h.window.textScale, 1.5);
        // A notification without a message asks for 120 px at 1080p; larger text, a taller card.
        QCOMPARE(h.surface.last.size.height(), 180);
        QCOMPARE(h.window.spec.position, QStringLiteral("bottom_left"));
        QCOMPARE(h.surface.last.anchors, Qt::BottomEdge | Qt::LeftEdge);
    }

    void replacingContentReloads() {
        Harness h;
        h.run(notify(QStringLiteral("a"), {{QStringLiteral("key"), QStringLiteral("k")}}));
        glance::ContentProvider *first = h.window.provider;
        clearCalls();
        h.run(notify(QStringLiteral("b"), {{QStringLiteral("key"), QStringLiteral("k")}}));
        QVERIFY(h.window.provider != first);
        QCOMPARE(calls(),
                 (QStringList{QStringLiteral("window.hide"), QStringLiteral("window.clear"),
                              QStringLiteral("surface.configure passive"),
                              QStringLiteral("window.content notification"), QStringLiteral("window.show")}));
    }

    // The card is the usual 16:9 one until the first picture, then takes the picture's shape; the
    // next overlay of that camera opens in its shape at once.
    void cardTakesThePictureShape() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"], \"overscan\": 0.05}");
        fakeCameras(h);
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door")));
        QCOMPARE(h.surface.last.size, QSize(538, 303));
        auto *door = dynamic_cast<FakeCamera *>(h.window.provider);
        QVERIFY(door);
        clearCalls();
        door->setPicture(QSize(1024, 1024));
        QCOMPARE(calls(), QStringList{QStringLiteral("surface.configure passive")});
        QCOMPARE(h.surface.last.size, QSize(404, 404));
        QCOMPARE(h.surface.last.anchors, Qt::TopEdge | Qt::RightEdge);
        // The same size again changes nothing.
        clearCalls();
        door->setPicture(QSize(512, 512));
        QVERIFY(calls().isEmpty());
        // Fullscreen is the whole screen whatever the picture.
        h.run(command(QStringLiteral("b"), QStringLiteral("expand")));
        QTRY_COMPARE(h.surface.last.size, QSize(1920, 1080));
        clearCalls();
        door->setPicture(QSize(640, 480));
        QVERIFY(calls().isEmpty());
        h.run(command(QStringLiteral("c"), QStringLiteral("dismiss")));
        // Remembered: the door opens square at once, another camera with the usual card.
        h.run(camera(QStringLiteral("d"), QStringLiteral("camera.door")));
        QCOMPARE(h.surface.last.size, QSize(466, 349));
        h.run(command(QStringLiteral("e"), QStringLiteral("dismiss")));
        h.run(camera(QStringLiteral("f"), QStringLiteral("camera.garden")));
        QCOMPARE(h.surface.last.size, QSize(538, 303));
    }

    // A picture size from content that is no longer on screen does not move the card.
    void stalePictureIsIgnored() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        fakeCameras(h);
        h.run(camera(QStringLiteral("a"), QStringLiteral("camera.door"),
                     {{QStringLiteral("key"), QStringLiteral("door")}}));
        QPointer<FakeCamera> first = dynamic_cast<FakeCamera *>(h.window.provider);
        h.run(camera(QStringLiteral("b"), QStringLiteral("camera.door"),
                     {{QStringLiteral("key"), QStringLiteral("door")}}));
        QVERIFY(first);
        QVERIFY(h.window.provider != first);
        clearCalls();
        first->setPicture(QSize(1024, 1024));
        QVERIFY(calls().isEmpty());
    }

    // Sizes of at most kRememberedPictures cameras are kept.
    void rememberedPicturesAreBounded() {
        Harness h(1500, "{\"trusted_origins\": [\"http://127.0.0.1:1\"]}");
        fakeCameras(h);
        for (int i = 0; i <= glance::kRememberedPictures; ++i) {
            h.run(camera(QStringLiteral("s%1").arg(i), QStringLiteral("camera.c%1").arg(i)));
            dynamic_cast<FakeCamera *>(h.window.provider)->setPicture(QSize(1000, 1000));
            h.run(command(QStringLiteral("d%1").arg(i), QStringLiteral("dismiss")));
        }
        // The first camera was forgotten when the 33rd came; the last one is known.
        h.run(camera(QStringLiteral("x"), QStringLiteral("camera.c0")));
        QCOMPARE(h.surface.last.size, QSize(538, 303));
        h.run(command(QStringLiteral("y"), QStringLiteral("dismiss")));
        h.run(camera(QStringLiteral("z"), QStringLiteral("camera.c%1").arg(glance::kRememberedPictures)));
        QCOMPARE(h.surface.last.size.width(), h.surface.last.size.height());
    }
};

QTEST_MAIN(PresenterTest)
#include "tst_presenter.moc"
