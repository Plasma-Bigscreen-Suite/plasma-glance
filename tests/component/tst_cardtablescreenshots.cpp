// The comparisons and charts Home Assistant composes, in the real overlay window: in the corner, in the
// middle and on the whole screen, at 1280x720, 1920x1080 and 3840x2160 (shots.h).
#include "shots.h"

#include <QJsonArray>

using namespace testing;

class CardTableScreenshotsTest : public Shots {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { prepare(); }

    void cardComparison_data() { screens(); }

    void cardComparison() {
        QFETCH(QSize, screen);
        const auto table = [](const QStringList &films, const QList<QStringList> &rows,
                              const QJsonObject &extra = {}) {
            QJsonArray items;
            for (const QStringList &row : rows)
                items.append(compared(row.first(), row.mid(1, films.size())));
            QJsonObject all{{QStringLiteral("title"), QStringLiteral("Which one?")},
                            {QStringLiteral("columns"), QJsonArray::fromStringList(films)}};
            for (auto it = extra.begin(); it != extra.end(); ++it)
                all.insert(it.key(), it.value());
            return cardJson(QStringLiteral("comparison"), items, all);
        };
        const QStringList films{QStringLiteral("Nosferatu"), QStringLiteral("Sunrise"),
                                QStringLiteral("Faust"), QStringLiteral("Wings")};
        const QList<QStringList> rows{
            {QStringLiteral("Year"), QStringLiteral("1922"), QStringLiteral("1927"), QStringLiteral("1926"),
             QStringLiteral("1927")},
            {QStringLiteral("Length"), QStringLiteral("94 min"), QStringLiteral("94 min"),
             QStringLiteral("107 min"), QStringLiteral("144 min")},
            {QStringLiteral("Genre"), QStringLiteral("Horror"), QStringLiteral("Drama"),
             QStringLiteral("Fantasy"), QStringLiteral("War and love")},
            {QStringLiteral("Seen"), QString(), QStringLiteral("Last May"), QString(),
             QStringLiteral("Twice")}};
        shootCard(QStringLiteral("comparison-2"), screen, table(films.first(2), rows));
        shootCard(QStringLiteral("comparison-4"), screen, table(films, rows));
        shootCard(QStringLiteral("comparison-pages"), screen,
                  table(films.first(3), rows + rows,
                        {{QStringLiteral("summary"), QStringLiteral("Silent films in the library")},
                         {QStringLiteral("expires"), 60},
                         {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Another"))}}}),
                  {}, false, 1);
    }

    void cardChart_data() { screens(); }

    void cardChart() {
        QFETCH(QSize, screen);
        const QJsonObject unit{{QStringLiteral("title"), QStringLiteral("Electricity this week")},
                               {QStringLiteral("unit"), QStringLiteral("kWh")}};
        const QStringList days = QStringLiteral("Mon Tue Wed Thu Fri Sat Sun").split(QLatin1Char(' '));
        const QList<double> used{8.4, 9.75, 7, 12.6, 0, -3.2, 0.02};
        QList<QPair<QString, double>> week, hours;
        for (qsizetype i = 0; i < days.size(); ++i)
            week.append({days.at(i), used.at(i)});
        for (int i = 0; i < 24; ++i)
            hours.append({QStringLiteral("%1:00").arg(i, 2, 10, QLatin1Char('0')), i * (24 - i) / 10.0});
        // Every bar is as long as its number says, from the start of its track.
        const auto measured = [&](QQuickItem *view) {
            const QList<QQuickItem *> shown = namedItems(view, QStringLiteral("bar"));
            QCOMPARE(shown.size(), days.size());
            const double full = shown.at(3)->width();
            QVERIFY(full > 30 && qAbs(full - shown.at(3)->parentItem()->width()) < 0.01);
            for (qsizetype i = 0; i < shown.size(); ++i) {
                QCOMPARE(shown.at(i)->isVisible(), used.at(i) != 0);
                QCOMPARE(shown.at(i)->x(), 0.0);
                if (qAbs(used.at(i)) > 1)
                    QVERIFY(qAbs(shown.at(i)->width() - full * qAbs(used.at(i)) / 12.6) < 0.01);
            }
            QVERIFY(shown.at(5)->property("color") != shown.at(3)->property("color"));
        };
        shootCard(QStringLiteral("chart"), screen, cardJson(QStringLiteral("chart"), bars(week), unit),
                  measured);
        shootCard(QStringLiteral("chart-zero"), screen,
                  cardJson(QStringLiteral("chart"),
                           bars({{QStringLiteral("Kitchen"), 0}, {QStringLiteral("Hall"), 0}}), unit),
                  [](QQuickItem *view) {
                      const QList<QQuickItem *> none = namedItems(view, QStringLiteral("bar"));
                      QCOMPARE(none.size(), 2);
                      for (const QQuickItem *bar : none)
                          QVERIFY(!bar->isVisible());
                  });
        shootCard(QStringLiteral("chart-pages"), screen, cardJson(QStringLiteral("chart"), bars(hours), unit),
                  {}, false, 1);
    }

    void crowdedTables_data() { screens(); }

    void crowdedTables() {
        QFETCH(QSize, screen);
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40);
        QJsonArray buttons, rows, numbers;
        for (const char mark : {'a', 'b', 'c', 'd'})
            buttons.append(cardAction(words.left(40), mark));
        for (int i = 0; i < 12; ++i) {
            rows.append(compared(words.left(64), QStringList(4, words.left(64))));
            numbers.append(QJsonObject{{QStringLiteral("label"), words.left(32)},
                                       {QStringLiteral("value"), -123456789012.345}});
        }
        const QJsonObject full{{QStringLiteral("title"), words.left(200)},
                               {QStringLiteral("summary"), words.left(500)},
                               {QStringLiteral("page_size"), 8},
                               {QStringLiteral("expires"), 60},
                               {QStringLiteral("actions"), buttons}};
        QJsonObject table = full;
        table.insert(QStringLiteral("columns"), QJsonArray::fromStringList(QStringList(4, words.left(64))));
        QJsonObject chart = full;
        chart.insert(QStringLiteral("unit"), QString(16, QLatin1Char('m')));
        const auto narrow = [](ShowSpec *spec) { spec->width = 0.15; };
        shootCard(QStringLiteral("crowded-comparison"), screen,
                  cardJson(QStringLiteral("comparison"), rows, table), {}, true);
        shootCard(QStringLiteral("crowded-comparison-narrow"), screen,
                  cardJson(QStringLiteral("comparison"), rows, table), {}, true, 0, narrow);
        shootCard(QStringLiteral("crowded-chart"), screen, cardJson(QStringLiteral("chart"), numbers, chart),
                  {}, true);
        shootCard(QStringLiteral("crowded-chart-narrow"), screen,
                  cardJson(QStringLiteral("chart"), numbers, chart), {}, true, 0, narrow);
    }
};

QTEST_MAIN(CardTableScreenshotsTest)
#include "tst_cardtablescreenshots.moc"
