#include "sourceplan.h"

#include <QTest>

using namespace glance;

class SourcePlanTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void backoffGrowsToThirtySeconds() {
        QCOMPARE(backoffMs(0), 1000);
        QCOMPARE(backoffMs(1), 2000);
        QCOMPARE(backoffMs(4), 16000);
        QCOMPARE(backoffMs(5), 30000);
        QCOMPARE(backoffMs(50), 30000);
    }

    void triesEachSourceThenWaits() {
        SourcePlan plan({{QStringLiteral("hls"), QUrl()},
                         {QStringLiteral("mjpeg"), QUrl()},
                         {QStringLiteral("snapshot"), QUrl()}});
        QCOMPARE(plan.current()->kind, QStringLiteral("hls"));
        QCOMPARE(plan.failed(), 0);
        QCOMPARE(plan.current()->kind, QStringLiteral("mjpeg"));
        QCOMPARE(plan.failed(), 0);
        QCOMPARE(plan.current()->kind, QStringLiteral("snapshot"));
        QCOMPARE(plan.failed(), 1000);
        QCOMPARE(plan.current()->kind, QStringLiteral("hls"));
        QCOMPARE(plan.index(), 0);
        plan.failed();
        plan.failed();
        QCOMPARE(plan.failed(), 2000);
        QCOMPARE(plan.round(), 2);
        plan.succeeded();
        QCOMPARE(plan.round(), 0);
        plan.failed();
        plan.failed();
        QCOMPARE(plan.failed(), 1000);
    }

    void noSources() {
        SourcePlan plan({});
        QVERIFY(!plan.current());
        QCOMPARE(plan.failed(), 1000);
        QCOMPARE(plan.failed(), 2000);
    }
};

QTEST_GUILESS_MAIN(SourcePlanTest)
#include "tst_sourceplan.moc"
