// The timer, weather and card providers with an injected clock and real timers; nothing leaves Glance.
#include "carddesk.h"
#include "cardspecs.h"
#include "providers/timerprovider.h"
#include "providers/weatherprovider.h"
#include "settingsstore.h"

#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

using namespace glance;
using namespace testing;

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

    void textCardReadyAtOnce() {
        const auto provider = cardProvider(cardSpec(cardJson(
            QStringLiteral("text"), textItems({QStringLiteral("One."), QStringLiteral("Two.")}),
            {{QStringLiteral("summary"), QStringLiteral("In short")}, {QStringLiteral("page_size"), 2}})));
        QCOMPARE(provider->status(), QStringLiteral("ready"));
        QCOMPARE(provider->errorText(), QString());
        QCOMPARE(provider->view().fileName(), QStringLiteral("CardTextView.qml"));
        QCOMPARE(provider->property("title").toString(), QStringLiteral("Tonight"));
        QCOMPARE(provider->property("summary").toString(), QStringLiteral("In short"));
        QCOMPARE(provider->property("spokenTitle").toString(), QStringLiteral("Tonight. In short"));
        QCOMPARE(column(*provider, QStringLiteral("label")),
                 (QStringList{QStringLiteral("One."), QStringLiteral("Two.")}));
        // One page: nothing to say about pages.
        QCOMPARE(provider->property("pageText").toString(), QString());
        QVERIFY(provider->autoHeight() > 0);
        provider->stop();
    }

    // Up to six rows and nothing else: the view of a sensor card, with all rows at once.
    void keyValueUpToSixUsesSensorView() {
        const auto view = [](int rows, const QJsonObject &extra = {}) {
            return cardProvider(cardSpec(cardJson(QStringLiteral("key_value"), readings(rows), extra)))
                ->view()
                .fileName();
        };
        QCOMPARE(view(1), QStringLiteral("SensorView.qml"));
        QCOMPARE(view(6), QStringLiteral("SensorView.qml"));
        // Also when it asks for smaller pages.
        QCOMPARE(view(6, {{QStringLiteral("page_size"), 2}}), QStringLiteral("SensorView.qml"));
        // More rows would not fit that view on a 720p screen.
        QCOMPARE(view(7), QStringLiteral("CardRowsView.qml"));
        QCOMPARE(view(8), QStringLiteral("CardRowsView.qml"));
        // That view has no place for a summary or for buttons.
        QCOMPARE(view(2, {{QStringLiteral("summary"), QStringLiteral("Upstairs")}}),
                 QStringLiteral("CardRowsView.qml"));
        QCOMPARE(view(2, {{QStringLiteral("expires"), 60},
                          {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("More"))}}}),
                 QStringLiteral("CardRowsView.qml"));

        const auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("key_value"), readings(6)), Presentation::Interactive));
        QCOMPARE(column(*provider, QStringLiteral("label")).size(), 6);
        const QVariantMap first = provider->property("items").toList().first().toMap();
        QCOMPARE(first.value(QStringLiteral("label")).toString(), QStringLiteral("Reading 1"));
        QCOMPARE(first.value(QStringLiteral("value")).toString(), QStringLiteral("1"));
        QCOMPARE(first.value(QStringLiteral("unit")).toString(), QStringLiteral("°C"));
        // As tall as the same sensor card.
        QCOMPARE(provider->autoHeight(), 96 + 6 * 56);
        // Nothing to turn to.
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(column(*provider, QStringLiteral("label")).size(), 6);
        // Wider, the rows are larger, and so is the card.
        ShowSpec wide = cardSpec(cardJson(QStringLiteral("key_value"), readings(6)));
        wide.width = 0.5;
        QVERIFY(cardProvider(wide)->autoHeight() > 1.6 * (96 + 6 * 56));
    }

    void keyValueSevenPages() {
        const auto provider = [](const QJsonObject &extra = {}) {
            return cardProvider(cardSpec(cardJson(QStringLiteral("key_value"), readings(7), extra),
                                         Presentation::Interactive));
        };
        const auto six = provider();
        QCOMPARE(column(*six, QStringLiteral("value")).size(), 6);
        QCOMPARE(six->property("pageText").toString(), QStringLiteral("1 / 2"));
        QVERIFY(six->handleKey(Qt::Key_Down));
        QCOMPARE(column(*six, QStringLiteral("value")), QStringList{QStringLiteral("7")});
        // All at once when it asks for that, in a taller card.
        const auto all = provider({{QStringLiteral("page_size"), 8}});
        QCOMPARE(column(*all, QStringLiteral("value")).size(), 7);
        QCOMPARE(all->property("pageText").toString(), QString());
        QVERIFY(all->autoHeight() > provider({{QStringLiteral("page_size"), 4}})->autoHeight());
    }

    void keyValueNinePages() {
        const auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("key_value"), readings(9)), Presentation::Interactive));
        QCOMPARE(provider->view().fileName(), QStringLiteral("CardRowsView.qml"));
        QCOMPARE(column(*provider, QStringLiteral("value")),
                 QStringLiteral("1 2 3 4 5 6").split(QLatin1Char(' ')));
        QCOMPARE(column(*provider, QStringLiteral("spoken")).first(), QStringLiteral("Reading 1: 1 °C"));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("1 / 2"));
        QCOMPARE(provider->property("spokenPage").toString(), QStringLiteral("Page 1 of 2"));
        const int height = provider->autoHeight();
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(column(*provider, QStringLiteral("value")), QStringLiteral("7 8 9").split(QLatin1Char(' ')));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("2 / 2"));
        // The card keeps its height while the pages turn.
        QCOMPARE(provider->autoHeight(), height);
        // The last page stays; back to the first.
        QVERIFY(provider->handleKey(Qt::Key_Right));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("2 / 2"));
        QVERIFY(provider->handleKey(Qt::Key_Up));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("1 / 2"));
    }

    void passiveShowsFirstPageAndTakesNoKeys() {
        const auto provider = cardProvider(cardSpec(cardJson(QStringLiteral("key_value"), readings(9))));
        for (const int key : {Qt::Key_Down, Qt::Key_Right, Qt::Key_Up, Qt::Key_Return, Qt::Key_Escape})
            QVERIFY(!provider->handleKey(key));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("1 / 2"));
        QCOMPARE(provider->property("focusIndex").toInt(), -1);
        // Expanded it takes the arrows, but not Back; in the corner again it is on its first page.
        provider->setPresentation(Presentation::Fullscreen);
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QVERIFY(!provider->handleKey(Qt::Key_Escape));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("2 / 2"));
        provider->setPresentation(Presentation::Passive);
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("1 / 2"));
        QVERIFY(!provider->handleKey(Qt::Key_Down));
    }

    void notReadyStatesUseErrorState_data() {
        QTest::addColumn<QString>("state");
        for (const char *state : {"empty", "offline", "error"})
            QTest::newRow(state) << QString::fromLatin1(state);
    }

    void notReadyStatesUseErrorState() {
        QFETCH(QString, state);
        const QString summary = QStringLiteral("Nothing to show");
        for (const QString &layout : {QStringLiteral("text"), QStringLiteral("key_value")}) {
            const auto card = [&](const QString &text) {
                return cardProvider(
                    cardSpec(cardJson(layout, {},
                                      {{QStringLiteral("state"), state}, {QStringLiteral("summary"), text}}),
                             Presentation::Interactive));
            };
            const auto provider = card(summary);
            QCOMPARE(provider->status(), QStringLiteral("error"));
            QCOMPARE(provider->errorText(), summary);
            // The title stays above it; the sentence is there once.
            QCOMPARE(provider->view().fileName(), QStringLiteral("CardTextView.qml"));
            QCOMPARE(provider->property("title").toString(), QStringLiteral("Tonight"));
            QCOMPARE(provider->property("summary").toString(), QString());
            QCOMPARE(provider->property("spokenTitle").toString(), QStringLiteral("Tonight. ") + summary);
            QVERIFY(provider->property("items").toList().isEmpty());
            QVERIFY(provider->handleKey(Qt::Key_Down));
            QVERIFY(card(QStringLiteral("word ").repeated(80))->autoHeight() > provider->autoHeight() + 300);
        }
    }

    void comparisonColumnsAndRows() {
        const QStringList films{QStringLiteral("Nosferatu"), QStringLiteral("Sunrise")};
        QJsonArray rows{compared(QStringLiteral("Year"), {QStringLiteral("1922"), QStringLiteral("1927")}),
                        compared(QStringLiteral("Colour"), {QString(), QStringLiteral("no")}),
                        compared(QStringLiteral("Seen"), {QString(), QString()})};
        const QJsonObject columns{{QStringLiteral("columns"), QJsonArray::fromStringList(films)},
                                  {QStringLiteral("page_size"), 2}};
        const auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("comparison"), rows, columns), Presentation::Interactive));
        QCOMPARE(provider->view().fileName(), QStringLiteral("CardTableView.qml"));
        QCOMPARE(provider->status(), QStringLiteral("ready"));
        QCOMPARE(provider->property("columns").toStringList(), films);
        QCOMPARE(column(*provider, QStringLiteral("label")),
                 (QStringList{QStringLiteral("Year"), QStringLiteral("Colour")}));
        const QVariantMap first = provider->property("items").toList().first().toMap();
        QCOMPARE(first.value(QStringLiteral("values")).toStringList(),
                 (QStringList{QStringLiteral("1922"), QStringLiteral("1927")}));
        QCOMPARE(column(*provider, QStringLiteral("spoken")),
                 (QStringList{QStringLiteral("Year: Nosferatu 1922, Sunrise 1927"),
                              QStringLiteral("Colour: Sunrise no")}));
        QCOMPARE(provider->property("pageText").toString(), QStringLiteral("1 / 2"));
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(column(*provider, QStringLiteral("spoken")), QStringList{QStringLiteral("Seen")});
        // The heads stay.
        QCOMPARE(provider->property("columns").toStringList(), films);
        // The columns fill the card.
        const QVariantMap metrics = provider->property("metrics").toMap();
        const auto metric = [&metrics](const char *key) {
            return metrics.value(QLatin1String(key)).toDouble();
        };
        // The labels are short, so the values have the room.
        QVERIFY(metric("labelWidth") < metric("cellWidth"));
        QCOMPARE(metric("cellText"), metric("smallText"));
        const double all = metric("labelWidth") + 2 * (metric("cellWidth") + metric("cellGap")) +
                           2 * (metric("margin") + metric("rowInsetX"));
        QVERIFY2(qAbs(all - 538) < 4, qPrintable(QString::number(all)));
    }

    // With many columns the text is somewhat smaller, so that no word is broken; there is an end to it.
    void comparisonKeepsWordsWhole() {
        const auto metrics = [](const QString &head) {
            const QStringList heads{head, QStringLiteral("Sunrise"), QStringLiteral("Faust"),
                                    QStringLiteral("Wings")};
            const QJsonArray rows{compared(QStringLiteral("Year"), QStringList(4, QStringLiteral("1922")))};
            return cardProvider(
                       cardSpec(cardJson(QStringLiteral("comparison"), rows,
                                         {{QStringLiteral("columns"), QJsonArray::fromStringList(heads)}}),
                                Presentation::Interactive))
                ->property("metrics")
                .toMap();
        };
        const auto size = [](const QVariantMap &map, const char *key) {
            return map.value(QLatin1String(key)).toDouble();
        };
        const QVariantMap film = metrics(QStringLiteral("Nosferatu"));
        QVERIFY(size(film, "cellText") < size(film, "smallText"));
        QFont font;
        font.setPixelSize(static_cast<int>(size(film, "cellText")));
        QVERIFY(QFontMetricsF(font).horizontalAdvance(QStringLiteral("Nosferatu")) <=
                size(film, "cellWidth"));
        const QVariantMap endless = metrics(QString(60, QLatin1Char('m')));
        QCOMPARE(size(endless, "cellText"), std::floor(0.75 * size(endless, "smallText")));
    }

    // In the corner, where there is the least room: a name that fits only beside labels no wider than they
    // are drawn, and one that fits nowhere.
    void comparisonInTheCorner() {
        const auto metrics = [](const QString &head, const QString &value) {
            const QStringList heads{head, QStringLiteral("Sunrise"), QStringLiteral("Faust"),
                                    QStringLiteral("Wings")};
            const QJsonArray rows{compared(QStringLiteral("Length"), QStringList(4, value))};
            return cardProvider(
                       cardSpec(cardJson(QStringLiteral("comparison"), rows,
                                         {{QStringLiteral("columns"), QJsonArray::fromStringList(heads)}})))
                ->property("metrics")
                .toMap();
        };
        const QString name = QStringLiteral("Nosferatu");
        const QVariantMap film = metrics(name, QStringLiteral("War and love"));
        const int text = film.value(QStringLiteral("cellText")).toInt();
        const double cell = film.value(QStringLiteral("cellWidth")).toDouble();
        QVERIFY(film.value(QStringLiteral("labelWidth")).toDouble() <=
                std::ceil(advance(QStringLiteral("Length"), text)) + 1);
        const QStringList heads = film.value(QStringLiteral("heads")).toStringList();
        QCOMPARE(heads.size(), 4);
        // Whether it fits depends on the font.
        if (std::ceil(advance(name, text)) < cell)
            QCOMPARE(heads.first(), name);
        QVERIFY(keepsWords(heads.first(), name, text, cell));
        QCOMPARE(heads.mid(1),
                 (QStringList{QStringLiteral("Sunrise"), QStringLiteral("Faust"), QStringLiteral("Wings")}));
        const QStringList row = film.value(QStringLiteral("cells")).toList().value(0).toStringList();
        QCOMPARE(row.size(), 5);
        QCOMPARE(row.first(), QStringLiteral("Length"));
        QVERIFY(row.last().contains(QLatin1Char('\n')));
        QVERIFY(keepsWords(row.last(), QStringLiteral("War and love"), text, cell));

        const QString endless(60, QLatin1Char('m'));
        const QVariantMap cut = metrics(endless, QStringLiteral("no"));
        const QString shown = cut.value(QStringLiteral("heads")).toStringList().value(0);
        QVERIFY(shown.size() > 2 && shown.endsWith(QChar(0x2026)));
        QVERIFY(keepsWords(shown, endless, cut.value(QStringLiteral("cellText")).toInt(),
                           cut.value(QStringLiteral("cellWidth")).toDouble()));
        QVERIFY(advance(shown, cut.value(QStringLiteral("cellText")).toInt()) <=
                cut.value(QStringLiteral("cellWidth")).toDouble() + 1);
    }

    // Texts of several words that are cut end with a whole one, and so does a cut label.
    void crowdedComparisonEndsWithWholeWords() {
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(4).left(64);
        QJsonArray rows;
        for (int i = 0; i < 8; ++i)
            rows.append(compared(words, QStringList(4, words)));
        for (const Presentation presentation : {Presentation::Passive, Presentation::Fullscreen}) {
            const auto provider = cardProvider(cardSpec(
                cardJson(QStringLiteral("comparison"), rows,
                         {{QStringLiteral("page_size"), 8},
                          {QStringLiteral("columns"), QJsonArray::fromStringList(QStringList(4, words))}}),
                presentation));
            const QVariantMap metrics = provider->property("metrics").toMap();
            QStringList all = metrics.value(QStringLiteral("heads")).toStringList();
            const QVariantList cells = metrics.value(QStringLiteral("cells")).toList();
            QCOMPARE(cells.size(), 8);
            const int text = metrics.value(QStringLiteral("cellText")).toInt();
            const double cell = metrics.value(QStringLiteral("cellWidth")).toDouble();
            for (const QVariant &row : cells)
                all += row.toStringList();
            QCOMPARE(all.size(), 4 + 8 * 5);
            for (const QString &shown : std::as_const(all)) {
                QVERIFY2(keepsWords(shown, words, text, cell), qPrintable(shown));
                QVERIFY2(shown.startsWith(QStringLiteral("lorem")), qPrintable(shown));
                QVERIFY(shown.count(QLatin1Char('\n')) < metrics.value(QStringLiteral("rowLines")).toInt());
            }
            // The rows themselves, and what is said about them, have all of it.
            QVERIFY(column(*provider, QStringLiteral("spoken")).first().contains(words));
        }
    }

    // A text of a comparison is not cut inside a word that has room, nor after a hyphen.
    void wordsAreCutOnlyWithoutRoom() {
        const QString love = QStringLiteral("War and love");
        QVERIFY(keepsWords(QStringLiteral("War\u2026"), love, 20, 1000));
        QVERIFY(!keepsWords(QStringLiteral("Wa\u2026"), love, 20, 1000));
        QVERIFY(keepsWords(QStringLiteral("Wa\u2026"), love, 20, 10));
        QVERIFY(!keepsWords(QStringLiteral("War a\u2026"), love, 20, 10));
        QVERIFY(!keepsWords(QStringLiteral("Nosfer\u2026"), QStringLiteral("Nosferatu"), 20, 1000));

        const QString genre = QStringLiteral("Sci-fi co-production ").repeated(3).trimmed();
        QJsonArray rows;
        for (int i = 0; i < 8; ++i)
            rows.append(compared(QStringLiteral("Genre"), QStringList(4, genre)));
        for (const double width : {0.28, 0.4, 0.45, 0.5, 0.6, 0.7}) {
            ShowSpec spec = cardSpec(
                cardJson(QStringLiteral("comparison"), rows,
                         {{QStringLiteral("page_size"), 8},
                          {QStringLiteral("columns"), QJsonArray::fromStringList(QStringList(4, genre))}}));
            spec.width = width;
            spec.aspect = QStringLiteral("16:9");
            const QVariantMap metrics = cardProvider(spec)->property("metrics").toMap();
            const QString shown = metrics.value(QStringLiteral("heads")).toStringList().value(0);
            QVERIFY(shown.endsWith(QChar(0x2026)));
            QVERIFY2(keepsWords(shown, genre, metrics.value(QStringLiteral("cellText")).toInt(),
                                metrics.value(QStringLiteral("cellWidth")).toDouble()),
                     qPrintable(shown));
        }
    }

    // The whole unit stays: a number is written in the longest form that fits with it. Only without room
    // for the shortest form and the unit is there an ellipsis in the place of all of the unit.
    void chartKeepsDigitsAndUnit_data() {
        QTest::addColumn<double>("scale");
        for (const double scale : {0.8, 1.0, 1.5})
            QTest::addRow("text %g", scale) << scale;
    }

    void chartKeepsDigitsAndUnit() {
        QFETCH(double, scale);
        QTemporaryDir dir;
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(R"({"text_scale": )") + QByteArray::number(scale) + '}');
        file.close();
        const SettingsStore settings(dir.path());
        ProviderContext context;
        context.settings = &settings;
        const QList<double> numbers{-123456789012.345, 1234567.5, -1e308, -1.2345e-7, -999.126, 12};
        QList<QPair<QString, double>> rows;
        for (const double number : numbers)
            rows.append({QStringLiteral("A rather long label"), number});
        const QString dots = QStringLiteral(" \u2026");
        for (const QString &unit :
             {QString(), QStringLiteral("kWh"), QStringLiteral("MWh"), QString(16, QLatin1Char('m'))}) {
            QJsonObject extra;
            if (!unit.isEmpty())
                extra.insert(QStringLiteral("unit"), unit);
            const QString after = unit.isEmpty() ? QString() : QLatin1Char(' ') + unit;
            for (const Presentation presentation :
                 {Presentation::Passive, Presentation::Interactive, Presentation::Fullscreen}) {
                const auto provider = cardProvider(
                    cardSpec(cardJson(QStringLiteral("chart"), bars(rows), extra), presentation), context);
                const QVariantMap metrics = provider->property("metrics").toMap();
                const QVariantList cells = metrics.value(QStringLiteral("cells")).toList();
                QCOMPARE(cells.size(), numbers.size());
                const int text = metrics.value(QStringLiteral("text")).toInt();
                const double room = metrics.value(QStringLiteral("cellWidth")).toDouble();
                for (qsizetype i = 0; i < cells.size(); ++i) {
                    const QString shown = cells.at(i).toStringList().value(0);
                    const QStringList forms = chartForms(numbers.at(i));
                    QVERIFY2(advance(shown, text, true) <= room, qPrintable(shown));
                    // What it is, and the first that fits, but for the pixels that are kept free.
                    QString expected;
                    for (const QString &end : {after, dots}) {
                        for (const QString &form : forms) {
                            if (expected.isEmpty() && std::ceil(advance(form + end, text, true)) + 1 <= room)
                                expected = form + end;
                        }
                    }
                    QCOMPARE(shown, expected);
                    // An ordinary unit is always there at the usual size of the text, after three digits.
                    if (unit.size() == 3 && scale <= 1)
                        QVERIFY2(shown.endsWith(after) &&
                                     chartForms(numbers.at(i), 4, 3).contains(shown.chopped(after.size())),
                                 qPrintable(shown));
                }
                // The least length of a bar: two margins of a card.
                QVERIFY(metrics.value(QStringLiteral("barWidth")).toInt() >=
                        static_cast<int>(2 * 28 * metrics.value(QStringLiteral("unit")).toDouble()));
                // Said in full.
                QVERIFY(column(*provider, QStringLiteral("spoken"))
                            .first()
                            .contains(QStringLiteral(": -123456789012.345")));
            }
        }
    }

    // A bar gives up length before its number goes below three digits, and all bars of a chart do so
    // together; only at their least length does the number get shorter, and then the unit goes.
    void chartBarsGiveWay() {
        const auto metrics = [](const QList<double> &numbers, const QString &label, const QString &unit) {
            QList<QPair<QString, double>> rows;
            for (const double number : numbers)
                rows.append({label, number});
            return cardProvider(
                       cardSpec(cardJson(QStringLiteral("chart"), bars(rows),
                                         {{QStringLiteral("unit"), unit}, {QStringLiteral("page_size"), 2}})))
                ->property("metrics")
                .toMap();
        };
        const auto size = [](const QVariantMap &map, const char *key) {
            return map.value(QLatin1String(key)).toDouble();
        };
        const auto shown = [](const QVariantMap &map, int row) {
            return map.value(QStringLiteral("cells")).toList().value(row).toStringList().value(0);
        };
        const double number = -123456789012.345;
        const QString grid = QStringLiteral("Grid");
        const QString unit = QStringLiteral("MWh");
        const QVariantMap usual = metrics({12.5, 7}, grid, unit);
        const QVariantMap large = metrics({number, 12.5}, grid, unit);
        const QStringList three = chartForms(number, 4, 3);
        QVERIFY2(shown(large, 0).endsWith(QStringLiteral(" MWh")) &&
                     three.contains(shown(large, 0).chopped(4)),
                 qPrintable(shown(large, 0)));
        QCOMPARE(shown(large, 1), QStringLiteral("12.5 MWh"));
        QVERIFY(size(large, "barWidth") < size(usual, "barWidth"));
        // No longer than that takes: one form more does not fit.
        QCOMPARE(shown(large, 0), three.last() + QStringLiteral(" MWh"));
        // The same on a page where every number is short.
        const QVariantMap other = metrics({12.5, 7, number}, grid, unit);
        QCOMPARE(shown(other, 0), QStringLiteral("12.5 MWh"));
        QCOMPARE(size(other, "barWidth"), size(large, "barWidth"));
        // Units that get longer in steps smaller than a digit. Once the bars are as short as they get, the
        // number has as many digits as fit beside them, and in the end the unit goes.
        const QStringList forms = chartForms(number);
        const QString label(32, QLatin1Char('m'));
        bool two = false;
        bool below = false;
        bool without = false;
        for (int length = 2; length <= 31; ++length) {
            QString after(length / 2, QLatin1Char('n'));
            if (length % 2 == 1)
                after += QLatin1Char('i');
            const QVariantMap map = metrics({number, 12.5}, label, after);
            const QString text = shown(map, 0);
            const QString digits = text.section(QLatin1Char(' '), 0, 0);
            const double shortest = std::floor(2 * 28 * size(map, "unit"));
            QVERIFY(size(map, "barWidth") >= shortest);
            QVERIFY(forms.contains(digits));
            const bool whole = text == digits + QLatin1Char(' ') + after;
            QVERIFY2(whole || text == digits + QStringLiteral(" \u2026"), qPrintable(text));
            // In this order as the unit gets longer.
            QVERIFY2(!whole || !without, qPrintable(text));
            QVERIFY2(!whole || !below || !three.contains(digits), qPrintable(text));
            if (whole && !three.contains(digits)) {
                // One digit more has no room even beside the shortest bar.
                const QString more = forms.at(forms.indexOf(digits) - 1) + QLatin1Char(' ') + after;
                const double room = size(map, "cellWidth") + size(map, "barWidth") - shortest;
                QVERIFY2(std::ceil(advance(more, size(map, "text"), true)) + 1 > room,
                         qPrintable(text + QStringLiteral(" though there is room for ") + more));
                two = two || digits == QLatin1String("-1.2e+11");
                below = true;
            }
            without = without || !whole;
        }
        QVERIFY(two);
        QVERIFY(below && without);
    }

    // Different numbers do not look the same when more digits tell them apart and have room.
    void chartTellsNumbersApart() {
        const auto shown = [](const QList<double> &numbers, Presentation presentation, QVariantMap *metrics) {
            QList<QPair<QString, double>> rows;
            for (const double number : numbers)
                rows.append({QStringLiteral("Row"), number});
            *metrics = cardProvider(cardSpec(cardJson(QStringLiteral("chart"), bars(rows)), presentation))
                           ->property("metrics")
                           .toMap();
            QStringList texts;
            const QVariantList cells = metrics->value(QStringLiteral("cells")).toList();
            for (const QVariant &cell : cells)
                texts.append(cell.toStringList().value(0));
            return texts;
        };
        QVariantMap metrics;
        QCOMPARE(shown({1.23461e15, 1.23493e15}, Presentation::Fullscreen, &metrics),
                 (QStringList{QStringLiteral("1.2346e+15"), QStringLiteral("1.2349e+15")}));
        QCOMPARE(shown({1.23461e15, 1.23461e15}, Presentation::Fullscreen, &metrics),
                 QStringList(2, QStringLiteral("1.235e+15")));
        // Nothing tells these apart in any form; they stay as short as they were.
        QCOMPARE(shown({0.12341, 0.12342}, Presentation::Fullscreen, &metrics),
                 QStringList(2, QStringLiteral("0.123")));
        // In the corner, where the digits have to go; whether one more fits depends on the font.
        const QStringList corner = shown({123461234567, 123493456789}, Presentation::Passive, &metrics);
        const double more =
            advance(QStringLiteral("1.2346e+11"), metrics.value(QStringLiteral("text")).toInt(), true);
        if (std::ceil(more) + 1 <= metrics.value(QStringLiteral("cellWidth")).toDouble())
            QVERIFY2(corner.first() != corner.last(), qPrintable(corner.first()));
    }

    // A screen reader says every digit the card gave, whatever there is room to show.
    void chartIsSpokenInFull() {
        const auto provider =
            cardProvider(cardSpec(cardJson(QStringLiteral("chart"),
                                           bars({{QStringLiteral("a"), 1.23461e15},
                                                 {QStringLiteral("b"), 1.23493e15},
                                                 {QStringLiteral("c"), 0.0012345},
                                                 {QStringLiteral("d"), -1.0004}}),
                                           {{QStringLiteral("unit"), QStringLiteral("a long unit")}})));
        QCOMPARE(column(*provider, QStringLiteral("spoken")),
                 (QStringList{QStringLiteral("a: 1.23461e+15 a long unit"),
                              QStringLiteral("b: 1.23493e+15 a long unit"),
                              QStringLiteral("c: 0.0012345 a long unit"),
                              QStringLiteral("d: -1.0004 a long unit")}));
        // What is shown is not longer for that.
        QCOMPARE(column(*provider, QStringLiteral("value")),
                 (QStringList{QStringLiteral("1.235e+15"), QStringLiteral("1.235e+15"),
                              QStringLiteral("0.001"), QStringLiteral("-1")}));
    }

    void chartBarsScaleToTheLargestMagnitude() {
        const auto provider = cardProvider(cardSpec(
            cardJson(QStringLiteral("chart"),
                     bars({{QStringLiteral("Mon"), 3},
                           {QStringLiteral("Tue"), -12},
                           {QStringLiteral("Wed"), 0},
                           {QStringLiteral("Thu"), 6.125},
                           {QStringLiteral("Fri"), 0.1 + 0.2}}),
                     {{QStringLiteral("unit"), QStringLiteral("kWh")}, {QStringLiteral("page_size"), 4}}),
            Presentation::Interactive));
        QCOMPARE(provider->view().fileName(), QStringLiteral("CardChartView.qml"));
        const auto fractions = [&] {
            QList<double> all;
            const QVariantList rows = provider->property("items").toList();
            for (const QVariant &row : rows)
                all.append(row.toMap().value(QStringLiteral("fraction")).toDouble());
            return all;
        };
        QCOMPARE(fractions(), (QList<double>{0.25, 1, 0, 6.125 / 12}));
        QCOMPARE(column(*provider, QStringLiteral("value")),
                 QStringLiteral("3 -12 0 6.125").split(QLatin1Char(' ')));
        QCOMPARE(column(*provider, QStringLiteral("negative")),
                 QStringLiteral("false true false false").split(QLatin1Char(' ')));
        QCOMPARE(column(*provider, QStringLiteral("spoken")).at(1), QStringLiteral("Tue: -12 kWh"));
        // In terms of the largest on the whole card, also on a page without it.
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(column(*provider, QStringLiteral("value")), QStringList{QStringLiteral("0.3")});
        QCOMPARE(fractions(), QList<double>{(0.1 + 0.2) / 12});
        // The largest numbers a card may have do not overflow.
        const auto huge = cardProvider(cardSpec(cardJson(
            QStringLiteral("chart"), bars({{QStringLiteral("a"), 1e308}, {QStringLiteral("b"), -1e308}}))));
        const QVariantMap last = huge->property("items").toList().last().toMap();
        QCOMPARE(last.value(QStringLiteral("fraction")).toDouble(), 1.0);
        QCOMPARE(last.value(QStringLiteral("value")).toString(), QStringLiteral("-1e+308"));
    }

    void chartAllZeroDrawsNoBar() {
        const auto provider = cardProvider(cardSpec(cardJson(
            QStringLiteral("chart"), bars({{QStringLiteral("a"), 0}, {QStringLiteral("b"), -0.0}}))));
        QCOMPARE(column(*provider, QStringLiteral("fraction")),
                 (QStringList{QStringLiteral("0"), QStringLiteral("0")}));
        QCOMPARE(column(*provider, QStringLiteral("value")),
                 (QStringList{QStringLiteral("0"), QStringLiteral("0")}));
        QCOMPARE(column(*provider, QStringLiteral("negative")).last(), QStringLiteral("false"));
    }

    // What does not fit on the screen gets smaller first, then shorter; a card as tall as it wants
    // shows everything.
    void longTextFitsTheCard() {
        const QString paragraph = QStringLiteral("lorem ipsum ").repeated(50).trimmed();
        const auto fit = [](const ShowSpec &spec, const QSize &screen) {
            const auto provider = cardProvider(spec);
            provider->setScreen(screen, 0.05);
            return provider->property("metrics").toMap();
        };
        const auto lines = [](const QVariantMap &metrics) {
            return metrics.value(QStringLiteral("rowLines")).toInt();
        };
        const auto unit = [](const QVariantMap &metrics) {
            return metrics.value(QStringLiteral("unit")).toDouble();
        };
        const QSize screen(1920, 1080);
        const ShowSpec one = cardSpec(cardJson(QStringLiteral("text"), textItems({paragraph})));
        QVERIFY(lines(fit(one, screen)) > 10);
        QCOMPARE(unit(fit(one, screen)), 538 / 540.0);
        QCOMPARE(unit(fit(one, QSize(3840, 2160))), 1075 / 540.0);
        const ShowSpec many = cardSpec(cardJson(QStringLiteral("text"), textItems(QStringList(4, paragraph)),
                                                {{QStringLiteral("page_size"), 8}}));
        QVERIFY(lines(fit(many, screen)) >= 1);
        QVERIFY(lines(fit(many, screen)) < lines(fit(one, screen)));
        QCOMPARE(unit(fit(many, screen)), unit(fit(one, screen)));
        // A card with a fixed shape that is too low for one line of each.
        ShowSpec low = many;
        low.aspect = QStringLiteral("16:9");
        QCOMPARE(lines(fit(low, screen)), 1);
        ShowSpec lower =
            cardSpec(cardJson(QStringLiteral("key_value"), readings(16), {{QStringLiteral("page_size"), 8}}));
        lower.aspect = QStringLiteral("16:9");
        QVERIFY(unit(fit(lower, screen)) < unit(fit(one, screen)));
    }

    // Larger text needs more lines as well as higher ones; the presenter already multiplies the
    // height by the setting once.
    void textScaleMakesTheCardTaller() {
        QTemporaryDir dir;
        QFile file(dir.path() + QStringLiteral("/settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"text_scale": 1.4})");
        file.close();
        const SettingsStore settings(dir.path());
        QCOMPARE(settings.settings().textScale, 1.4);
        ProviderContext context;
        context.settings = &settings;
        const ShowSpec spec = cardSpec(cardJson(
            QStringLiteral("text"), textItems({QStringLiteral("lorem ipsum ").repeated(30).trimmed()})));
        QVERIFY(cardProvider(spec, context)->autoHeight() > cardProvider(spec)->autoHeight());
    }

    // Even rows, the same on every page, and a picture only where one is named.
    void gridOfPosters() {
        const auto grid = [](const QJsonArray &items, const QJsonObject &extra = {}) {
            QJsonObject more{{QStringLiteral("expires"), 60}};
            for (auto it = extra.begin(); it != extra.end(); ++it)
                more.insert(it.key(), it.value());
            return cardProvider(cardSpec(cardJson(QStringLiteral("poster_grid"), items, more),
                                         Presentation::Interactive, {QStringLiteral("http://127.0.0.1:80")}));
        };
        const auto metric = [](const ContentProvider &provider, const char *key) {
            return provider.property("metrics").toMap().value(QLatin1String(key)).toInt();
        };
        const auto text = grid(films(6));
        QCOMPARE(text->view().fileName(), QStringLiteral("CardGridView.qml"));
        QCOMPARE(text->status(), QStringLiteral("ready"));
        QCOMPARE(metric(*text, "tileColumns"), 3);
        QCOMPARE(metric(*text, "pictureHeight"), 0);
        QCOMPARE(column(*text, QStringLiteral("spoken")).first(), QStringLiteral("Film 1, 1921"));
        QCOMPARE(text->property("pictures").toStringList(), QStringList(6));
        // Four are two and two, not three and one.
        QCOMPARE(metric(*grid(films(4)), "tileColumns"), 2);
        const auto pictures = grid(posters(8, QStringLiteral("http://127.0.0.1")));
        QVERIFY(metric(*pictures, "pictureHeight") > 100);
        QVERIFY(pictures->autoHeight() > text->autoHeight() + 200);
        const int tile = metric(*pictures, "tileHeight");
        for (int i = 0; i < 6; ++i)
            QVERIFY(pictures->handleKey(Qt::Key_Down));
        QCOMPARE(pictures->property("pageText").toString(), QStringLiteral("2 / 2"));
        QCOMPARE(column(*pictures, QStringLiteral("label")).size(), 2);
        QCOMPARE(metric(*pictures, "tileHeight"), tile);
        // On the whole screen one row has the largest pictures.
        pictures->setPresentation(Presentation::Fullscreen);
        QCOMPARE(metric(*pictures, "tileColumns"), 6);
        QVERIFY(metric(*pictures, "pictureHeight") > 200);
        // Hardly any room: everything gets smaller.
        ShowSpec low =
            cardSpec(cardJson(QStringLiteral("poster_grid"), films(12),
                              {{QStringLiteral("expires"), 60}, {QStringLiteral("page_size"), 8}}));
        const double unit =
            cardProvider(low)->property("metrics").toMap().value(QStringLiteral("unit")).toDouble();
        low.aspect = QStringLiteral("16:9");
        QVERIFY(cardProvider(low)->property("metrics").toMap().value(QStringLiteral("unit")).toDouble() <
                unit);
    }

    void actionsAreFocusableAfterItems() {
        const auto desk = std::make_shared<CardDesk>();
        QStringList chosen;
        desk->select = [&chosen](const QString &ref, const std::function<void()> &failed) {
            chosen.append(ref.left(2));
            failed();
        };
        ProviderContext context;
        context.cards = desk;
        QJsonArray items = films(3);
        items[1] = QJsonObject{{QStringLiteral("label"), QStringLiteral("Not available")}};
        const ShowSpec spec = cardSpec(
            cardJson(QStringLiteral("poster_grid"), items,
                     {{QStringLiteral("expires"), 60},
                      {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("More"), 'x'),
                                                             cardAction(QStringLiteral("None"), 'y')}}}),
            Presentation::Interactive);
        const auto provider = cardProvider(spec, context);
        for (const int key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Select, Qt::Key_Return}) {
            QVERIFY(provider->handleKey(key));
            QVERIFY(provider->handleKey(Qt::Key_Down));
        }
        QCOMPARE(chosen, QStringLiteral("BB DD xx yy").split(QLatin1Char(' ')));
        QCOMPARE(provider->property("focusIndex").toInt(), 3);
        QCOMPARE(provider->property("footerText").toString(),
                 QStringLiteral("Home Assistant did not answer"));
        // In the corner nothing can be chosen, and nothing is said about it.
        provider->setPresentation(Presentation::Passive);
        QCOMPARE(provider->property("footerText").toString(), QString());
        QVERIFY(!provider->handleKey(Qt::Key_Return));
        QCOMPARE(chosen.size(), 4);
        // Nothing to choose: OK is not the card's.
        const auto steps =
            cardProvider(cardSpec(cardJson(QStringLiteral("steps"), textItems({QStringLiteral("Boil")})),
                                  Presentation::Interactive),
                         context);
        QVERIFY(!steps->handleKey(Qt::Key_Return));
        QCOMPARE(chosen.size(), 4);
    }

    void answerForACardThatIsGone() {
        ProviderContext context;
        context.cards = std::make_shared<CardDesk>();
        std::function<void()> answer;
        context.cards->select = [&answer](const QString &, const std::function<void()> &failed) {
            answer = failed;
        };
        auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("list"), films(1), {{QStringLiteral("expires"), 60}}),
                     Presentation::Interactive),
            context);
        QVERIFY(provider->handleKey(Qt::Key_Return));
        QVERIFY(answer);
        provider.reset();
        answer();
    }

    // The rows with a reference, then the buttons; a row without one is passed over.
    void listFocusFollowsKeys() {
        QJsonArray items = films(3);
        items[1] = QJsonObject{{QStringLiteral("label"), QStringLiteral("Not available")}};
        const auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("list"), items,
                              {{QStringLiteral("expires"), 60},
                               {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("More"))}}}),
                     Presentation::Interactive));
        QCOMPARE(provider->status(), QStringLiteral("ready"));
        QCOMPARE(provider->view().fileName(), QStringLiteral("CardRowsView.qml"));
        QCOMPARE(column(*provider, QStringLiteral("target")),
                 QStringLiteral("0 -1 1").split(QLatin1Char(' ')));
        QCOMPARE(column(*provider, QStringLiteral("detail")).first(), QStringLiteral("1921"));
        QCOMPARE(column(*provider, QStringLiteral("spoken")).first(), QStringLiteral("Film 1, 1921"));
        QCOMPARE(column(*provider, QStringLiteral("number")).first(), QString());
        const QVariantMap more = provider->property("actions").toList().value(0).toMap();
        QCOMPARE(more.value(QStringLiteral("target")).toInt(), 2);
        // The rows stay as they are; only the focus moves.
        QSignalSpy pages(provider.get(), SIGNAL(pageChanged()));
        QVERIFY(pages.isValid());
        const auto focus = [&] { return provider->property("focusIndex").toInt(); };
        QCOMPARE(focus(), 0);
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(focus(), 1);
        QVERIFY(provider->handleKey(Qt::Key_Right));
        QCOMPARE(focus(), 2);
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(focus(), 2);
        QVERIFY(provider->handleKey(Qt::Key_Up));
        QVERIFY(provider->handleKey(Qt::Key_Left));
        QCOMPARE(focus(), 0);
        QCOMPARE(pages.size(), 0);
        // Bigger on the whole screen, the focus stays; in the corner there is none.
        QVERIFY(provider->handleKey(Qt::Key_Down));
        provider->setPresentation(Presentation::Fullscreen);
        QCOMPARE(focus(), 1);
        provider->setPresentation(Presentation::Passive);
        QCOMPARE(focus(), -1);
    }

    void pageTurnsAtTheEdgeAndStopsAtTheEnds() {
        const auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("list"), films(5),
                              {{QStringLiteral("expires"), 60}, {QStringLiteral("page_size"), 2}}),
                     Presentation::Interactive));
        const auto where = [&] {
            return provider->property("pageText").toString() + QLatin1Char(' ') +
                   column(*provider, QStringLiteral("label")).value(provider->property("focusIndex").toInt());
        };
        QCOMPARE(where(), QStringLiteral("1 / 3 Film 1"));
        QVERIFY(provider->handleKey(Qt::Key_Up));
        QCOMPARE(where(), QStringLiteral("1 / 3 Film 1"));
        QStringList way;
        for (int i = 0; i < 5; ++i) {
            QVERIFY(provider->handleKey(Qt::Key_Down));
            way.append(where());
        }
        QCOMPARE(way, (QStringList{QStringLiteral("1 / 3 Film 2"), QStringLiteral("2 / 3 Film 3"),
                                   QStringLiteral("2 / 3 Film 4"), QStringLiteral("3 / 3 Film 5"),
                                   QStringLiteral("3 / 3 Film 5")}));
        // Backwards onto the last row of the page before.
        QVERIFY(provider->handleKey(Qt::Key_Left));
        QCOMPARE(where(), QStringLiteral("2 / 3 Film 4"));
    }

    // By their place on the card, not on the page.
    void stepsShowTheirNumber() {
        QJsonArray steps =
            textItems({QStringLiteral("Boil water"), QStringLiteral("Add pasta"), QStringLiteral("Drain")});
        steps[1] = QJsonObject{{QStringLiteral("text"), QStringLiteral("Add pasta")},
                               {QStringLiteral("detail"), QStringLiteral("9 minutes")}};
        const auto provider = cardProvider(
            cardSpec(cardJson(QStringLiteral("steps"), steps, {{QStringLiteral("page_size"), 2}}),
                     Presentation::Interactive));
        QCOMPARE(provider->view().fileName(), QStringLiteral("CardRowsView.qml"));
        QCOMPARE(column(*provider, QStringLiteral("number")), QStringLiteral("1 2").split(QLatin1Char(' ')));
        QCOMPARE(column(*provider, QStringLiteral("spoken")),
                 (QStringList{QStringLiteral("1. Boil water"), QStringLiteral("2. Add pasta, 9 minutes")}));
        QCOMPARE(provider->property("focusIndex").toInt(), -1);
        QVERIFY(provider->handleKey(Qt::Key_Down));
        QCOMPARE(column(*provider, QStringLiteral("number")), QStringList{QStringLiteral("3")});
        QCOMPARE(provider->property("focusIndex").toInt(), -1);
    }
};

QTEST_MAIN(CardProvidersTest)
#include "tst_cardproviders.moc"
