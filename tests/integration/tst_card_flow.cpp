// A poster card from the request to the bridge: the real service, presenter, window and view in this
// process, where the remote's keys can be sent, and the real binary for what it fetches itself.
#include "cardspecs.h"
#include "fakebridge.h"
#include "fakehttpserver.h"
#include "harness.h"
#include "overlaywindow.h"
#include "serviceprocess.h"

#include <QAccessible>
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>

#include <cmath>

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

    void heldOkSendsOneRequest_data() {
        QTest::addColumn<QString>("answer");
        QTest::addColumn<int>("key");
        QTest::addColumn<bool>("button");
        QTest::addColumn<int>("heldMs");
        QTest::addColumn<int>("sent");
        const QString refused =
            QStringLiteral(R"({"id":"","ok":false,"error":{"code":"unavailable","message":"no client"}})");
        QTest::newRow("refused") << refused << int(Qt::Key_Return) << false << 1000 << 1;
        QTest::newRow("refused, a button") << refused << int(Qt::Key_Select) << true << 1000 << 1;
        // Across the 1.5 s the bridge has to answer.
        QTest::newRow("silent") << QStringLiteral("org.silent") << int(Qt::Key_Enter) << false << 2500 << 1;
        QTest::newRow("held since before the card came")
            << refused << int(Qt::Key_Return) << false << 200 << 0;
    }

    // A key that is held is one press, also when the choice failed meanwhile.
    void heldOkSendsOneRequest() {
        QFETCH(QString, answer);
        QFETCH(int, key);
        QFETCH(bool, button);
        QFETCH(int, heldMs);
        QFETCH(int, sent);
        FakeBridge bridge;
        bridge.requestsReply = answer;
        QVERIFY(bridge.start());
        glance::QuickOverlayWindow window;
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, glance::kTakeTimeoutMs, &window);
        window.view()->resize(960, 900);
        QVERIFY(h.meetBridge());
        const QJsonObject content =
            cardJson(QStringLiteral("list"), films(2),
                     {{QStringLiteral("expires"), 60},
                      {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("More"), 'x')}}});
        h.run({{QStringLiteral("id"), QStringLiteral("a")},
               {QStringLiteral("command"), QStringLiteral("show")},
               {QStringLiteral("presentation"), QStringLiteral("interactive")},
               {QStringLiteral("duration"), 0},
               {QStringLiteral("content"), content}},
              bridge.uniqueName());
        QTRY_VERIFY(window.view()->isVisible());
        const auto send = [&window](int code, bool repeat) {
            QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, QString(), repeat);
            QCoreApplication::sendEvent(window.view(), &press);
        };
        const auto shown = [&window](const char *name) {
            return window.view()->rootObject()->property("provider").value<QObject *>()->property(name);
        };
        // An arrow that is held goes on.
        if (button) {
            send(Qt::Key_Down, false);
            send(Qt::Key_Down, true);
        }
        QCOMPARE(shown("focusIndex").toInt(), button ? 2 : 0);
        if (sent > 0)
            send(key, false);
        QElapsedTimer held;
        held.start();
        while (held.elapsed() < heldMs) {
            QTest::qWait(30);
            send(key, true);
        }
        QCOMPARE(bridge.requests.size(), sent);
        // What was said about it stays.
        QCOMPARE(shown("footerText").toString(),
                 sent > 0 ? QStringLiteral("Home Assistant did not answer") : QString());
        // Let go and pressed again, it is another choice.
        send(key, false);
        QTRY_COMPARE(bridge.requests.size(), sent + 1);
    }

    // Once a card is gone or replaced, neither the presenter nor the real window has its texts any more.
    void goneCardLeavesNoText_data() {
        QTest::addColumn<QString>("end");
        for (const char *end : {"dismissed", "expired", "replaced"})
            QTest::newRow(end) << QString::fromLatin1(end);
    }

    void goneCardLeavesNoText() {
        QFETCH(QString, end);
        FakeBridge bridge;
        QVERIFY(bridge.start());
        glance::QuickOverlayWindow window;
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, glance::kTakeTimeoutMs, &window);
        window.view()->resize(960, 900);
        QVERIFY(h.meetBridge());
        h.run({{QStringLiteral("id"), QStringLiteral("a")},
               {QStringLiteral("command"), QStringLiteral("show")},
               {QStringLiteral("key"), QStringLiteral("films")},
               {QStringLiteral("presentation"), QStringLiteral("interactive")},
               {QStringLiteral("duration"), 0},
               {QStringLiteral("content"),
                cardJson(QStringLiteral("list"), films(2), {{QStringLiteral("expires"), 60}})}},
              bridge.uniqueName());
        QTRY_VERIFY(window.view()->isVisible());
        QCOMPARE(window.model()->title(), QStringLiteral("Tonight"));
        QCOMPARE(h.presenter->placed().content.card.items.size(), 2);
        QString left;
        if (end == QLatin1String("dismissed")) {
            h.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        } else if (end == QLatin1String("expired")) {
            h.now += 60000;
        } else {
            h.run(notify(QStringLiteral("n"),
                         {{QStringLiteral("key"), QStringLiteral("films")}, {QStringLiteral("duration"), 0}}),
                  bridge.uniqueName());
            left = QStringLiteral("Hello");
        }
        QTRY_COMPARE(window.model()->title(), left);
        QCOMPARE(window.view()->isVisible(), !left.isEmpty());
        QCOMPARE(window.view()->title(), QStringLiteral("Plasma Glance"));
        QCOMPARE(h.presenter->placed().content.title, left);
        QVERIFY(h.presenter->placed().content.card == glance::Card());
        QVERIFY(h.cards->last.card == glance::Card());
    }

    // Numbers and names too long for the corner, from the request to the texts in the real window.
    void longTextsStayReadable() {
        FakeBridge bridge;
        QVERIFY(bridge.start());
        glance::QuickOverlayWindow window;
        Harness h(1500, QByteArray(), glance::kForwardGiveUpMs, glance::kTakeTimeoutMs, &window);
        window.view()->resize(538, 700);
        QVERIFY(h.meetBridge());
        const auto show = [&](const QString &id, const QJsonObject &card) {
            return h
                .run({{QStringLiteral("id"), id},
                      {QStringLiteral("command"), QStringLiteral("show")},
                      {QStringLiteral("key"), QStringLiteral("facts")},
                      {QStringLiteral("duration"), 0},
                      {QStringLiteral("content"), card}},
                     bridge.uniqueName())
                .value(QStringLiteral("ok"))
                .toBool();
        };
        // The texts of the rows on the screen, and whether a Text had to cut or break one itself.
        bool changed = false;
        QList<QPair<int, double>> sizes; // of the text, and the width of its column
        const auto texts = [&] {
            QStringList shown;
            changed = false;
            sizes.clear();
            const auto *rows = window.view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("rows"));
            QList<QQuickItem *> below = rows ? rows->childItems() : QList<QQuickItem *>();
            while (!below.isEmpty()) {
                const QQuickItem *item = below.takeFirst();
                below = item->childItems() + below;
                const QString text = item->property("text").toString();
                if (!item->inherits("QQuickText") || text.isEmpty())
                    continue;
                shown.append(text);
                sizes.append({item->property("font").value<QFont>().pixelSize(), item->width()});
                changed = changed || item->property("truncated").toBool() ||
                          item->property("lineCount").toInt() != text.count(QLatin1Char('\n')) + 1;
            }
            return shown;
        };
        for (const char *unit : {"kWh", "MWh"}) {
            const QString after = QLatin1Char(' ') + QLatin1String(unit);
            QVERIFY(show(QLatin1String(unit), cardJson(QStringLiteral("chart"),
                                                       bars({{QStringLiteral("Far"), -123456789012.345},
                                                             {QStringLiteral("Near"), 12.34567}}),
                                                       {{QStringLiteral("unit"), QLatin1String(unit)}})));
            QTRY_VERIFY2(texts().size() == 4 && texts().at(3) == QStringLiteral("12.346") + after,
                         qPrintable(texts().join(QLatin1Char('|'))));
            const QString far = texts().at(1);
            QVERIFY2(far.endsWith(after) && far.contains(QStringLiteral("e+11")), qPrintable(far));
            QVERIFY2(glance::chartForms(-123456789012.345, 4, 3).contains(far.chopped(after.size())),
                     qPrintable(far));
            // Both bars have the same length to fill.
            const auto *rows = window.view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("rows"));
            QList<double> tracks;
            for (const QQuickItem *row : rows->childItems()) {
                for (const QQuickItem *item : row->childItems()) {
                    if (item->objectName() == QLatin1String("track"))
                        tracks.append(item->width());
                }
            }
            // A screen reader gets every digit.
            QStringList names;
            for (QQuickItem *row : rows->childItems()) {
                QAccessibleInterface *reader = QAccessible::queryAccessibleInterface(row);
                if (reader && reader->role() == QAccessible::ListItem)
                    names.append(reader->text(QAccessible::Name));
            }
            QCOMPARE(names, (QStringList{QStringLiteral("Far: -123456789012.345") + after,
                                         QStringLiteral("Near: 12.34567") + after}));
            QCOMPARE(tracks.size(), 2);
            QVERIFY(tracks.first() > 0);
            QCOMPARE(tracks.first(), tracks.last());
            QVERIFY(!changed);
        }

        // Where three digits have no room even beside the shortest bar, there are as many as fit.
        const QStringList forms = glance::chartForms(-123456789012.345);
        int below = 0;
        for (int length = 6; length <= 21; ++length) {
            QString after = QLatin1Char(' ') + QString(length / 2, QLatin1Char('n'));
            if (length % 2 == 1)
                after += QLatin1Char('i');
            QVERIFY(show(QStringLiteral("unit %1").arg(length),
                         cardJson(QStringLiteral("chart"),
                                  bars({{QString(32, QLatin1Char('m')), -123456789012.345},
                                        {QStringLiteral("Near"), length}}),
                                  {{QStringLiteral("unit"), after.trimmed()}})));
            // The second number says which card is on the screen.
            QTRY_VERIFY(texts().size() == 4 &&
                        texts().at(3).section(QLatin1Char(' '), 0, 0) == QString::number(length));
            const QString far = texts().at(1);
            const QString digits = far.section(QLatin1Char(' '), 0, 0);
            const qsizetype form = forms.indexOf(digits);
            QVERIFY2(form >= 0, qPrintable(far));
            if (!far.endsWith(after) || glance::chartForms(-123456789012.345, 4, 3).contains(digits))
                continue;
            ++below;
            const auto *rows = window.view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("rows"));
            const QQuickItem *track = nullptr;
            for (const QQuickItem *row : rows->childItems()) {
                for (const QQuickItem *item : row->childItems()) {
                    if (item->objectName() == QLatin1String("track"))
                        track = item;
                }
            }
            QVERIFY(track);
            // The corners of a bar are 4 units round; its least length is 56 units.
            const double room = sizes.at(1).second + track->width() -
                                std::floor(56 * track->property("radius").toDouble() / 4);
            QVERIFY2(std::ceil(advance(forms.at(form - 1) + after, sizes.at(1).first, true)) + 1 > room,
                     qPrintable(far));
        }
        QVERIFY(below > 0);

        const QString endless(40, QLatin1Char('m'));
        QVERIFY(show(
            QStringLiteral("b"),
            cardJson(QStringLiteral("comparison"),
                     {compared(QStringLiteral("Genre"), {QStringLiteral("War and love"),
                                                         QStringLiteral("Horror"), QString(), QString()})},
                     {{QStringLiteral("columns"),
                       QJsonArray{endless, QStringLiteral("Sunrise"), QStringLiteral("Faust"),
                                  QStringLiteral("Wings")}}})));
        QTRY_VERIFY2(texts().size() == 7, qPrintable(texts().join(QLatin1Char('|'))));
        const QStringList shown = texts();
        QVERIFY(!changed);
        QVERIFY(keepsWords(shown.first(), endless, sizes.first().first, sizes.first().second));
        QCOMPARE(texts().mid(1, 4), (QStringList{QStringLiteral("Sunrise"), QStringLiteral("Faust"),
                                                 QStringLiteral("Wings"), QStringLiteral("Genre")}));
        QVERIFY(
            keepsWords(shown.at(5), QStringLiteral("War and love"), sizes.at(5).first, sizes.at(5).second));
        QCOMPARE(texts().at(6), QStringLiteral("Horror"));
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
