// The client of org.bigscreen.ExclusiveDisplay against a fake service on the test's private bus.
#include "displayclient.h"
#include "fakedisplay.h"

#include <QDBusConnectionInterface>
#include <QSignalSpy>
#include <QTest>

using namespace glance;
using namespace testing;

namespace {

QImage picture(QRgb colour = qRgba(10, 20, 30, 40)) {
    QImage image(7, 3, QImage::Format_RGBA8888_Premultiplied);
    image.fill(colour);
    return image;
}

const QJsonObject kSize{
    {QStringLiteral("width"), 7}, {QStringLiteral("height"), 3}, {QStringLiteral("x"), 5}};

} // namespace

class DisplayClientTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void nobodyIsThere() {
        DisplayClient client(QDBusConnection::sessionBus());
        QSignalSpy changed(&client, &DisplayClient::changed);
        QTest::qWait(200);
        QVERIFY(!client.present());
        QVERIFY(!client.taken());
        QVERIFY(!client.available());
        QCOMPARE(changed.size(), 0);
    }

    void followsTheDisplay() {
        FakeDisplay fake;
        DisplayClient client(QDBusConnection::sessionBus());
        QSignalSpy changed(&client, &DisplayClient::changed);
        QVERIFY(fake.start());
        QTRY_VERIFY(client.present());
        QVERIFY(!client.taken());
        fake.take();
        QTRY_VERIFY(client.taken());
        QVERIFY(!client.available());
        fake.play();
        QTRY_VERIFY(client.available());
        QCOMPARE(client.info().screen(), QSize(1707, 960));
        fake.returning();
        QTRY_VERIFY(!client.available());
        QVERIFY(client.taken());
        fake.free();
        QTRY_VERIFY(!client.taken());
        // Nothing new: no signal.
        QTRY_COMPARE(changed.size(), 5);
        fake.free();
        QTest::qWait(100);
        QCOMPARE(changed.size(), 5);
    }

    // Glance starts, or the service comes back, in the middle of a film.
    void joinsAFilm() {
        FakeDisplay fake;
        fake.inUse = fake.available = true;
        fake.info = FakeDisplay::info4k();
        QVERIFY(fake.start());
        DisplayClient client(QDBusConnection::sessionBus());
        QTRY_VERIFY(client.available());
        QVERIFY(client.taken());
        fake.stop();
        QTRY_VERIFY(!client.present());
        QVERIFY(!client.taken());
        QVERIFY(!client.available());
        QVERIFY(fake.start());
        QTRY_VERIFY(client.available());
    }

    void serviceWithoutImages() {
        FakeDisplay fake;
        fake.hasOverlays = false;
        fake.inUse = true;
        QVERIFY(fake.start());
        DisplayClient client(QDBusConnection::sessionBus());
        QTRY_VERIFY(client.taken());
        QTest::qWait(100);
        QVERIFY(!client.available());
    }

    void uselessInfoIsNotAvailable() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        DisplayClient client(QDBusConnection::sessionBus());
        fake.play({{QStringLiteral("width"), 3840}});
        QTRY_VERIFY(client.taken());
        QTest::qWait(100);
        QVERIFY(!client.available());
    }

    void images() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        DisplayClient client(QDBusConnection::sessionBus());
        QStringList answers;
        const auto answer = [&answers](const QString &error) { answers.append(error); };
        const QString id = QStringLiteral("card");
        QTRY_VERIFY(client.present());
        client.submit(id, picture(), kSize, answer);
        QTRY_COMPARE(answers, QStringList{QStringLiteral("Unavailable")});
        fake.play();
        QTRY_VERIFY(client.available());
        answers.clear();
        client.update(id, picture(), {}, answer);
        QTRY_COMPARE(answers, QStringList{QStringLiteral("NotFound")});
        answers.clear();
        // The pixels arrive as they are, in memory that is sealed (the fake refuses any other).
        client.submit(id, picture(), kSize, answer);
        client.update(id, picture(qRgba(1, 2, 3, 4)), {}, answer);
        client.touch(id, {{QStringLiteral("opacity"), 0.5}}, answer);
        QTRY_COMPARE(answers, (QStringList{QString(), QString(), QString()}));
        QCOMPARE(fake.image().picture, picture(qRgba(1, 2, 3, 4)));
        QCOMPARE(fake.image().at, QPoint(5, 0));
        QCOMPARE(fake.image().opacity, 0.5);
        client.clear(id);
        QTRY_VERIFY(!fake.has());
    }

    void droppedImages() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        DisplayClient client(QDBusConnection::sessionBus());
        QSignalSpy dropped(&client, &DisplayClient::dropped);
        fake.play();
        QTRY_VERIFY(client.available());
        client.submit(QStringLiteral("card"), picture(), kSize, [](const QString &) {});
        QTRY_VERIFY(fake.has());
        fake.drop(QStringLiteral("expired"));
        QTRY_COMPARE(dropped.size(), 1);
        QCOMPARE(dropped.first(), (QList<QVariant>{QStringLiteral("card"), QStringLiteral("expired")}));
    }

    // Nothing Glance does may start the service: that would be somebody's Acquire.
    void neverStartsTheService() {
        DisplayClient client(QDBusConnection::sessionBus());
        QStringList answers;
        client.submit(QStringLiteral("card"), picture(), kSize,
                      [&answers](const QString &error) { answers.append(error); });
        QTRY_COMPARE(answers.size(), 1);
        QVERIFY(!answers.first().isEmpty());
        QVERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(kDisplay));
    }
};

QTEST_MAIN(DisplayClientTest)
#include "tst_displayclient.moc"
