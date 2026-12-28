// The cards Home Assistant composes, in the real overlay window: in the corner, in the middle and on the
// whole screen, at 1280x720, 1920x1080 and 3840x2160 (shots.h). The posters are in
// tst_cardgridscreenshots.cpp.
#include "shots.h"

#include <QJsonArray>

using namespace testing;

class CardScreenshotsTest : public Shots {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { prepare(); }

    void cardText_data() { screens(); }

    void cardText() {
        QFETCH(QSize, screen);
        const QString plot = QStringLiteral(
            "In 1838 the estate agent Thomas Hutter travels to the Carpathians to sell a house to Count "
            "Orlok, who never appears by day. When the count sees a picture of Hutter's wife he signs at "
            "once, and sets out by ship with coffins full of earth. The plague follows him into the town, "
            "and only Ellen, who has read the book her husband brought home, knows how it can be ended.");
        shootCard(QStringLiteral("text"), screen,
                  cardJson(QStringLiteral("text"),
                           textItems({plot, QStringLiteral("Directed by F. W. Murnau.")}),
                           {{QStringLiteral("title"), QStringLiteral("Nosferatu")},
                            {QStringLiteral("summary"), QStringLiteral("1922, 1 h 34 min, horror")}}));
        shootCard(QStringLiteral("text-buttons"), screen,
                  cardJson(QStringLiteral("text"),
                           textItems({QStringLiteral("The film goes on where it "
                                                     "stopped last night.")}),
                           {{QStringLiteral("title"), QStringLiteral("Go on watching?")},
                            {QStringLiteral("expires"), 60},
                            {QStringLiteral("actions"),
                             QJsonArray{cardAction(QStringLiteral("Go on")),
                                        cardAction(QStringLiteral("From the start"), 'b'),
                                        cardAction(QStringLiteral("Not now"), 'c')}}}));
        shootCard(QStringLiteral("offline"), screen,
                  cardJson(QStringLiteral("text"), {},
                           {{QStringLiteral("title"), QStringLiteral("Films")},
                            {QStringLiteral("state"), QStringLiteral("offline")},
                            {QStringLiteral("expires"), 60},
                            {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Try again"))}},
                            {QStringLiteral("summary"), QStringLiteral("The film library does not answer. "
                                                                       "Is the server on?")}}),
                  checkSentence);
    }

    void cardKeyValue_data() { screens(); }

    void cardKeyValue() {
        QFETCH(QSize, screen);
        const QJsonObject title{{QStringLiteral("title"), QStringLiteral("Climate")}};
        shootCard(QStringLiteral("key-value"), screen,
                  cardJson(QStringLiteral("key_value"), readings(5), title));
        // The most rows of the sensor card, and one more.
        shootCard(QStringLiteral("key-value-six"), screen,
                  cardJson(QStringLiteral("key_value"), readings(6), title));
        shootCard(QStringLiteral("key-value-seven"), screen,
                  cardJson(QStringLiteral("key_value"), readings(7), title));
        shootCard(QStringLiteral("key-value-pages"), screen,
                  cardJson(QStringLiteral("key_value"), readings(9), title));
        QJsonObject full = title;
        full.insert(QStringLiteral("summary"), QStringLiteral("All rooms, a minute ago"));
        full.insert(QStringLiteral("page_size"), 8);
        full.insert(QStringLiteral("expires"), 60);
        full.insert(QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Refresh")),
                                                          cardAction(QStringLiteral("Outside"), 'b')});
        shootCard(QStringLiteral("key-value-full"), screen,
                  cardJson(QStringLiteral("key_value"), readings(24), full));
    }

    // As much as a card may hold: everything is cut, nothing leaves the card.
    void crowdedCards_data() { screens(); }

    void crowdedCards() {
        QFETCH(QSize, screen);
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40);
        QJsonArray buttons;
        for (const char mark : {'a', 'b', 'c', 'd'})
            buttons.append(cardAction(words.left(40), mark));
        const QJsonObject full{{QStringLiteral("title"), words.left(200)},
                               {QStringLiteral("summary"), QString(500, QLatin1Char('m'))},
                               {QStringLiteral("page_size"), 8},
                               {QStringLiteral("expires"), 60},
                               {QStringLiteral("actions"), buttons}};
        shootCard(QStringLiteral("crowded-text"), screen,
                  cardJson(QStringLiteral("text"), textItems(QStringList(12, words.left(600))), full), {},
                  true);
        QJsonArray rows;
        for (int i = 0; i < 12; ++i)
            rows.append(QJsonObject{{QStringLiteral("label"), words.left(64)},
                                    {QStringLiteral("value"), words.left(120)},
                                    {QStringLiteral("unit"), QString(16, QLatin1Char('m'))}});
        shootCard(QStringLiteral("crowded-key-value"), screen,
                  cardJson(QStringLiteral("key_value"), rows, full), {}, true);
    }

    // A long sentence where a card has little room: cut, and clear of the title and the buttons.
    void crowdedSentence_data() { screens(); }

    void crowdedSentence() {
        QFETCH(QSize, screen);
        const auto offline = [](const QString &sentence, int count) {
            QJsonArray buttons;
            for (int i = 0; i < count; ++i)
                buttons.append(cardAction(QStringLiteral("Try again"), static_cast<char>('a' + i)));
            return cardJson(QStringLiteral("list"), {},
                            {{QStringLiteral("title"), QStringLiteral("Films")},
                             {QStringLiteral("state"), QStringLiteral("offline")},
                             {QStringLiteral("expires"), 60},
                             {QStringLiteral("actions"), buttons},
                             {QStringLiteral("summary"), sentence}});
        };
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40).left(499);
        const auto shape = [](double width, const char *aspect) {
            return [width, aspect](ShowSpec *spec) {
                if (width > 0)
                    spec->width = width;
                spec->aspect = QString::fromLatin1(aspect);
            };
        };
        shootCard(QStringLiteral("sentence-wide"), screen, offline(words, 4), checkSentence, true, 0,
                  shape(0, "16:9"));
        shootCard(QStringLiteral("sentence-narrow"), screen, offline(words, 2), checkSentence, true, 0,
                  shape(0.1, "auto"));
        shootCard(QStringLiteral("sentence-small"), screen, offline(words, 4), checkSentence, true, 0,
                  shape(0.1, "16:9"));
        // One word that no line holds.
        shootCard(QStringLiteral("sentence-word"), screen, offline(QString(500, QLatin1Char('m')), 1),
                  checkSentence, true, 0, shape(0, "16:9"));
    }

    // Separators of lines and paragraphs are allowed in every text; a text of one line stays that.
    void brokenLines_data() {
        QTest::addColumn<QSize>("screen");
        QTest::newRow("720p") << QSize(1280, 720);
        QTest::newRow("1080p") << QSize(1920, 1080);
    }

    void brokenLines() {
        QFETCH(QSize, screen);
        const auto broken = [](const char *first) {
            return QString::fromLatin1(first) + QChar(0x2028) + QStringLiteral("two") + QChar(0x2029) +
                   QStringLiteral("three") + QChar(0x2028) + QStringLiteral("four");
        };
        const auto rows = [&](int count, const QString &detail) {
            QJsonArray items;
            for (int i = 0; i < count; ++i) {
                QJsonObject item{{QStringLiteral("label"), broken("Room")}};
                item.insert(detail, broken("one"));
                items.append(item);
            }
            return items;
        };
        const QJsonObject title{{QStringLiteral("title"), broken("Title")}};
        QJsonObject full = title;
        full.insert(QStringLiteral("summary"), broken("Summary"));
        full.insert(QStringLiteral("expires"), 60);
        full.insert(QStringLiteral("actions"),
                    QJsonArray{cardAction(broken("Go")), cardAction(broken("Stop"), 'b')});
        const QString value = QStringLiteral("value");
        shootCard(QStringLiteral("broken-sensor"), screen,
                  cardJson(QStringLiteral("key_value"), rows(3, value), title), {}, true);
        shootCard(QStringLiteral("broken-key-value"), screen,
                  cardJson(QStringLiteral("key_value"), rows(3, value), full), {}, true);
        shootCard(QStringLiteral("broken-list"), screen,
                  cardJson(QStringLiteral("list"), rows(3, QStringLiteral("detail")), full), {}, true);
        shootCard(QStringLiteral("broken-text"), screen,
                  cardJson(QStringLiteral("text"), textItems({broken("One")}), full), {}, true);
    }

    // The first page with the second row in focus, and the last page.
    void cardList_data() { screens(); }

    void cardList() {
        QFETCH(QSize, screen);
        const auto film = [](const char *label, const char *detail, char mark) {
            return QJsonObject{{QStringLiteral("label"), QString::fromUtf8(label)},
                               {QStringLiteral("detail"), QString::fromUtf8(detail)},
                               {QStringLiteral("ref"), QString(22, QLatin1Char(mark))}};
        };
        const QJsonObject content = cardJson(
            QStringLiteral("list"),
            {film("Nosferatu", "1922, horror", 'a'), film("The General", "1926, comedy", 'b'),
             film("The Cabinet of Dr. Caligari", "1920, horror", 'c'),
             QJsonObject{{QStringLiteral("label"), QStringLiteral("Metropolis")},
                         {QStringLiteral("detail"), QStringLiteral("Not in the library")}},
             film("Safety Last!", "1923, comedy", 'd'), film("Sunrise", "1927, drama", 'e')},
            {{QStringLiteral("title"), QStringLiteral("Silent films")},
             {QStringLiteral("page_size"), 4},
             {QStringLiteral("expires"), 60},
             {QStringLiteral("actions"), QJsonArray{cardAction(QStringLiteral("Something else"), 'f')}}});
        shootCard(QStringLiteral("list-first"), screen, content, {}, false, 1);
        shootCard(QStringLiteral("list-last"), screen, content, {}, false, 4);
        shootCard(QStringLiteral("list-button"), screen, content, {}, false, 3);
    }

    void cardSteps_data() { screens(); }

    void cardSteps() {
        QFETCH(QSize, screen);
        QJsonArray steps =
            textItems({QStringLiteral("Boil four litres of water with a spoon of salt."),
                       QStringLiteral("Cook the pasta until it is almost done, and keep a cup of the water."),
                       QStringLiteral("Fry the garlic slowly; it must not turn brown."),
                       QStringLiteral("Mix everything with the water that was kept.")});
        steps[1] = QJsonObject{{QStringLiteral("text"), steps[1].toObject().value(QStringLiteral("text"))},
                               {QStringLiteral("detail"), QStringLiteral("About 9 minutes")}};
        const QJsonObject content = cardJson(
            QStringLiteral("steps"), steps,
            {{QStringLiteral("title"), QStringLiteral("Aglio e olio")}, {QStringLiteral("page_size"), 3}});
        shootCard(QStringLiteral("steps-first"), screen, content);
        shootCard(QStringLiteral("steps-last"), screen, content, {}, false, 1);
    }

    void crowdedRows_data() { screens(); }

    void crowdedRows() {
        QFETCH(QSize, screen);
        const QString words = QStringLiteral("lorem ipsum dolor ").repeated(40);
        QJsonArray films, steps;
        for (int i = 0; i < 12; ++i) {
            films.append(QJsonObject{{QStringLiteral("label"), words.left(120)},
                                     {QStringLiteral("detail"), words.left(160)},
                                     {QStringLiteral("ref"), QString(22, QLatin1Char('a' + i))}});
            steps.append(QJsonObject{{QStringLiteral("text"), words.left(400)},
                                     {QStringLiteral("detail"), words.left(160)}});
        }
        const QJsonObject full{{QStringLiteral("summary"), words.left(500)},
                               {QStringLiteral("page_size"), 8},
                               {QStringLiteral("expires"), 60},
                               {QStringLiteral("actions"), QJsonArray{cardAction(words.left(40))}}};
        shootCard(QStringLiteral("crowded-list"), screen, cardJson(QStringLiteral("list"), films, full), {},
                  true, 1);
        shootCard(QStringLiteral("crowded-list-narrow"), screen,
                  cardJson(QStringLiteral("list"), films, full), {}, true, 1,
                  [](ShowSpec *spec) { spec->width = 0.15; });
        shootCard(QStringLiteral("crowded-steps"), screen, cardJson(QStringLiteral("steps"), steps, full), {},
                  true);
    }
};

QTEST_MAIN(CardScreenshotsTest)
#include "tst_cardscreenshots.moc"
