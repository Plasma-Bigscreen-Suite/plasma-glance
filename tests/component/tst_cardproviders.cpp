// The timer and weather providers with an injected clock and real timers; nothing leaves Glance.
#include "providers/timerprovider.h"
#include "providers/weatherprovider.h"

#include <QSignalSpy>
#include <QTest>

using namespace glance;

class CardProvidersTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void timerCountsDownAndEnds() {
        qint64 now = 1'000'000;
        ProviderContext context;
        context.clock = [&now] { return now; };
        Content content;
        content.type = QStringLiteral("timer");
        content.endsAt = 1002.2;
        content.timerDuration = 10;
        TimerProvider timer(content, context);
        QCOMPARE(timer.view().fileName(), QStringLiteral("TimerView.qml"));
        QCOMPARE(timer.title(), QStringLiteral("Timer"));
        QSignalSpy changed(&timer, &TimerProvider::changed);
        timer.start();
        QCOMPARE(timer.status(), QStringLiteral("ready"));
        QCOMPARE(timer.text(), QStringLiteral("00:03"));
        QCOMPARE(timer.progress(), 0.78);
        QVERIFY(!timer.done());
        // The next change is due in 200 ms; the clock has moved by then.
        now += 200;
        QTRY_COMPARE(timer.text(), QStringLiteral("00:02"));
        now += 2000;
        QTRY_VERIFY(timer.done());
        QCOMPARE(timer.text(), QStringLiteral("Done"));
        QCOMPARE(timer.progress(), 1.0);
        // Done: no more ticks.
        const qsizetype ticks = changed.size();
        QTest::qWait(1200);
        QCOMPARE(changed.size(), ticks);
    }

    void timerStopsTicking() {
        qint64 now = 0;
        ProviderContext context;
        context.clock = [&now] { return now; };
        Content content;
        content.title = QStringLiteral("Pasta");
        content.endsAt = 60;
        content.timerDuration = 60;
        TimerProvider timer(content, context);
        QCOMPARE(timer.title(), QStringLiteral("Pasta"));
        QSignalSpy changed(&timer, &TimerProvider::changed);
        timer.start();
        timer.stop();
        QTest::qWait(1200);
        QCOMPARE(changed.size(), 1);
    }

    void weather() {
        Content content;
        content.type = QStringLiteral("weather");
        content.weather = {QStringLiteral("partlycloudy"),
                           21.46,
                           QStringLiteral("°C"),
                           {{QStringLiteral("14:00"), QStringLiteral("rainy"), 19},
                            {QStringLiteral("15:00"), QStringLiteral("tornado"), -0.5}}};
        WeatherProvider provider(content);
        QCOMPARE(provider.view().fileName(), QStringLiteral("WeatherView.qml"));
        provider.start();
        provider.stop();
        QCOMPARE(provider.status(), QStringLiteral("ready"));
        QCOMPARE(provider.title(), QStringLiteral("Weather"));
        QCOMPARE(provider.icon(), QStringLiteral("weather-few-clouds"));
        QCOMPARE(provider.condition(), QStringLiteral("Partly cloudy"));
        QCOMPARE(provider.temperature(), QStringLiteral("21.5°C"));
        const QVariantList hours = provider.hours();
        QCOMPARE(hours.size(), 2);
        QCOMPARE(hours.at(0).toMap(),
                 (QVariantMap{{QStringLiteral("time"), QStringLiteral("14:00")},
                              {QStringLiteral("icon"), QStringLiteral("weather-showers-scattered")},
                              {QStringLiteral("condition"), QStringLiteral("Rain")},
                              {QStringLiteral("temperature"), QStringLiteral("19°C")}}));
        QCOMPARE(hours.at(1).toMap().value(QStringLiteral("icon")).toString(),
                 QStringLiteral("weather-none-available"));
        QCOMPARE(hours.at(1).toMap().value(QStringLiteral("temperature")).toString(),
                 QStringLiteral("-0.5°C"));
        content.title = QStringLiteral("Garden");
        QCOMPARE(WeatherProvider(content).title(), QStringLiteral("Garden"));
    }
};

QTEST_MAIN(CardProvidersTest)
#include "tst_cardproviders.moc"
