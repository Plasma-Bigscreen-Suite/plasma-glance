#include "cards.h"

#include <QTest>

using namespace glance;

class CardsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void clock_data() {
        QTest::addColumn<qint64>("seconds");
        QTest::addColumn<QString>("text");
        QTest::newRow("zero") << qint64(0) << QStringLiteral("00:00");
        QTest::newRow("negative") << qint64(-5) << QStringLiteral("00:00");
        QTest::newRow("seconds") << qint64(9) << QStringLiteral("00:09");
        QTest::newRow("minutes") << qint64(5 * 60 + 7) << QStringLiteral("05:07");
        QTest::newRow("just under an hour") << qint64(3599) << QStringLiteral("59:59");
        QTest::newRow("an hour") << qint64(3600) << QStringLiteral("1:00:00");
        QTest::newRow("a day") << qint64(86400) << QStringLiteral("24:00:00");
    }

    void clock() {
        QFETCH(qint64, seconds);
        QFETCH(QString, text);
        QCOMPARE(clockText(seconds), text);
    }

    // A five-minute timer ending at 1000 s, read with an injected clock.
    void countdown() {
        const double endsAt = 1000;
        TimerFace face = timerFace(endsAt, 300, 700'000);
        QCOMPARE(face.text, QStringLiteral("05:00"));
        QCOMPARE(face.progress, 0.0);
        QVERIFY(!face.done);
        QCOMPARE(face.msToNextChange, 1000);
        // Half a second later the display still says 05:00 and changes in half a second.
        face = timerFace(endsAt, 300, 700'500);
        QCOMPARE(face.text, QStringLiteral("05:00"));
        QCOMPARE(face.msToNextChange, 500);
        face = timerFace(endsAt, 300, 850'000);
        QCOMPARE(face.text, QStringLiteral("02:30"));
        QCOMPARE(face.progress, 0.5);
        face = timerFace(endsAt, 300, 999'001);
        QCOMPARE(face.text, QStringLiteral("00:01"));
        QCOMPARE(face.msToNextChange, 999);
        // At and after ends_at: Done, full, nothing more to wait for.
        const TimerFace done{QStringLiteral("Done"), 1.0, true, -1};
        QCOMPARE(timerFace(endsAt, 300, 1'000'000), done);
        QCOMPARE(timerFace(endsAt, 300, 5'000'000), done);
        // Fractions of a second in ends_at count.
        QCOMPARE(timerFace(1000.5, 300, 1'000'000).text, QStringLiteral("00:01"));
    }

    void countdownBeyondAnHourAndBeforeTheStart() {
        const TimerFace face = timerFace(10'000, 7200, 10'000'000 - 5'400'000);
        QCOMPARE(face.text, QStringLiteral("1:30:00"));
        QCOMPARE(face.progress, 0.25);
        // Opened before its start (ends_at further away than duration): no progress yet.
        QCOMPARE(timerFace(10'000, 60, 0).progress, 0.0);
    }

    void weatherIcons_data() {
        QTest::addColumn<QString>("condition");
        QTest::addColumn<QString>("icon");
        QTest::addColumn<QString>("label");
        QTest::newRow("clear-night") << "clear-night" << "weather-clear-night" << "Clear";
        QTest::newRow("cloudy") << "cloudy" << "weather-overcast" << "Cloudy";
        QTest::newRow("fog") << "fog" << "weather-fog" << "Fog";
        QTest::newRow("hail") << "hail" << "weather-hail" << "Hail";
        QTest::newRow("lightning") << "lightning" << "weather-storm" << "Thunderstorm";
        QTest::newRow("lightning-rainy") << "lightning-rainy" << "weather-showers-scattered-storm"
                                         << "Thunderstorm and rain";
        QTest::newRow("partlycloudy") << "partlycloudy" << "weather-few-clouds" << "Partly cloudy";
        QTest::newRow("pouring") << "pouring" << "weather-showers" << "Pouring rain";
        QTest::newRow("rainy") << "rainy" << "weather-showers-scattered" << "Rain";
        QTest::newRow("snowy") << "snowy" << "weather-snow" << "Snow";
        QTest::newRow("snowy-rainy") << "snowy-rainy" << "weather-snow-rain" << "Sleet";
        QTest::newRow("sunny") << "sunny" << "weather-clear" << "Sunny";
        QTest::newRow("windy") << "windy" << "weather-clear-wind" << "Windy";
        QTest::newRow("windy-variant") << "windy-variant" << "weather-few-clouds-wind" << "Windy and cloudy";
        QTest::newRow("exceptional") << "exceptional" << "weather-severe-alert" << "Severe weather";
        QTest::newRow("unknown") << "light-drizzle" << "weather-none-available" << "Light drizzle";
        QTest::newRow("empty") << "" << "weather-none-available" << "";
    }

    void weatherIcons() {
        QFETCH(QString, condition);
        QFETCH(QString, icon);
        QFETCH(QString, label);
        QCOMPARE(weatherIcon(condition), icon);
        QCOMPARE(weatherLabel(condition), label);
    }

    void temperatures() {
        const QString celsius = QStringLiteral("°C");
        QCOMPARE(temperatureText(21.5, celsius), QStringLiteral("21.5°C"));
        QCOMPARE(temperatureText(21.04, celsius), QStringLiteral("21°C"));
        QCOMPARE(temperatureText(-3, celsius), QStringLiteral("-3°C"));
        QCOMPARE(temperatureText(-0.04, celsius), QStringLiteral("0°C"));
        QCOMPARE(temperatureText(70, QStringLiteral("F")), QStringLiteral("70 F"));
        QCOMPARE(temperatureText(1e300, QStringLiteral("K")).right(2), QStringLiteral(" K"));
    }

    void videoKeys() {
        for (const int key :
             {int(Qt::Key_Return), int(Qt::Key_Enter), int(Qt::Key_Select), int(Qt::Key_MediaTogglePlayPause),
              int(Qt::Key_MediaPlay), int(Qt::Key_MediaPause)})
            QCOMPARE(videoKey(key), VideoKey::TogglePause);
        QCOMPARE(videoKey(Qt::Key_Left), VideoKey::SeekBack);
        QCOMPARE(videoKey(Qt::Key_Right), VideoKey::SeekForward);
        QCOMPARE(videoKey(Qt::Key_Escape), VideoKey::None);
        QCOMPARE(videoKey(Qt::Key_Up), VideoKey::None);
    }

    void seeking() {
        QCOMPARE(seekTarget(30'000, 60'000, kVideoSeekMs), 40'000);
        QCOMPARE(seekTarget(30'000, 60'000, -kVideoSeekMs), 20'000);
        QCOMPARE(seekTarget(5'000, 60'000, -kVideoSeekMs), 0);
        QCOMPARE(seekTarget(55'000, 60'000, kVideoSeekMs), 60'000);
        // Unknown length (a live stream): only the start is a limit.
        QCOMPARE(seekTarget(55'000, 0, kVideoSeekMs), 65'000);
    }
};

QTEST_GUILESS_MAIN(CardsTest)
#include "tst_cards.moc"
