// A poster card from the request to the bridge: the real service, presenter, window and view in this
// process, where the remote's keys can be sent, and the real binary for what it fetches itself.
#include "cardspecs.h"
#include "fakebridge.h"
#include "fakehttpserver.h"
#include "harness.h"
#include "overlaywindow.h"
#include "serviceprocess.h"

#include <QBuffer>
#include <QDir>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>

using namespace testing;

namespace {

QByteArray poster() {
    QImage image(200, 300, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG");
    return bytes;
}

QJsonObject showPosters(const QString &origin) {
    return {{QStringLiteral("id"), QStringLiteral("a")},
            {QStringLiteral("command"), QStringLiteral("show")},
            {QStringLiteral("presentation"), QStringLiteral("interactive")},
            {QStringLiteral("duration"), 0},
            {QStringLiteral("content"),
             cardJson(QStringLiteral("poster_grid"), posters(3, origin), {{QStringLiteral("expires"), 60}})}};
}

QByteArray trusting(const QString &origin) {
    return "{\"trusted_origins\": [\"" + origin.toUtf8() + "\"]}";
}

} // namespace

class CardFlowTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { clearCalls(); }

    void gridSelectReachesTheBridge() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FakeHttpServer server;
        for (int i = 1; i <= 3; ++i)
            server.route(QStringLiteral("/poster/%1").arg(i), body(poster(), "image/jpeg"));
        glance::QuickOverlayWindow window;
        Harness h(1500, trusting(server.origin()), glance::kForwardGiveUpMs, glance::kTakeTimeoutMs, &window);
        window.view()->engine()->addImageProvider(QStringLiteral("card"),
                                                  new glance::CardImages(h.cards->pictures));
        window.view()->resize(960, 900);
        QVERIFY(h.meetBridge());
        QVERIFY(
            h.run(showPosters(server.origin()), bridge.uniqueName()).value(QStringLiteral("ok")).toBool());
        QTRY_VERIFY(window.view()->isVisible());
        // The posters are on the screen, and the first is in focus.
        const auto pictures = [&window] {
            int shown = 0;
            const auto *grid = window.view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("tiles"));
            const QList<QQuickItem *> tiles = grid ? grid->childItems() : QList<QQuickItem *>();
            for (const QQuickItem *tile : tiles) {
                const auto *item = tile->findChild<QQuickItem *>(QStringLiteral("picture"));
                shown += item && item->isVisible() && item->property("paintedWidth").toDouble() > 10 ? 1 : 0;
            }
            return shown;
        };
        QTRY_COMPARE(pictures(), 3);
        for (const int key : {Qt::Key_Right, Qt::Key_Return, Qt::Key_Return}) {
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            QCoreApplication::sendEvent(window.view(), &press);
        }
        QTRY_COMPARE(h.service->state(), QStringLiteral("idle"));
        QVERIFY(!window.view()->isVisible());
        QCOMPARE(bridge.requests.size(), 1);
        const QJsonObject request = QJsonDocument::fromJson(bridge.requests.first().toUtf8()).object();
        QCOMPARE(request.value(QStringLiteral("command")).toString(), QStringLiteral("select"));
        QCOMPARE(request.value(QStringLiteral("arguments")).toObject(),
                 (QJsonObject{{QStringLiteral("overlay_id"), QStringLiteral("t-1")},
                              {QStringLiteral("ref"), QString(22, QLatin1Char('C'))}}));
        QCOMPARE(h.cards->pictures->size(), 0);
    }

    // The service itself fetches the posters and shows them without a complaint.
    void serviceFetchesPosters() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        FakeHttpServer server;
        for (int i = 1; i <= 3; ++i)
            server.route(QStringLiteral("/poster/%1").arg(i), body(poster(), "image/jpeg"));
        const QString config = qEnvironmentVariable("XDG_CONFIG_HOME") + QStringLiteral("/plasma-glance");
        QVERIFY(QDir().mkpath(config));
        QFile file(config + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(trusting(server.origin()));
        file.close();
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(execute(showPosters(server.origin())).value(QStringLiteral("ok")).toBool());
        QVERIFY(service.waitForLine(QStringLiteral("surface exclusive")));
        QTRY_COMPARE(server.requested.size(), 3);
        QTest::qWait(500);
        QCOMPARE(service.stop(), 0);
        QCOMPARE(service.indexOf(QStringLiteral(".qml")), -1);
        QCOMPARE(service.indexOf(QStringLiteral("image provider")), -1);
        QCOMPARE(service.indexOf(QString(22, QLatin1Char('B'))), -1);
        QCOMPARE(service.indexOf(QStringLiteral("poster")), -1);
    }
};

QTEST_MAIN(CardFlowTest)
#include "tst_card_flow.moc"
