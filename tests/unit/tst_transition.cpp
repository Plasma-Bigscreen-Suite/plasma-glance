#include "transition.h"

#include <QTest>

using namespace glance;

namespace {

using Steps = QList<Step>;

Visible passive(const QString &id = QStringLiteral("a"), int revision = 0) {
    return {id, revision, Presentation::Passive, Interruption::None};
}

Visible focused(Presentation presentation, Interruption interruption, const QString &id = QStringLiteral("a"),
                int revision = 0) {
    return {id, revision, presentation, interruption};
}

} // namespace

class TransitionTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void sameIsEmpty() {
        QCOMPARE(transition({}, {}, true), Steps());
        QCOMPARE(transition(passive(), passive(), true), Steps());
    }

    void idleToPassive() {
        QCOMPARE(transition({}, passive(), true), (Steps{Step::LoadContent, Step::Configure, Step::Map}));
    }

    void idleToFullscreenWithMediaBeginsFirst() {
        QCOMPARE(transition({}, focused(Presentation::Fullscreen, Interruption::Pause), true),
                 (Steps{Step::BeginInterruption, Step::LoadContent, Step::Configure, Step::Map}));
    }

    void idleToFocusedWithoutMediaGuards() {
        QCOMPARE(transition({}, focused(Presentation::Interactive, Interruption::Guard), true),
                 (Steps{Step::BeginInterruption, Step::LoadContent, Step::Configure, Step::Map}));
    }

    void expandRemaps() {
        QCOMPARE(transition(passive(), focused(Presentation::Fullscreen, Interruption::Guard), true),
                 (Steps{Step::BeginInterruption, Step::Unmap, Step::Configure, Step::Map}));
    }

    void expandLive() {
        QCOMPARE(transition(passive(), focused(Presentation::Fullscreen, Interruption::Pause), false),
                 (Steps{Step::BeginInterruption, Step::Configure}));
    }

    void minimizeEndsLast() {
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Guard), passive(), true),
                 (Steps{Step::Unmap, Step::Configure, Step::Map, Step::EndInterruption}));
    }

    void dismissFullscreenEndsAfterUnmap() {
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Pause), {}, true),
                 (Steps{Step::Unmap, Step::UnloadContent, Step::EndInterruption}));
        QCOMPARE(transition(passive(), {}, true), (Steps{Step::Unmap, Step::UnloadContent}));
    }

    void replaceContentKeepsInterruption() {
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Pause),
                            focused(Presentation::Fullscreen, Interruption::Pause, QStringLiteral("a"), 1),
                            true),
                 (Steps{Step::Unmap, Step::UnloadContent, Step::LoadContent, Step::Configure, Step::Map}));
        // A pause held covers a guard.
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Pause),
                            focused(Presentation::Interactive, Interruption::Guard), true),
                 (Steps{Step::Configure}));
    }

    void guardBecomesPause() {
        QCOMPARE(transition(focused(Presentation::Interactive, Interruption::Guard),
                            focused(Presentation::Fullscreen, Interruption::Pause), true),
                 (Steps{Step::BeginInterruption, Step::Configure, Step::EndInterruption}));
    }

    void otherOverlayReloads() {
        QCOMPARE(transition(passive(),
                            focused(Presentation::Fullscreen, Interruption::Pause, QStringLiteral("b")),
                            true),
                 (Steps{Step::BeginInterruption, Step::Unmap, Step::UnloadContent, Step::LoadContent,
                        Step::Configure, Step::Map}));
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Guard),
                            passive(QStringLiteral("b")), true),
                 (Steps{Step::Unmap, Step::UnloadContent, Step::LoadContent, Step::Configure, Step::Map,
                        Step::EndInterruption}));
    }

    void moveOnlyConfigures() {
        QCOMPARE(transition(focused(Presentation::Interactive, Interruption::Guard),
                            focused(Presentation::Fullscreen, Interruption::Guard), true),
                 (Steps{Step::Configure}));
    }

    void visibleOfEngine() {
        qint64 now = 0;
        Engine engine([&now] { return now; }, QStringLiteral("t"));
        QCOMPARE(visibleOf(engine), Visible());
        QVERIFY(!visibleOf(engine).focused());

        ShowSpec spec;
        spec.content.type = QStringLiteral("camera");
        spec.pauseMedia = true;
        engine.show(spec, Origin::Automation);
        QCOMPARE(visibleOf(engine), passive(QStringLiteral("t-1")));
        engine.expand(QString(), Origin::Person);
        QCOMPARE(visibleOf(engine),
                 focused(Presentation::Fullscreen, Interruption::Pause, QStringLiteral("t-1")));

        spec.pauseMedia = false;
        spec.key = QStringLiteral("k");
        engine.dismiss(QString(), true);
        engine.show(spec, Origin::Automation);
        engine.expand(QString(), Origin::Person);
        QCOMPARE(visibleOf(engine).interruption, Interruption::Guard);

        // Interactive never pauses media, even when asked.
        spec.presentation = Presentation::Interactive;
        spec.pauseMedia = true;
        engine.dismiss(QString(), true);
        engine.show(spec, Origin::Person);
        QCOMPARE(visibleOf(engine).interruption, Interruption::Guard);
        QCOMPARE(visibleOf(engine).presentation, Presentation::Interactive);
        QVERIFY(visibleOf(engine).focused());
    }
};

QTEST_GUILESS_MAIN(TransitionTest)
#include "tst_transition.moc"
