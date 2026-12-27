#include "experiences.h"

#include <QJsonObject>
#include <QTest>

using namespace glance;

class ExperiencesTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void builtIns() {
        const ExperienceRegistry registry;
        QStringList ids;
        for (const ExperienceInfo &info : registry.all())
            ids.append(info.id);
        QCOMPARE(ids,
                 (QStringList{QStringLiteral("camera"), QStringLiteral("cameras"),
                              QStringLiteral("tv-controls"), QStringLiteral("image"), QStringLiteral("video"),
                              QStringLiteral("timer"), QStringLiteral("weather")}));
        QVERIFY(!registry.find(QStringLiteral("dashboard")));
        QVERIFY(registry.leftOut(QStringLiteral("dashboard")));
        QVERIFY(!registry.leftOut(QStringLiteral("nope")));
        QVERIFY(!registry.find(QStringLiteral("nope")));
    }

    void policies() {
        const ExperienceRegistry registry;
        const ExperienceInfo *controls = registry.find(QStringLiteral("tv-controls"));
        QVERIFY(controls->needsKeyboard);
        QCOMPARE(controls->interruption, QStringLiteral("never"));
        QCOMPARE(controls->presentations,
                 (QStringList{QStringLiteral("interactive"), QStringLiteral("fullscreen")}));
        QVERIFY(controls->refusedWhileLocked);
        QCOMPARE(controls->dismissal, QStringLiteral("back"));
        const ExperienceInfo *video = registry.find(QStringLiteral("video"));
        QCOMPARE(video->interruption, QStringLiteral("optional_on"));
        QCOMPARE(video->audio, QStringLiteral("on"));
        QCOMPARE(video->requiredParams, QStringList{QStringLiteral("url")});
        const ExperienceInfo *camera = registry.find(QStringLiteral("camera"));
        QCOMPARE(camera->interruption, QStringLiteral("optional_on"));
        QCOMPARE(camera->audio, QStringLiteral("muted"));
        QCOMPARE(camera->requiredParams, QStringList{QStringLiteral("entity")});
    }

    // Cards for Plasma Assist's expanded answers: focused, without sound of their own, refused when locked.
    void timerAndWeather() {
        const ExperienceRegistry registry;
        const ExperienceInfo *timer = registry.find(QStringLiteral("timer"));
        QCOMPARE(timer->contentType, QStringLiteral("timer"));
        QCOMPARE(timer->params, (QStringList{QStringLiteral("ends_at"), QStringLiteral("duration"),
                                             QStringLiteral("label")}));
        QCOMPARE(timer->requiredParams, (QStringList{QStringLiteral("ends_at"), QStringLiteral("duration")}));
        const ExperienceInfo *weather = registry.find(QStringLiteral("weather"));
        QCOMPARE(weather->params,
                 (QStringList{QStringLiteral("title"), QStringLiteral("current"), QStringLiteral("hours")}));
        QCOMPARE(weather->requiredParams, QStringList{QStringLiteral("current")});
        for (const ExperienceInfo *info : {timer, weather}) {
            QCOMPARE(info->presentations,
                     (QStringList{QStringLiteral("interactive"), QStringLiteral("fullscreen")}));
            QVERIFY(info->needsKeyboard);
            QCOMPARE(info->interruption, QStringLiteral("optional_on"));
            QCOMPARE(info->audio, QStringLiteral("none"));
            QCOMPARE(info->dismissal, QStringLiteral("back"));
            QVERIFY(info->refusedWhileLocked);
        }
    }

    void json() {
        const ExperienceRegistry registry(true);
        const QJsonArray list = registry.toJson();
        QCOMPARE(list.size(), 8);
        const QJsonObject dashboard = list.last().toObject();
        QCOMPARE(dashboard.value(QStringLiteral("id")).toString(), QStringLiteral("dashboard"));
        QCOMPARE(dashboard.value(QStringLiteral("params")).toArray(), QJsonArray{QStringLiteral("url")});
        QCOMPARE(dashboard.value(QStringLiteral("presentations")).toArray(),
                 (QJsonArray{QStringLiteral("interactive"), QStringLiteral("fullscreen")}));
        QVERIFY(!registry.leftOut(QStringLiteral("dashboard")));
        QCOMPARE(list.first().toObject().keys(), (QStringList{QStringLiteral("id"), QStringLiteral("params"),
                                                              QStringLiteral("presentations")}));
    }
};

QTEST_GUILESS_MAIN(ExperiencesTest)
#include "tst_experiences.moc"
