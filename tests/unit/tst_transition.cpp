#include "settings.h"
#include "transition.h"

#include <QJsonArray>
#include <QJsonDocument>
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

const ExperienceRegistry &registry() {
    static const ExperienceRegistry registry(true);
    return registry;
}

// The interruption the overlay of `request` holds under the settings file `settings`.
Interruption interruptionFor(const QJsonObject &request, const QByteArray &settings = "{}") {
    const Settings parsed = parseSettings(settings);
    ParseContext context{{QStringLiteral("https://ha.lan:443")}, &registry()};
    context.defaultPauseMedia = parsed.defaultPauseMedia;
    const ParseResult result = parseRequest(QJsonDocument(request).toJson(), context);
    if (result.error)
        qFatal("%s", qPrintable(result.error->message));
    Overlay overlay;
    overlay.spec = result.request.show;
    overlay.presentation = overlay.spec.presentation;
    return interruptionOf(overlay);
}

QJsonObject note(const QString &presentation, const QJsonValue &pauseMedia = QJsonValue::Undefined) {
    QJsonObject request{
        {QStringLiteral("id"), QStringLiteral("r")},
        {QStringLiteral("command"), QStringLiteral("show")},
        {QStringLiteral("presentation"), presentation},
        {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("notification")},
                                                {QStringLiteral("title"), QStringLiteral("Hello")}}}};
    request.insert(QStringLiteral("pause_media"), pauseMedia); // undefined: left out
    return request;
}

QJsonObject openRequest(const QString &experience, const QJsonObject &params,
                        const QJsonValue &pauseMedia = QJsonValue::Undefined) {
    QJsonObject request{{QStringLiteral("id"), QStringLiteral("r")},
                        {QStringLiteral("command"), QStringLiteral("open")},
                        {QStringLiteral("experience"), experience},
                        {QStringLiteral("params"), params}};
    request.insert(QStringLiteral("pause_media"), pauseMedia);
    return request;
}

// Every experience but the quick menu, with parameters it accepts.
QList<std::pair<QString, QJsonObject>> experiences() {
    const QJsonObject door{{QStringLiteral("entity"), QStringLiteral("camera.door")}};
    const QJsonObject garden{{QStringLiteral("entity"), QStringLiteral("camera.garden")}};
    const QJsonObject url{{QStringLiteral("url"), QStringLiteral("https://ha.lan/x")}};
    const QJsonObject weather{{QStringLiteral("condition"), QStringLiteral("sunny")},
                              {QStringLiteral("temperature"), 21},
                              {QStringLiteral("unit"), QStringLiteral("°C")}};
    return {{QStringLiteral("camera"), door},
            {QStringLiteral("cameras"), {{QStringLiteral("cameras"), QJsonArray{door, garden}}}},
            {QStringLiteral("image"), url},
            {QStringLiteral("video"), url},
            {QStringLiteral("dashboard"), url},
            {QStringLiteral("timer"), {{QStringLiteral("ends_at"), 1}, {QStringLiteral("duration"), 1}}},
            {QStringLiteral("weather"), {{QStringLiteral("current"), weather}}}};
}

const QString kFullscreen = QStringLiteral("fullscreen");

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
        QCOMPARE(transition({}, focused(Presentation::Fullscreen, Interruption::Takeover), true),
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
        QCOMPARE(transition(passive(), focused(Presentation::Fullscreen, Interruption::Takeover), false),
                 (Steps{Step::BeginInterruption, Step::Configure}));
    }

    void minimizeEndsLast() {
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Guard), passive(), true),
                 (Steps{Step::Unmap, Step::Configure, Step::Map, Step::EndInterruption}));
    }

    void dismissFullscreenEndsAfterUnmap() {
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Takeover), {}, true),
                 (Steps{Step::Unmap, Step::UnloadContent, Step::EndInterruption}));
        QCOMPARE(transition(passive(), {}, true), (Steps{Step::Unmap, Step::UnloadContent}));
    }

    void replaceContentKeepsInterruption() {
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Takeover),
                            focused(Presentation::Fullscreen, Interruption::Takeover, QStringLiteral("a"), 1),
                            true),
                 (Steps{Step::Unmap, Step::UnloadContent, Step::LoadContent, Step::Configure, Step::Map}));
        // A takeover held covers a guard.
        QCOMPARE(transition(focused(Presentation::Fullscreen, Interruption::Takeover),
                            focused(Presentation::Interactive, Interruption::Guard), true),
                 (Steps{Step::Configure}));
    }

    void takeoverHandsOverToAGuard() {
        const Visible menu = focused(Presentation::Fullscreen, Interruption::Guard, QStringLiteral("b"));
        Visible held;
        held.interruption = Interruption::Takeover;
        QCOMPARE(transition(held, menu, true, true),
                 (Steps{Step::BeginInterruption, Step::LoadContent, Step::Configure, Step::Map,
                        Step::EndInterruption}));
        QCOMPARE(transition(held, menu, true), (Steps{Step::LoadContent, Step::Configure, Step::Map}));
    }

    void guardBecomesTakeover() {
        QCOMPARE(transition(focused(Presentation::Interactive, Interruption::Guard),
                            focused(Presentation::Fullscreen, Interruption::Takeover), true),
                 (Steps{Step::BeginInterruption, Step::Configure, Step::EndInterruption}));
    }

    void otherOverlayReloads() {
        QCOMPARE(transition(passive(),
                            focused(Presentation::Fullscreen, Interruption::Takeover, QStringLiteral("b")),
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

    // A takeover that was asked for before anything was shown, and is no longer wanted, or is wanted by
    // another overlay: only what is on screen is taken off, and there is no second takeover.
    void takeoverHeldWithNothingShown() {
        Visible held;
        held.interruption = Interruption::Takeover;
        QCOMPARE(transition(held, {}, true), Steps{Step::EndInterruption});
        QCOMPARE(transition(held, focused(Presentation::Fullscreen, Interruption::Takeover), true),
                 (Steps{Step::LoadContent, Step::Configure, Step::Map}));
        // The passive card it was asked for is on screen as it should be.
        Visible card = passive();
        card.interruption = Interruption::Takeover;
        QCOMPARE(transition(card, passive(), true), Steps{Step::EndInterruption});
    }

    void fullscreenTakesTheSoundByDefault() {
        QCOMPARE(interruptionFor(note(kFullscreen)), Interruption::Takeover);
        QCOMPARE(interruptionFor(note(kFullscreen, true)), Interruption::Takeover);
        QCOMPARE(interruptionFor(note(QStringLiteral("interactive"))), Interruption::Guard);
        QCOMPARE(interruptionFor(note(QStringLiteral("interactive"), true)), Interruption::Guard);
        const QJsonObject camera{{QStringLiteral("entity"), QStringLiteral("camera.door")}};
        QCOMPARE(interruptionFor(openRequest(QStringLiteral("camera"), camera)), Interruption::Takeover);
        // A passive card a person expands.
        qint64 now = 0;
        Engine engine([&now] { return now; }, QStringLiteral("t"));
        engine.show(ShowSpec(), Origin::Automation);
        engine.expand(QString(), Origin::Person);
        QCOMPARE(visibleOf(engine).interruption, Interruption::Takeover);
    }

    void explicitOptOutGuards() {
        QCOMPARE(interruptionFor(note(kFullscreen, false)), Interruption::Guard);
        QCOMPARE(interruptionFor(note(kFullscreen, false), R"({"default_pause_media": true})"),
                 Interruption::Guard);
        const QJsonObject camera{{QStringLiteral("entity"), QStringLiteral("camera.door")}};
        QCOMPARE(interruptionFor(openRequest(QStringLiteral("camera"), camera, false)), Interruption::Guard);
    }

    // The quick menu takes the keyboard only: what plays goes on, however it is opened.
    void quickMenuAlwaysGuards() {
        const QString menu = QStringLiteral("tv-controls");
        for (const QString &presentation : {kFullscreen, QStringLiteral("interactive")}) {
            QJsonObject opened = openRequest(menu, {});
            opened.insert(QStringLiteral("presentation"), presentation);
            QCOMPARE(interruptionFor(opened), Interruption::Guard);
            QJsonObject shown = note(presentation);
            shown.insert(QStringLiteral("content"),
                         QJsonObject{{QStringLiteral("type"), QStringLiteral("experience")},
                                     {QStringLiteral("experience"), menu}});
            QCOMPARE(interruptionFor(shown), Interruption::Guard);
            shown.insert(QStringLiteral("pause_media"), true);
            QCOMPARE(interruptionFor(shown), Interruption::Guard);
        }
    }

    void silentFullscreenCardsTakeTheSound() {
        const QStringList silent{QStringLiteral("image"), QStringLiteral("timer"), QStringLiteral("weather")};
        for (const auto &[experience, params] : experiences()) {
            if (!silent.contains(experience))
                continue;
            QCOMPARE(interruptionFor(openRequest(experience, params)), Interruption::Takeover);
            QCOMPARE(interruptionFor(openRequest(experience, params, true)), Interruption::Takeover);
            QJsonObject card = openRequest(experience, params);
            card.insert(QStringLiteral("presentation"), QStringLiteral("interactive"));
            QCOMPARE(interruptionFor(card), Interruption::Guard);
        }
    }

    // The stored setting is for `show` only.
    void openDefaultsTakeTheSound() {
        for (const auto &[experience, params] : experiences()) {
            QCOMPARE(interruptionFor(openRequest(experience, params)), Interruption::Takeover);
            QCOMPARE(interruptionFor(openRequest(experience, params), R"({"default_pause_media": false})"),
                     Interruption::Takeover);
        }
    }

    void explicitFalseGuardsEveryExperience() {
        QCOMPARE(experiences().size() + 1, registry().all().size()); // all but the quick menu
        for (const auto &[experience, params] : experiences())
            QCOMPARE(interruptionFor(openRequest(experience, params, false)), Interruption::Guard);
        QCOMPARE(interruptionFor(openRequest(QStringLiteral("tv-controls"), {}, false)), Interruption::Guard);
    }

    // A settings file with the key means what it meant; only without the key fullscreen takes the
    // sound.
    void storedSettingKeepsItsMeaning() {
        QCOMPARE(interruptionFor(note(kFullscreen), R"({"default_pause_media": false})"),
                 Interruption::Guard);
        QCOMPARE(interruptionFor(note(kFullscreen), R"({"default_pause_media": true})"),
                 Interruption::Takeover);
        QCOMPARE(interruptionFor(note(kFullscreen), R"({"overscan": 0})"), Interruption::Takeover);
        QCOMPARE(interruptionFor(note(kFullscreen, true), R"({"default_pause_media": false})"),
                 Interruption::Takeover);
    }

    void passiveCallsNothing() {
        for (const QJsonValue &pauseMedia :
             {QJsonValue(QJsonValue::Undefined), QJsonValue(true), QJsonValue(false)})
            QCOMPARE(interruptionFor(note(QStringLiteral("passive"), pauseMedia)), Interruption::None);
        QCOMPARE(interruptionOf(Overlay()), Interruption::None);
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
                 focused(Presentation::Fullscreen, Interruption::Takeover, QStringLiteral("t-1")));

        spec.pauseMedia = false;
        spec.key = QStringLiteral("k");
        engine.dismiss(QString(), true);
        engine.show(spec, Origin::Automation);
        engine.expand(QString(), Origin::Person);
        QCOMPARE(visibleOf(engine).interruption, Interruption::Guard);

        // Interactive never takes the sound, even when asked.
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
