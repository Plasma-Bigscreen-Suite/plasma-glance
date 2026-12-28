#include "card.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

#include <functional>
#include <limits>

using namespace glance;

namespace {

const QString kTrusted = QStringLiteral("https://i.example:443");
const QString kRef = QStringLiteral("Ab3_-xxxxxxxxxxxxxxxxx");
// One character, two UTF-16 units, four bytes.
const QString kWide = QStringLiteral("\U0001f3ac");
const QStringList kLayouts{QStringLiteral("text"),  QStringLiteral("key_value"),
                           QStringLiteral("list"),  QStringLiteral("poster_grid"),
                           QStringLiteral("chart"), QStringLiteral("comparison"),
                           QStringLiteral("steps")};

QString s(const char *text) {
    return QString::fromUtf8(text);
}

QString x(int count, char c = 'x') {
    return QString(count, QLatin1Char(c));
}

QJsonObject with(QJsonObject object, const QJsonObject &changes) {
    for (auto it = changes.begin(); it != changes.end(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

QJsonObject without(QJsonObject object, const QString &key) {
    object.remove(key);
    return object;
}

QJsonArray repeated(const QJsonValue &value, int count) {
    QJsonArray list;
    for (int i = 0; i < count; ++i)
        list.append(value);
    return list;
}

// The smallest item of a layout.
QJsonObject smallItem(const QString &layout) {
    if (layout == s("text"))
        return {{s("text"), s("The kitchen light is on.")}};
    if (layout == s("key_value"))
        return {{s("label"), s("Codec")}, {s("value"), s("Unknown")}};
    if (layout == s("chart"))
        return {{s("label"), s("Mon")}, {s("value"), 3}};
    if (layout == s("comparison"))
        return {{s("label"), s("Year")}, {s("values"), QJsonArray{s("1979"), QString()}}};
    if (layout == s("steps"))
        return {{s("text"), s("Boil the water.")}};
    return {{s("label"), s("Alien")}};
}

QJsonObject cardOf(const QString &layout, const QJsonArray &items, const QJsonObject &changes = {}) {
    QJsonObject object{{s("type"), s("card")},
                       {s("schema"), 1},
                       {s("layout"), layout},
                       {s("title"), s("Results")},
                       {s("items"), items}};
    if (layout == s("comparison"))
        object.insert(s("columns"), QJsonArray{s("Alien"), s("Aliens")});
    return with(object, changes);
}

QJsonObject card(const QString &layout, const QJsonObject &changes = {}) {
    return cardOf(layout, QJsonArray{smallItem(layout)}, changes);
}

QJsonObject listCard(const QJsonObject &changes = {}) {
    return card(s("list"), changes);
}

// A card of one item, changed.
QJsonObject item(const char *layout, const QJsonObject &changes) {
    return cardOf(s(layout), QJsonArray{with(smallItem(s(layout)), changes)}, {{s("expires"), 60}});
}

QJsonObject picture(const QJsonValue &image) {
    return item("poster_grid", {{s("image"), image}});
}

QJsonObject action(const QString &label = s("Play"), const QJsonValue &ref = kRef) {
    return {{s("label"), label}, {s("ref"), ref}};
}

QJsonObject withActions(const QJsonArray &actions) {
    return listCard({{s("expires"), 60}, {s("actions"), actions}});
}

// "ok" or the name of the error code.
QString verdict(const QJsonObject &object, Card *parsed = nullptr) {
    Card card;
    const auto error = parseCard(object, {kTrusted}, &card);
    if (parsed)
        *parsed = card;
    return error ? errorCodeName(error->code) : s("ok");
}

bool passes(const QJsonObject &object) {
    const QString code = verdict(object);
    if (code != s("ok") && code != s("invalid_request"))
        qFatal("unexpected code %s", qPrintable(code));
    return code == s("ok");
}

// The bytes of a value; -1 when it cannot be measured.
int bytes(const QJsonValue &value) {
    return static_cast<int>(cardSize(value).value_or(-1));
}

using Make = std::function<QJsonObject(const QString &)>;

struct TextField {
    const char *name;
    int minimum;
    int maximum;
    Make make;
};

QList<TextField> textFields() {
    const auto inItem = [](const char *layout, const char *key) -> Make {
        return [layout, key](const QString &text) { return item(layout, {{s(key), text}}); };
    };
    return {
        {"title", 1, 200, [](const QString &text) { return listCard({{s("title"), text}}); }},
        {"summary", 1, 500, [](const QString &text) { return listCard({{s("summary"), text}}); }},
        {"unit", 1, 16, [](const QString &text) { return card(s("chart"), {{s("unit"), text}}); }},
        {"column", 1, 64,
         [](const QString &text) {
             return card(s("comparison"), {{s("columns"), QJsonArray{s("Alien"), text}}});
         }},
        {"action label", 1, 40, [](const QString &text) { return withActions({action(text)}); }},
        {"text", 1, 600, inItem("text", "text")},
        {"key_value label", 1, 64, inItem("key_value", "label")},
        {"key_value value", 1, 120, inItem("key_value", "value")},
        {"key_value unit", 1, 16, inItem("key_value", "unit")},
        {"list label", 1, 120, inItem("list", "label")},
        {"list detail", 1, 160, inItem("list", "detail")},
        {"poster label", 1, 120, inItem("poster_grid", "label")},
        {"poster detail", 1, 80, inItem("poster_grid", "detail")},
        {"chart label", 1, 32, inItem("chart", "label")},
        {"comparison label", 1, 64, inItem("comparison", "label")},
        {"comparison value", 0, 64,
         [](const QString &text) {
             return item("comparison", {{s("values"), QJsonArray{s("1979"), text}}});
         }},
        {"steps text", 1, 400, inItem("steps", "text")},
        {"steps detail", 1, 160, inItem("steps", "detail")},
    };
}

// The bytes of a card without fractions, as Qt writes it.
qsizetype written(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact).size();
}

// A valid card of exactly `size` bytes; its numbers are whole, so Qt writes what counts.
QJsonObject cardOfSize(int size) {
    const QJsonObject row{{s("label"), x(120, 'l')}, {s("detail"), kWide.repeated(80) + x(40, 'd')}};
    QJsonObject object = listCard({{s("items"), repeated(row, 23)}, {s("page_size"), 6}, {s("expires"), 60}});
    object.insert(s("summary"), s("s"));
    object.insert(s("summary"), x(1 + size - static_cast<int>(written(object)), 's'));
    return object;
}

// Items labelled by position; those listed carry a ref made of their position.
QString refOf(int index) {
    return x(21, 'r') + QLatin1Char(static_cast<char>('a' + index));
}

Card cursorCard(int items, const QList<int> &refs, int pageSize, int actions = 0) {
    Card card;
    card.layout = CardLayout::List;
    card.pageSize = pageSize;
    for (int i = 0; i < items; ++i) {
        CardItem item;
        item.label = QString::number(i);
        if (refs.contains(i))
            item.ref = refOf(i);
        card.items.append(item);
    }
    for (int i = 0; i < actions; ++i)
        card.actions.append({s("Action"), refOf(20 + i)});
    return card;
}

} // namespace

class CardTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void layoutNamesAreTheContractsList() { QCOMPARE(cardLayoutNames(), kLayouts); }

    void everyLayoutParses_data() {
        QTest::addColumn<QJsonObject>("full");
        QTest::addColumn<int>("layout");
        QTest::addColumn<int>("defaultPageSize");
        QTest::addColumn<CardItem>("item");

        const auto row = [](const char *layout, CardLayout id, int pageSize, const QJsonObject &full,
                            const CardItem &item) {
            QTest::newRow(layout) << cardOf(s(layout), repeated(full, 2)) << static_cast<int>(id) << pageSize
                                  << item;
        };
        CardItem parsed;
        parsed.label = x(600);
        row("text", CardLayout::Text, 1, {{s("text"), x(600)}}, parsed);

        parsed = {};
        parsed.label = x(64);
        parsed.value = x(120);
        parsed.unit = x(16);
        row("key_value", CardLayout::KeyValue, 6,
            {{s("label"), x(64)}, {s("value"), x(120)}, {s("unit"), x(16)}}, parsed);

        parsed = {};
        parsed.label = x(120);
        parsed.detail = x(160);
        parsed.ref = kRef;
        row("list", CardLayout::List, 6, {{s("label"), x(120)}, {s("detail"), x(160)}, {s("ref"), kRef}},
            parsed);

        parsed = {};
        parsed.label = s("l");
        parsed.detail = x(80);
        parsed.image = QUrl(s("https://i.example/a.jpg"));
        parsed.ref = kRef;
        row("poster_grid", CardLayout::PosterGrid, 6,
            {{s("label"), s("l")},
             {s("detail"), x(80)},
             {s("image"), s("https://i.example/a.jpg")},
             {s("ref"), kRef}},
            parsed);

        parsed = {};
        parsed.label = x(32);
        parsed.number = -2.5;
        row("chart", CardLayout::Chart, 8, {{s("label"), x(32)}, {s("value"), -2.5}}, parsed);

        parsed = {};
        parsed.label = x(64);
        parsed.values = {x(64), s("v")};
        row("comparison", CardLayout::Comparison, 6,
            {{s("label"), x(64)}, {s("values"), QJsonArray{x(64), s("v")}}}, parsed);

        parsed = {};
        parsed.label = x(400);
        parsed.detail = x(160);
        row("steps", CardLayout::Steps, 6, {{s("text"), x(400)}, {s("detail"), x(160)}}, parsed);
    }

    // The smallest card of a layout and one with every field.
    void everyLayoutParses() {
        QFETCH(QJsonObject, full);
        QFETCH(int, layout);
        QFETCH(int, defaultPageSize);
        QFETCH(CardItem, item);

        const QString name = s(QTest::currentDataTag());
        Card parsed;
        QCOMPARE(verdict(card(name), &parsed), s("ok"));
        QCOMPARE(static_cast<int>(parsed.layout), layout);
        QVERIFY(parsed.state == CardState::Ready);
        QCOMPARE(parsed.title, s("Results"));
        QCOMPARE(parsed.summary, QString());
        QCOMPARE(parsed.items.size(), 1);
        QCOMPARE(parsed.pageSize, defaultPageSize);
        QCOMPARE(parsed.expires, 0);
        QVERIFY(parsed.actions.isEmpty());

        QJsonObject changes{{s("title"), x(200)},     {s("summary"), x(500)},
                            {s("state"), s("ready")}, {s("page_size"), 8},
                            {s("expires"), 3600},     {s("actions"), repeated(action(x(40)), 4)}};
        if (name == s("chart"))
            changes.insert(s("unit"), s("°C"));
        QCOMPARE(verdict(with(full, changes), &parsed), s("ok"));
        QCOMPARE(parsed.title, x(200));
        QCOMPARE(parsed.summary, x(500));
        QCOMPARE(parsed.pageSize, 8);
        QCOMPARE(parsed.expires, 3600);
        QCOMPARE(parsed.unit, name == s("chart") ? s("°C") : QString());
        QCOMPARE(parsed.columns,
                 name == s("comparison") ? QStringList({s("Alien"), s("Aliens")}) : QStringList());
        QCOMPARE(parsed.items.size(), 2);
        QVERIFY(parsed.items.at(1) == item);
        QCOMPARE(parsed.actions.size(), 4);
        QVERIFY(parsed.actions.at(3) == (CardAction{x(40), kRef}));
    }

    void unknownKeyRefused_data() {
        QTest::addColumn<QJsonObject>("content");
        QTest::newRow("card") << listCard({{s("subtitle"), s("x")}});
        QTest::newRow("item") << item("list", {{s("url"), s("https://x.example/")}});
        QTest::newRow("action") << withActions({with(action(), {{s("icon"), s("play")}})});
        // Keys of another layout are unknown to this one.
        QTest::newRow("image of a list") << item("list", {{s("image"), s("https://i.example/a.jpg")}});
        QTest::newRow("ref of a step") << item("steps", {{s("ref"), kRef}});
        QTest::newRow("columns of a list") << listCard({{s("columns"), QJsonArray{s("a"), s("b")}}});
        QTest::newRow("unit of a list") << listCard({{s("unit"), s("W")}});
        QTest::newRow("unit of a comparison") << card(s("comparison"), {{s("unit"), s("W")}});
        // A key that has no UTF-8 form.
        const QString half(QChar(0xd83d));
        QTest::newRow("half a character, card") << listCard({{half, s("x")}});
        QTest::newRow("half a character, item") << item("list", {{half, s("x")}});
        QTest::newRow("half a character, action") << withActions({with(action(), {{half, s("x")}})});
    }

    void unknownKeyRefused() {
        QFETCH(QJsonObject, content);
        QCOMPARE(verdict(content), s("invalid_request"));
    }

    // The same rows as the bridge's table.
    void bounds_data() {
        QTest::addColumn<QJsonObject>("content");
        const double inf = std::numeric_limits<double>::infinity();
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const QString half(QChar(0xd83d));

        QTest::newRow("no title") << without(listCard(), s("title"));
        QTest::newRow("title 0") << listCard({{s("title"), QString()}});
        QTest::newRow("title 201") << listCard({{s("title"), x(201)}});
        QTest::newRow("title not text") << listCard({{s("title"), 7}});
        QTest::newRow("title with a control character") << listCard({{s("title"), s("a\nb")}});
        QTest::newRow("summary 0") << listCard({{s("summary"), QString()}});
        QTest::newRow("summary 501") << listCard({{s("summary"), x(501)}});
        QTest::newRow("no schema") << without(listCard(), s("schema"));
        QTest::newRow("no layout") << without(listCard(), s("layout"));
        QTest::newRow("layout null") << listCard({{s("layout"), QJsonValue::Null}});
        QTest::newRow("layout not text") << listCard({{s("layout"), QJsonArray{s("list")}}});
        QTest::newRow("layout empty") << listCard({{s("layout"), QString()}});
        QTest::newRow("layout with a capital") << listCard({{s("layout"), s("List")}});
        QTest::newRow("layout with a hyphen") << listCard({{s("layout"), s("key-value")}});
        QTest::newRow("layout with a line end") << listCard({{s("layout"), s("list\n")}});
        QTest::newRow("layout 65") << listCard({{s("layout"), x(65)}});
        QTest::newRow("unknown state") << listCard({{s("state"), s("loading")}});
        QTest::newRow("state not text") << listCard({{s("state"), 1}});
        QTest::newRow("no items") << without(listCard(), s("items"));
        QTest::newRow("empty items") << listCard({{s("items"), QJsonArray()}});
        QTest::newRow("items not a list") << listCard({{s("items"), smallItem(s("list"))}});
        QTest::newRow("item not an object") << listCard({{s("items"), QJsonArray{s("Alien")}}});
        QTest::newRow("25 items") << cardOf(s("list"), repeated(smallItem(s("list")), 25));
        QTest::newRow("13 posters") << cardOf(s("poster_grid"), repeated(smallItem(s("poster_grid")), 13));
        QTest::newRow("13 compared rows")
            << cardOf(s("comparison"), repeated(smallItem(s("comparison")), 13));
        QTest::newRow("page_size 0") << listCard({{s("page_size"), 0}});
        QTest::newRow("page_size 9") << listCard({{s("page_size"), 9}});
        QTest::newRow("page_size 1.5") << listCard({{s("page_size"), 1.5}});
        QTest::newRow("page_size 9.0") << listCard({{s("page_size"), 9.0}});
        QTest::newRow("page_size true") << listCard({{s("page_size"), true}});
        QTest::newRow("page_size text") << listCard({{s("page_size"), s("6")}});
        QTest::newRow("expires 4") << listCard({{s("expires"), 4}});
        QTest::newRow("expires 3601") << listCard({{s("expires"), 3601}});
        QTest::newRow("expires 60.5") << listCard({{s("expires"), 60.5}});
        QTest::newRow("expires true") << listCard({{s("expires"), true}});
        QTest::newRow("expires infinity") << listCard({{s("expires"), inf}});
        QTest::newRow("5 actions") << withActions(repeated(action(), 5));
        QTest::newRow("action not an object") << withActions({s("Play")});
        QTest::newRow("action label 0") << withActions({action(QString())});
        QTest::newRow("action label 41") << withActions({action(x(41))});
        QTest::newRow("action without label") << withActions({without(action(), s("label"))});
        QTest::newRow("action without ref") << withActions({without(action(), s("ref"))});
        QTest::newRow("text 0") << item("text", {{s("text"), QString()}});
        QTest::newRow("text 601") << item("text", {{s("text"), x(601)}});
        QTest::newRow("key_value label 65") << item("key_value", {{s("label"), x(65)}});
        QTest::newRow("key_value value 0") << item("key_value", {{s("value"), QString()}});
        QTest::newRow("key_value value 121") << item("key_value", {{s("value"), x(121)}});
        QTest::newRow("key_value value a number") << item("key_value", {{s("value"), 5}});
        QTest::newRow("key_value unit 17") << item("key_value", {{s("unit"), x(17)}});
        QTest::newRow("list label 121") << item("list", {{s("label"), x(121)}});
        QTest::newRow("list detail 161") << item("list", {{s("detail"), x(161)}});
        QTest::newRow("ref 21") << item("list", {{s("ref"), x(21)}});
        QTest::newRow("ref 23") << item("list", {{s("ref"), x(23)}});
        QTest::newRow("ref with another character") << item("list", {{s("ref"), x(21) + s(".")}});
        QTest::newRow("ref with a line end") << item("list", {{s("ref"), x(22) + s("\n")}});
        QTest::newRow("ref not text") << item("list", {{s("ref"), 7}});
        QTest::newRow("steps text 401") << item("steps", {{s("text"), x(401)}});
        QTest::newRow("steps detail 161") << item("steps", {{s("detail"), x(161)}});
        QTest::newRow("poster label 121") << item("poster_grid", {{s("label"), x(121)}});
        QTest::newRow("poster detail 81") << item("poster_grid", {{s("detail"), x(81)}});
        QTest::newRow("poster image 1025") << picture(s("https://i.example/") + x(1007));
        QTest::newRow("poster image scheme") << picture(s("file:///etc/passwd"));
        QTest::newRow("poster image credentials") << picture(s("https://u:p@i.example/a.jpg"));
        QTest::newRow("chart label 33") << item("chart", {{s("label"), x(33)}});
        QTest::newRow("chart no value")
            << cardOf(s("chart"), QJsonArray{QJsonObject{{s("label"), s("Mon")}}});
        QTest::newRow("chart value true") << item("chart", {{s("value"), true}});
        QTest::newRow("chart value text") << item("chart", {{s("value"), s("3")}});
        QTest::newRow("chart value NaN") << item("chart", {{s("value"), nan}});
        QTest::newRow("chart value infinity") << item("chart", {{s("value"), inf}});
        QTest::newRow("chart value above the bound") << item("chart", {{s("value"), 1.1e308}});
        QTest::newRow("chart value below the bound") << item("chart", {{s("value"), -1.1e308}});
        QTest::newRow("chart unit 17") << card(s("chart"), {{s("unit"), x(17)}});
        QTest::newRow("no columns") << without(card(s("comparison")), s("columns"));
        const auto compared = [](int count) {
            return cardOf(
                s("comparison"),
                QJsonArray{QJsonObject{{s("label"), s("Year")}, {s("values"), repeated(s("x"), count)}}},
                {{s("columns"), repeated(s("c"), count)}});
        };
        QTest::newRow("1 column") << compared(1);
        QTest::newRow("5 columns") << compared(5);
        QTest::newRow("columns not a list") << card(s("comparison"), {{s("columns"), s("Alien")}});
        QTest::newRow("column not text")
            << card(s("comparison"), {{s("columns"), QJsonArray{s("Alien"), 2}}});
        QTest::newRow("column 0") << card(s("comparison"),
                                          {{s("columns"), QJsonArray{s("Alien"), QString()}}});
        QTest::newRow("column 65") << card(s("comparison"), {{s("columns"), QJsonArray{s("Alien"), x(65)}}});
        QTest::newRow("row without values")
            << cardOf(s("comparison"), QJsonArray{QJsonObject{{s("label"), s("Year")}}});
        QTest::newRow("row shorter than columns")
            << item("comparison", {{s("values"), QJsonArray{s("1979")}}});
        QTest::newRow("row longer than columns")
            << item("comparison", {{s("values"), QJsonArray{s("1979"), s("1986"), s("1992")}}});
        QTest::newRow("row value 65") << item("comparison", {{s("values"), QJsonArray{s("1979"), x(65)}}});
        QTest::newRow("row value not text")
            << item("comparison", {{s("values"), QJsonArray{s("1979"), 1986}}});
        QTest::newRow("half a character") << listCard({{s("title"), half}});
        QTest::newRow("half a character in an item") << item("list", {{s("label"), QString(QChar(0xdc00))}});
    }

    void bounds() {
        QFETCH(QJsonObject, content);
        QCOMPARE(verdict(content), s("invalid_request"));
    }

    // A message says which field is wrong and never repeats what was in it.
    void errorsNameTheFieldNotItsValue() {
        const auto message = [](const QJsonObject &object) {
            Card card;
            return parseCard(object, {kTrusted}, &card)->message;
        };
        QVERIFY(message(listCard({{s("title"), s("secret\n")}})).startsWith(s("content.title ")));
        QVERIFY(message(listCard({{s("schema"), 7351}})).startsWith(s("content.schema ")));
        QVERIFY(message(listCard({{s("layout"), s("secret")}})).startsWith(s("content.layout ")));
        QVERIFY(message(item("list", {{s("ref"), s("secret")}})).startsWith(s("content.items.ref ")));
        QVERIFY(message(picture(s("secret"))).startsWith(s("content.items.image ")));
        QVERIFY(message(withActions({action(s("Play"), s("secret"))})).startsWith(s("content.actions.ref ")));
        QVERIFY(message(item("chart", {{s("value"), s("secret")}})).startsWith(s("content.items.value ")));
        for (const QJsonObject &object :
             {listCard({{s("title"), s("secret\n")}}), listCard({{s("schema"), 7351}}),
              listCard({{s("layout"), s("secret")}}), item("list", {{s("ref"), s("secret")}}),
              picture(s("secret")), withActions({action(s("Play"), s("secret"))}),
              item("chart", {{s("value"), s("secret")}}), listCard({{s("state"), s("secret")}})}) {
            QVERIFY(!message(object).contains(s("secret")));
            QVERIFY(!message(object).contains(s("7351")));
        }
    }

    // Lengths are code points: a wide character counts as one, like any other.
    void textLengths() {
        for (const TextField &field : textFields()) {
            for (const QString &character : {s("x"), kWide}) {
                const auto fits = [&](int count) { return passes(field.make(character.repeated(count))); };
                QVERIFY2(field.minimum == 0 ? fits(0) : !fits(0), field.name);
                QVERIFY2(fits(1), field.name);
                QVERIFY2(fits(field.maximum), field.name);
                QVERIFY2(!fits(field.maximum + 1), field.name);
            }
        }
    }

    void noControlCharacterInAnyText() {
        QList<TextField> fields = textFields();
        for (const TextField &field : fields) {
            for (int c = 0; c <= 0xa0; ++c) {
                const bool control = c < 0x20 || (c >= 0x7f && c <= 0x9f);
                const QString text = s("a") + QChar(c) + s("b");
                QVERIFY2(passes(field.make(text)) != control,
                         qPrintable(s("%1 %2").arg(s(field.name)).arg(c)));
            }
            for (const char16_t c : {u'\xad', u'\u2028'})
                QVERIFY2(passes(field.make(s("a") + QChar(c) + s("b"))), field.name);
            // Half a surrogate pair, alone or in the wrong order.
            for (const QString &half :
                 {QString(QChar(0xd800)), QString(QChar(0xdfff)), QString(QChar(0xdc00)) + QChar(0xd800)})
                QVERIFY2(!passes(field.make(s("a") + half + s("b"))), field.name);
        }
    }

    void listLengths() {
        for (const QString &layout : kLayouts) {
            const int most = layout == s("poster_grid") || layout == s("comparison") ? 12 : 24;
            const auto rows = [&](int count) {
                return passes(cardOf(layout, repeated(smallItem(layout), count)));
            };
            QVERIFY(!rows(0) && rows(1) && rows(most) && !rows(most + 1));
            const auto actions = [&](int count) {
                return passes(card(layout, {{s("expires"), 60}, {s("actions"), repeated(action(), count)}}));
            };
            QVERIFY(actions(0) && actions(4) && !actions(5));
        }
        // Without rows the columns alone decide.
        const auto columns = [](int count) {
            return passes(cardOf(s("comparison"), QJsonArray(),
                                 {{s("columns"), repeated(s("c"), count)},
                                  {s("state"), s("empty")},
                                  {s("summary"), s("Nothing to compare.")}}));
        };
        QVERIFY(!columns(1) && columns(2) && columns(4) && !columns(5));
    }

    void refsRequireExpires() {
        const QList<QJsonObject> cards{
            cardOf(s("list"),
                   QJsonArray{smallItem(s("list")), QJsonObject{{s("label"), s("A")}, {s("ref"), kRef}}}),
            cardOf(s("poster_grid"), QJsonArray{QJsonObject{{s("label"), s("A")}, {s("ref"), kRef}}}),
            card(s("text"), {{s("actions"), QJsonArray{action()}}})};
        for (const QJsonObject &content : cards) {
            QCOMPARE(verdict(content), s("invalid_request"));
            QCOMPARE(verdict(with(content, {{s("expires"), 5}})), s("ok"));
        }
        QCOMPARE(verdict(listCard({{s("actions"), QJsonArray()}})), s("ok"));
    }

    void notReadyNeedsSummary() {
        const QHash<QString, CardState> states{{s("empty"), CardState::Empty},
                                               {s("offline"), CardState::Offline},
                                               {s("error"), CardState::Error}};
        for (auto state = states.begin(); state != states.end(); ++state) {
            for (const QString &layout : kLayouts) {
                const QJsonObject waiting =
                    cardOf(layout, QJsonArray(), {{s("state"), state.key()}, {s("summary"), s("Nothing.")}});
                Card parsed;
                QCOMPARE(verdict(waiting, &parsed), s("ok"));
                QVERIFY(parsed.state == state.value());
                QVERIFY(parsed.items.isEmpty());
                QCOMPARE(verdict(without(waiting, s("items"))), s("ok"));
                QCOMPARE(verdict(without(waiting, s("summary"))), s("invalid_request"));
                QCOMPARE(verdict(with(waiting, {{s("items"), QJsonArray{smallItem(layout)}}})),
                         s("invalid_request"));
            }
        }
    }

    void overTwelveThousandBytesRefused() {
        const QJsonObject atTheLimit = cardOfSize(kMaxCardBytes);
        QCOMPARE(written(atTheLimit), 12000);
        QCOMPARE(bytes(atTheLimit), 12000);
        QCOMPARE(verdict(atTheLimit), s("ok"));
        const QJsonObject over = cardOfSize(kMaxCardBytes + 1);
        QCOMPARE(verdict(over), s("invalid_request"));
        // Nothing but its size is wrong with it.
        QCOMPARE(verdict(with(over, {{s("title"), s("Result")}})), s("ok"));
        // Every text fits its bound, the whole does not.
        QCOMPARE(verdict(cardOf(s("list"), repeated(QJsonObject{{s("label"), kWide.repeated(120)},
                                                                {s("detail"), kWide.repeated(160)}},
                                                    24))),
                 s("invalid_request"));
    }

    // Read from text, so that the spelling of a number is the sender's.
    void aNumberCountsByItsValue_data() {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<int>("size");
        QTest::newRow("3") << QByteArray("3") << 1;
        QTest::newRow("3.0") << QByteArray("3.0") << 1;
        QTest::newRow("-3.0") << QByteArray("-3.0") << 2;
        QTest::newRow("0") << QByteArray("0") << 1;
        QTest::newRow("-0.0") << QByteArray("-0.0") << 1;
        QTest::newRow("120.0") << QByteArray("120.0") << 3;
        QTest::newRow("1e3") << QByteArray("1e3") << 4;
        QTest::newRow("2^53 - 1") << QByteArray("9007199254740991") << 16;
        QTest::newRow("1 - 2^53") << QByteArray("-9007199254740991.0") << 17;
        QTest::newRow("2^53") << QByteArray("9007199254740992") << 24;
        QTest::newRow("-2^53") << QByteArray("-9007199254740992.0") << 24;
        QTest::newRow("1e22") << QByteArray("1e22") << 24;
        QTest::newRow("0.5") << QByteArray("0.5") << 24;
        QTest::newRow("-2.5") << QByteArray("-2.5") << 24;
        QTest::newRow("1e-7") << QByteArray("1e-7") << 24;
        QTest::newRow("true") << QByteArray("true") << 4;
        QTest::newRow("false") << QByteArray("false") << 5;
        QTest::newRow("null") << QByteArray("null") << 4;
        QTest::newRow("empty text") << QByteArray(R"("")") << 2;
        QTest::newRow("wide text") << QByteArray("\"\xc3\xbc\xf0\x9f\x8e\xac\"") << 8;
        QTest::newRow("escaped text") << QByteArray("\"a\\\"b\\\\c\\/\"") << 10;
        QTest::newRow("no list") << QByteArray("[]") << 2;
        QTest::newRow("no object") << QByteArray("{}") << 2;
        QTest::newRow("list") << QByteArray("[1, [2.0], {}]") << 10;
        QTest::newRow("object") << QByteArray("{\"a\": 1, \"\xc3\xbc\": [true]}") << 19;
    }

    void aNumberCountsByItsValue() {
        QFETCH(QByteArray, json);
        QFETCH(int, size);
        const QJsonDocument document = QJsonDocument::fromJson("[" + json + "]");
        QVERIFY(document.isArray());
        QCOMPARE(bytes(document.array().at(0)), size);
    }

    void whatHasNoNumberOfBytes() {
        const double inf = std::numeric_limits<double>::infinity();
        QCOMPARE(bytes(inf), 24);
        QCOMPARE(bytes(std::numeric_limits<double>::quiet_NaN()), 24);
        const QString half(QChar(0xd83d));
        QCOMPARE(bytes(half), -1);
        QCOMPARE(bytes(QJsonArray{1, half}), -1);
        QCOMPARE(bytes(QJsonObject{{half, 1}}), -1);
    }

    void schemaTwoIsUnsupported() {
        for (const QJsonValue &schema :
             {QJsonValue(2), QJsonValue(0), QJsonValue(-1), QJsonValue(2.0), QJsonValue(1e300)}) {
            const QJsonObject later = listCard({{s("schema"), schema}});
            QCOMPARE(verdict(later), s("unsupported"));
            // A later schema may also have keys, layouts and a size that are unknown here.
            QCOMPARE(verdict(with(later, {{s("mood"), s("calm")}, {s("layout"), s("timeline")}})),
                     s("unsupported"));
            QCOMPARE(verdict(with(later, {{s("layout"), s("No layout")}})), s("unsupported"));
            QCOMPARE(verdict(with(later, {{s("summary"), x(kMaxCardBytes)}})), s("unsupported"));
        }
    }

    void schemaMustBeAWholeNumber() {
        const double inf = std::numeric_limits<double>::infinity();
        for (const QJsonValue &schema :
             {QJsonValue(s("1")), QJsonValue(QString()), QJsonValue(true), QJsonValue(false), QJsonValue(1.5),
              QJsonValue(inf), QJsonValue(QJsonValue::Null), QJsonValue(QJsonArray()),
              QJsonValue(QJsonArray{1}), QJsonValue(QJsonObject())}) {
            QCOMPARE(verdict(listCard({{s("schema"), schema}})), s("invalid_request"));
            // Judged before the layout.
            QCOMPARE(verdict(listCard({{s("schema"), schema}, {s("layout"), s("timeline")}})),
                     s("invalid_request"));
        }
        QCOMPARE(verdict(without(listCard({{s("layout"), s("timeline")}}), s("schema"))),
                 s("invalid_request"));
    }

    void unknownLayoutIsUnsupported() {
        for (const QString &layout : {s("table"), s("t"), s("9_"), x(64, 'l')}) {
            QCOMPARE(verdict(listCard({{s("layout"), layout}})), s("unsupported"));
            // The rest of such a card, its size included, cannot be judged.
            QCOMPARE(verdict(listCard(
                         {{s("layout"), layout}, {s("mood"), s("calm")}, {s("summary"), x(kMaxCardBytes)}})),
                     s("unsupported"));
        }
    }

    void wholeNumbersMayHaveAFractionOfZero() {
        const QByteArray json = R"({"type":"card","schema":1.0,"layout":"list","title":"Results",
                                    "page_size":6.0,"expires":6e1,"items":[{"label":"Alien"}]})";
        Card parsed;
        QCOMPARE(verdict(QJsonDocument::fromJson(json).object(), &parsed), s("ok"));
        QCOMPARE(parsed.pageSize, 6);
        QCOMPARE(parsed.expires, 60);
    }

    void chartValuesUpToTheBound() {
        for (const double value : {1e308, -1e308, 0.0, -0.0, 5e-324, 9007199254740993.0}) {
            Card parsed;
            QCOMPARE(verdict(item("chart", {{s("value"), value}}), &parsed), s("ok"));
            QCOMPARE(parsed.items.first().number, value);
        }
    }

    // An image that may not be loaded leaves a text tile; the card is shown.
    void imageMustBeTrustedOrIsDropped_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("kept");
        QTest::newRow("trusted") << s("https://i.example/a.jpg") << true;
        QTest::newRow("trusted, capitals") << s("HTTPS://I.example/a.jpg") << true;
        QTest::newRow("trusted, port written") << s("https://i.example:443/a.jpg") << true;
        QTest::newRow("trusted, empty port") << s("https://i.example:/a.jpg") << true;
        QTest::newRow("other host") << s("https://j.example/a.jpg") << false;
        QTest::newRow("other port") << s("https://i.example:8443/a.jpg") << false;
        QTest::newRow("other scheme") << s("http://i.example/a.jpg") << false;
    }

    void imageMustBeTrustedOrIsDropped() {
        QFETCH(QString, url);
        QFETCH(bool, kept);
        Card parsed;
        QCOMPARE(verdict(picture(url), &parsed), s("ok"));
        QCOMPARE(parsed.items.first().label, s("Alien"));
        QCOMPARE(!parsed.items.first().image.isEmpty(), kept);
        if (kept)
            QCOMPARE(parsed.items.first().image, QUrl(url));
    }

    void wellFormedImages() {
        const QString longest = QStringList{x(63), x(63), x(63), x(61)}.join(QLatin1Char('.'));
        QCOMPARE(longest.size(), 253);
        const QStringList images{
            s("HTTPS://I.example/a.jpg"),
            s("http://tv/a.jpg"),
            s("https://i_1.example./a.jpg"),
            s("https://192.168.1.2:8123/a.jpg?token=x@y#z"),
            s("https://i.example:1/a.jpg"),
            s("https://i.example:65535/a.jpg"),
            s("https://i.example:/a.jpg"),
            s("https://i.example:080/a.jpg"),
            s("https://i.example:%1/a.jpg").arg(x(900, '0') + s("65535")),
            s("https://[fd00::1]:8123/a.jpg"),
            s("https://[::]/a.jpg"),
            s("https://[::1]"),
            s("https://[1::]/a.jpg"),
            s("https://[1:2:3:4:5:6:7:8]/a.jpg"),
            s("https://[1:2:3:4:5:6:7::]/a.jpg"),
            s("https://[1:2:3:4:5:6:192.168.1.2]/a.jpg"),
            s("https://[::ffff:192.168.1.2]/a.jpg"),
            s("https://xn--mnchen-3ya.example/a.jpg"),
            s("https://i.example"),
            s("https://i.example?a=[b]"),
            s("https://i.example#a@b"),
            s("https://i.example/%C3%bc%20.jpg"),
            s("https://1.example.2a/a.jpg"),
            s("https://%1.example/a.jpg").arg(x(63)),
            s("https://%1/a.jpg").arg(longest),
            s("https://%1./a.jpg").arg(longest.mid(1)),
            s("https://i.example/") + x(1006),
        };
        for (const QString &image : images)
            QVERIFY2(passes(picture(image)), qPrintable(image));
    }

    void malformedImages() {
        const QString longest = QStringList{x(63), x(63), x(63), x(61)}.join(QLatin1Char('.'));
        const QStringList images{
            QString(),
            s("i.example/a.jpg"),
            s(" https://i.example/a.jpg"),
            s("https://i.example/a.jpg\n"),
            s("ftp://i.example/a.jpg"),
            s("https:i.example/a.jpg"),
            s("https:///a.jpg"),
            s("https://:8123/a.jpg"),
            s("https://:@i.example/a.jpg"),
            s("https://@i.example/a.jpg"),
            s("https://user@i.example/a.jpg"),
            s("https://user:pass@i.example/a.jpg"),
            s("https://i.example:0/a.jpg"),
            s("https://i.example:%1/a.jpg").arg(x(900, '0')),
            s("https://i.example:65536/a.jpg"),
            s("https://i.example:100000/a.jpg"),
            s("https://i.example:0100000/a.jpg"),
            s("https://i.example:%1/a.jpg").arg(x(900, '9')),
            s("https://i.example:%1/a.jpg").arg(x(5000, '9')),
            s("https://i.example:+80/a.jpg"),
            s("https://i.example:-1/a.jpg"),
            s("https://i.example:port/a.jpg"),
            s("https://i.example:80:80/a.jpg"),
            s("https://i example/a.jpg"),
            s("https://i\u00a0example/a.jpg"),
            s("https://i..example/a.jpg"),
            s("https://.example/a.jpg"),
            s("https://./a.jpg"),
            s("https://-i.example/a.jpg"),
            s("https://i-.example/a.jpg"),
            s("https://192.168.1.999/a.jpg"),
            s("https://192.168.1/a.jpg"),
            s("https://192.168.01.2/a.jpg"),
            s("https://1.2.3.4./a.jpg"),
            s("https://5/a.jpg"),
            s("https://%1/a.jpg").arg(s("l.ab").repeated(64)),
            s("https://%1./a.jpg").arg(longest),
            s("https://%1l/a.jpg").arg(longest),
            s("https://%1.example/a.jpg").arg(x(64)),
            s("https://münchen.example/a.jpg"),
            s("https://i.example/ü.jpg"),
            s("https://i.example/a%"),
            s("https://i.example/a%2"),
            s("https://i.example/a%zz.jpg"),
            s("https://i<b>.example/a.jpg"),
            s("https://i.example\\b/a.jpg"),
            s("https://i%41.example/a.jpg"),
            s("https://[fd00::1/a.jpg"),
            s("https://[fd00::g]/a.jpg"),
            s("https://[fd00::1]x/a.jpg"),
            s("https://[192.168.1.2]/a.jpg"),
            s("https://[]/a.jpg"),
            s("https://[:]/a.jpg"),
            s("https://[1:2]/a.jpg"),
            s("https://[:::]/a.jpg"),
            s("https://[:1::2]/a.jpg"),
            s("https://[1::2:]/a.jpg"),
            s("https://[1::2::3]/a.jpg"),
            s("https://[12345::]/a.jpg"),
            s("https://[1:2:3:4:5:6:7]/a.jpg"),
            s("https://[1:2:3:4:5:6:7:8:9]/a.jpg"),
            s("https://[1:2:3:4::5:6:7:8]/a.jpg"),
            s("https://[1:2:3:4:5:6:7:192.168.1.2]/a.jpg"),
            s("https://[192.168.1.2::]/a.jpg"),
            s("https://[::192.168.1.2:1]/a.jpg"),
            s("https://[::192.168.1.999]/a.jpg"),
            s("https://[fe80::1%25eth0]/a.jpg"),
            s("https://[fe80::1%251]:8123/a.jpg"),
            s("https://[fe80::1%20]/a.jpg"),
            s("https://i[1].example/a.jpg"),
        };
        for (const QString &image : images)
            QVERIFY2(!passes(picture(image)), qPrintable(image));
        QVERIFY(!passes(picture(7)));
    }

    void imageCharacters() {
        for (const QString &part : {s("/"), s("?"), s("#")}) {
            for (int c = 0; c < 0x100; ++c) {
                const bool allowed = c > 0x20 && c < 0x7f && !s("\"%<>\\^`{|}").contains(QChar(c));
                QVERIFY2(passes(picture(s("https://i.example") + part + QChar(c))) == allowed,
                         qPrintable(QString::number(c)));
            }
        }
    }

    void pagesAndPageItems() {
        const Card seven = cursorCard(7, {}, 3);
        QCOMPARE(CardCursor::pages(seven), 3);
        QCOMPARE((CardCursor{0, -1}.pageItems(seven)), QList<int>({0, 1, 2}));
        QCOMPARE((CardCursor{1, -1}.pageItems(seven)), QList<int>({3, 4, 5}));
        QCOMPARE((CardCursor{2, -1}.pageItems(seven)), QList<int>({6}));
        QCOMPARE(CardCursor::pages(cursorCard(6, {}, 3)), 2);
        // A card without items still has its one page.
        const Card none = cursorCard(0, {}, 6);
        QCOMPARE(CardCursor::pages(none), 1);
        QVERIFY(CardCursor().pageItems(none).isEmpty());
    }

    void focusOrderRefsThenActions() {
        const Card card = cursorCard(4, {1, 3}, 6, 2);
        CardCursor cursor{0, 0};
        QCOMPARE(cursor.targets(card), 4);
        QStringList order{cursor.selectedRef(card)};
        for (const int key : {Qt::Key_Right, Qt::Key_Down, Qt::Key_Right}) {
            QVERIFY(cursor.move(card, key));
            order.append(cursor.selectedRef(card));
        }
        QCOMPARE(order, QStringList({refOf(1), refOf(3), refOf(20), refOf(21)}));
        QVERIFY(cursor.move(card, Qt::Key_Left));
        QCOMPARE(cursor.focus, 2);
        QVERIFY(cursor.move(card, Qt::Key_Up));
        QCOMPARE(cursor.focus, 1);
        // Other keys are not the cursor's.
        QVERIFY(!cursor.move(card, Qt::Key_Return));
        QVERIFY(!cursor.move(card, Qt::Key_Escape));
        QCOMPARE(cursor, (CardCursor{0, 1}));
    }

    void edgeTurnsThePage() {
        // Pages: refs 0 and 1; no ref; ref 5.
        const Card card = cursorCard(6, {0, 1, 5}, 2);
        CardCursor cursor{0, 1};
        QVERIFY(cursor.move(card, Qt::Key_Right));
        QCOMPARE(cursor, (CardCursor{1, -1}));
        QVERIFY(cursor.move(card, Qt::Key_Down));
        QCOMPARE(cursor, (CardCursor{2, 0}));
        // The last target of the last page: the key is taken, nothing moves.
        QVERIFY(cursor.move(card, Qt::Key_Right));
        QCOMPARE(cursor, (CardCursor{2, 0}));
        QVERIFY(cursor.move(card, Qt::Key_Left));
        QCOMPARE(cursor, (CardCursor{1, -1}));
        // Backwards a page is entered at its last target.
        QVERIFY(cursor.move(card, Qt::Key_Up));
        QCOMPARE(cursor, (CardCursor{0, 1}));
        QVERIFY(cursor.move(card, Qt::Key_Left));
        QVERIFY(cursor.move(card, Qt::Key_Left));
        QCOMPARE(cursor, (CardCursor{0, 0}));
        // The actions are on every page, after its refs.
        const Card acting = cursorCard(2, {0}, 1, 1);
        cursor = {0, 1};
        QCOMPARE(cursor.selectedRef(acting), refOf(20));
        QVERIFY(cursor.move(acting, Qt::Key_Right));
        QCOMPARE(cursor, (CardCursor{1, 0}));
        QCOMPARE(cursor.selectedRef(acting), refOf(20));
    }

    void noTargetsMeansPageIsTheUnit() {
        const Card card = cursorCard(3, {}, 1);
        CardCursor cursor;
        QCOMPARE(cursor.targets(card), 0);
        QVERIFY(cursor.move(card, Qt::Key_Right));
        QVERIFY(cursor.move(card, Qt::Key_Down));
        QCOMPARE(cursor, (CardCursor{2, -1}));
        QVERIFY(cursor.move(card, Qt::Key_Right));
        QCOMPARE(cursor, (CardCursor{2, -1}));
        QVERIFY(cursor.move(card, Qt::Key_Up));
        QCOMPARE(cursor, (CardCursor{1, -1}));
        QCOMPARE(cursor.selectedRef(card), QString());
    }

    void selectedRef() {
        const Card card = cursorCard(4, {0, 2, 3}, 2, 1);
        QCOMPARE((CardCursor{0, -1}.selectedRef(card)), QString());
        QCOMPARE((CardCursor{0, 0}.selectedRef(card)), refOf(0));
        QCOMPARE((CardCursor{0, 1}.selectedRef(card)), refOf(20));
        QCOMPARE((CardCursor{0, 2}.selectedRef(card)), QString());
        QCOMPARE((CardCursor{1, 0}.selectedRef(card)), refOf(2));
        QCOMPARE((CardCursor{1, 1}.selectedRef(card)), refOf(3));
        QCOMPARE((CardCursor{1, 2}.selectedRef(card)), refOf(20));
    }

    void chartNumbers() {
        const QList<QPair<double, const char *>> written{{0, "0"},
                                                         {-0.0, "0"},
                                                         {12, "12"},
                                                         {-3, "-3"},
                                                         {100, "100"},
                                                         {21.46, "21.46"},
                                                         {1.0 / 3, "0.333"},
                                                         {-0.001, "-0.001"},
                                                         {2.9996, "3"},
                                                         {0.0004, "0.0004"},
                                                         {-2.5e-7, "-2.5e-07"},
                                                         {999999999, "999999999"},
                                                         {1.5e20, "1.5e+20"},
                                                         {-1e308, "-1e+308"}};
        for (const auto &[number, text] : written)
            QCOMPARE(chartNumber(number), QLatin1String(text));
    }

    // Every digit of the number, and no more than it takes to read it back.
    void spokenNumbers() {
        const QList<QPair<double, const char *>> written{{0, "0"},
                                                         {-0.0, "0"},
                                                         {-12, "-12"},
                                                         {100000, "100000"},
                                                         {1.0004, "1.0004"},
                                                         {0.0012345, "0.0012345"},
                                                         {-123456789012.345, "-123456789012.345"},
                                                         {1.23461e15, "1.23461e+15"},
                                                         {1.23493e15, "1.23493e+15"},
                                                         {-2.51234e-7, "-2.51234e-07"},
                                                         {1.5e20, "1.5e+20"},
                                                         {-1e308, "-1e+308"}};
        for (const auto &[number, text] : written) {
            QCOMPARE(glance::spokenNumber(number), QLatin1String(text));
            QCOMPARE(glance::spokenNumber(number).toDouble(), number);
        }
        QCOMPARE(glance::spokenNumber(1.0 / 3).toDouble(), 1.0 / 3);
    }

    // The same number, shorter and shorter: a long one loses its decimals first and then becomes a power
    // of ten; a small one is never rounded away.
    void chartForms() {
        const QList<QPair<double, const char *>> written{
            {-123456789012.345, "-123456789012.345 -123456789012.35 -123456789012.3 -123456789012 "
                                "-1.235e+11 -1.23e+11 -1.2e+11 -1e+11"},
            {1500, "1500 1.5e+03 2e+03"},
            {999999.96, "999999.96 1000000 1e+06"},
            {-1.2346e308, "-1.235e+308 -1.23e+308 -1.2e+308 -1e+308"},
            {1.2346e-7, "1.235e-07 1.23e-07 1.2e-07 1e-07"},
            {-999.126, "-999.126 -999.13 -999.1 -999"},
            {12.346, "12.346 12.35 12.3"},
            {1.236, "1.236 1.24"},
            {0.025, "0.025"},
            {0, "0"}};
        for (const auto &[number, forms] : written)
            QCOMPARE(glance::chartForms(number).join(QLatin1Char(' ')), QLatin1String(forms));
        // From more digits on, for numbers that look alike.
        QCOMPARE(glance::chartForms(1.23461e15, 5).first(2),
                 (QStringList{QStringLiteral("1.2346e+15"), QStringLiteral("1.235e+15")}));
        // Down to three digits.
        QCOMPARE(glance::chartForms(-1.2346e308, 4, 3),
                 (QStringList{QStringLiteral("-1.235e+308"), QStringLiteral("-1.23e+308")}));
    }

    // Other content in the place of a card: the focus goes on where the same thing is now.
    void follow() {
        const Card card = cursorCard(4, {0, 2, 3}, 2, 2);
        QCOMPARE(CardCursor::follow(card, {1, 1}, card), (CardCursor{1, 1}));
        // The item is on another page, and has another place among those with a reference.
        const Card moved = cursorCard(6, {1, 2, 3, 5}, 4);
        QCOMPARE(CardCursor::follow(card, {1, 1}, moved), (CardCursor{0, 2}));
        // It is gone, or can no longer be chosen: the first target.
        QCOMPARE(CardCursor::follow(card, {1, 1}, cursorCard(4, {0, 2}, 2, 2)), (CardCursor{0, 0}));
        QCOMPARE(CardCursor::follow(card, {1, 1}, cursorCard(1, {}, 2)), (CardCursor{0, -1}));
        // A button: the same place and label, whatever its reference is.
        Card buttons = cursorCard(4, {1, 2, 3}, 2, 2);
        buttons.actions[1].ref = refOf(9);
        QCOMPARE(CardCursor::follow(card, {1, 3}, buttons), (CardCursor{1, 3}));
        QCOMPARE(CardCursor::follow(card, {1, 3}, cursorCard(1, {0}, 2, 2)), (CardCursor{0, 2}));
        QCOMPARE(CardCursor::follow(card, {1, 3}, cursorCard(4, {0, 2, 3}, 2, 1)), (CardCursor{0, 0}));
        buttons.actions[1].label = s("Other");
        QCOMPARE(CardCursor::follow(card, {1, 3}, buttons), (CardCursor{0, 0}));
        // Without anything to choose the page is what stays.
        const Card pages = cursorCard(6, {}, 2);
        QCOMPARE(CardCursor::follow(pages, {2, -1}, pages), (CardCursor{2, -1}));
        QCOMPARE(CardCursor::follow(pages, {2, -1}, cursorCard(3, {}, 2)), (CardCursor{1, -1}));
        QCOMPARE(CardCursor::follow(pages, {2, -1}, card), (CardCursor{0, 0}));
        Card steps = pages;
        steps.layout = CardLayout::Steps;
        QCOMPARE(CardCursor::follow(pages, {2, -1}, steps), (CardCursor{0, -1}));
        // It had no focus, as in the corner.
        QCOMPARE(CardCursor::follow(card, {}, card), (CardCursor{0, 0}));
    }
};

QTEST_GUILESS_MAIN(CardTest)
#include "tst_card.moc"
