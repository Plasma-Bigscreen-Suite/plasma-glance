// The real service while a film player has the display: what arrives at a fake
// org.bigscreen.ExclusiveDisplay on the test's private bus.
#include "fakedisplay.h"
#include "serviceprocess.h"

#include <QDateTime>
#include <QTest>

using namespace testing;

namespace {

QJsonObject show(const QString &id, const QJsonObject &content, int duration = 30) {
    return {{QStringLiteral("id"), id},
            {QStringLiteral("command"), QStringLiteral("show")},
            {QStringLiteral("duration"), duration},
            {QStringLiteral("content"), content}};
}

QJsonObject note(const QString &id, const QString &title, int duration = 30) {
    return show(id,
                {{QStringLiteral("type"), QStringLiteral("notification")}, {QStringLiteral("title"), title}},
                duration);
}

bool ok(const QJsonObject &reply) {
    return reply.value(QStringLiteral("ok")).toBool();
}

const QString kInFilm = QStringLiteral("surface in the film");

} // namespace

class FilmFlowTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void nothingWithoutTheService() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(ok(execute(note(QStringLiteral("n1"), QStringLiteral("Door")))));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QCOMPARE(service.indexOf(QStringLiteral("cards in films")), -1);
        QCOMPARE(service.indexOf(QStringLiteral("the display is")), -1);
        QCOMPARE(service.stop(), 0);
    }

    void cardComesAndGoes() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        fake.play();
        QVERIFY(service.waitForLine(QStringLiteral("takes images")));
        QVERIFY(ok(execute(note(QStringLiteral("c1"), QStringLiteral("Door")))));
        QTRY_COMPARE(fake.image().opacity, 1.0);
        QVERIFY(service.indexOf(kInFilm) >= 0);
        QCOMPARE(fake.images.size(), 1);
        QVERIFY(ok(execute({{QStringLiteral("id"), QStringLiteral("c2")},
                            {QStringLiteral("command"), QStringLiteral("dismiss")}})));
        QTRY_VERIFY(!fake.has());
        // One whose time runs out.
        QVERIFY(ok(execute(note(QStringLiteral("c3"), QStringLiteral("Door"), 2))));
        QTRY_VERIFY(fake.has());
        QTRY_VERIFY_WITH_TIMEOUT(!fake.has(), 10000);
        QCOMPARE(service.stop(), 0);
    }

    // A timer: a new picture each second, of the same image. It asks for the keyboard; there is no bridge
    // that could have the film give the display back.
    void timerCounts() {
        FakeDisplay fake;
        fake.inUse = fake.available = true;
        fake.info = FakeDisplay::info4k();
        QVERIFY(fake.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(service.waitForLine(QStringLiteral("takes images")));
        const QJsonObject timer{
            {QStringLiteral("label"), QStringLiteral("Tea")},
            {QStringLiteral("duration"), 300},
            {QStringLiteral("ends_at"), QDateTime::currentMSecsSinceEpoch() / 1000 + 200}};
        QVERIFY(ok(execute({{QStringLiteral("id"), QStringLiteral("t1")},
                            {QStringLiteral("command"), QStringLiteral("open")},
                            {QStringLiteral("experience"), QStringLiteral("timer")},
                            {QStringLiteral("params"), timer}})));
        QTRY_COMPARE(fake.image().opacity, 1.0);
        const int before = fake.count(QStringLiteral("Update"));
        QTest::qWait(3000);
        const int updates = fake.count(QStringLiteral("Update")) - before;
        QVERIFY2(updates >= 2 && updates <= 4, qPrintable(QString::number(updates)));
        QCOMPARE(fake.count(QStringLiteral("Submit")), 1);
        QCOMPARE(service.stop(), 0);
    }

    void displayGoesBackUnderACard() {
        FakeDisplay fake;
        QVERIFY(fake.start());
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(ok(execute(note(QStringLiteral("d1"), QStringLiteral("Door")))));
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        fake.take();
        QVERIFY(service.waitForLine(QStringLiteral("surface unmapped")));
        fake.play();
        QTRY_COMPARE(fake.image().opacity, 1.0);
        service.lines.clear();
        fake.returning();
        fake.free();
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QCOMPARE(state().value(QStringLiteral("active")).toObject().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Door"));
        QCOMPARE(service.stop(), 0);
    }
};

QTEST_MAIN(FilmFlowTest)
#include "tst_film_flow.moc"
