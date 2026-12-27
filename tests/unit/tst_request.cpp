#include "engine.h"
#include "events.h"
#include "request.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

using namespace glance;

namespace {

const QString kHa = QStringLiteral("https://ha.local:8123");
const QString kHls = QStringLiteral("https://ha.local:8123/api/hls/abc123/master_playlist.m3u8");

QByteArray json(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject cameraContent() {
    return {{QStringLiteral("type"), QStringLiteral("camera")},
            {QStringLiteral("entity"), QStringLiteral("camera.front_door")},
            {QStringLiteral("title"), QStringLiteral("Front door")},
            {QStringLiteral("snapshot_interval"), 10},
            {QStringLiteral("sources"),
             QJsonArray{
                 QJsonObject{{QStringLiteral("kind"), QStringLiteral("hls")}, {QStringLiteral("url"), kHls}},
                 QJsonObject{{QStringLiteral("kind"), QStringLiteral("snapshot")},
                             {QStringLiteral("url"),
                              kHa + QStringLiteral("/api/camera_proxy/camera.x?authSig=1")}}}}};
}

QJsonObject notification() {
    return {{QStringLiteral("type"), QStringLiteral("notification")},
            {QStringLiteral("title"), QStringLiteral("Hi")}};
}

QJsonObject show(const QJsonObject &content, const QJsonObject &extra = {}) {
    QJsonObject request{{QStringLiteral("id"), QStringLiteral("r1")},
                        {QStringLiteral("command"), QStringLiteral("show")},
                        {QStringLiteral("content"), content}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

QJsonObject open(const QString &experience, const QJsonValue &params = QJsonValue::Undefined,
                 const QJsonObject &extra = {}) {
    QJsonObject request{{QStringLiteral("id"), QStringLiteral("r1")},
                        {QStringLiteral("command"), QStringLiteral("open")},
                        {QStringLiteral("experience"), experience}};
    if (!params.isUndefined())
        request.insert(QStringLiteral("params"), params);
    for (auto it = extra.begin(); it != extra.end(); ++it)
        request.insert(it.key(), it.value());
    return request;
}

QJsonObject card(const QJsonObject &extra = {}) {
    QJsonObject object{
        {QStringLiteral("type"), QStringLiteral("card")},
        {QStringLiteral("schema"), 1},
        {QStringLiteral("layout"), QStringLiteral("list")},
        {QStringLiteral("title"), QStringLiteral("Films")},
        {QStringLiteral("expires"), 60},
        {QStringLiteral("items"), QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("Alien")},
                                                         {QStringLiteral("ref"), QString(22, u'r')}}}}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

QJsonObject timerParams(const QJsonObject &extra = {}) {
    QJsonObject params{{QStringLiteral("ends_at"), 1765280000.5}, {QStringLiteral("duration"), 300}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        params.insert(it.key(), it.value());
    return params;
}

QJsonObject current(const QJsonObject &extra = {}) {
    QJsonObject object{{QStringLiteral("condition"), QStringLiteral("partlycloudy")},
                       {QStringLiteral("temperature"), 21.5},
                       {QStringLiteral("unit"), QStringLiteral("°C")}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

QJsonObject hour(const QString &time, const QJsonObject &extra = {}) {
    QJsonObject object{{QStringLiteral("time"), time},
                       {QStringLiteral("condition"), QStringLiteral("rainy")},
                       {QStringLiteral("temperature"), -3}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

QJsonObject weatherParams(const QJsonObject &extra = {}) {
    QJsonObject params{{QStringLiteral("current"), current()}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        params.insert(it.key(), it.value());
    return params;
}

} // namespace

class RequestTest : public QObject {
    Q_OBJECT

    ExperienceRegistry m_registry;
    ExperienceRegistry m_webRegistry{true};

    ParseResult parse(const QJsonObject &object, bool web = false) {
        return parseRequest(json(object), ParseContext{{kHa}, web ? &m_webRegistry : &m_registry});
    }

private Q_SLOTS:
    void commandNamesAreTheContractsList() {
        QCOMPARE(commandNames(),
                 (QStringList{QStringLiteral("show"), QStringLiteral("open"), QStringLiteral("expand"),
                              QStringLiteral("minimize"), QStringLiteral("dismiss"), QStringLiteral("toggle"),
                              QStringLiteral("get_state")}));
        QCOMPARE(presentationName(Presentation::Interactive), QStringLiteral("interactive"));
    }

    void envelopeRejections_data() {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("id");
        QTest::newRow("not json") << QByteArray("{nope") << "invalid_request" << "";
        QTest::newRow("array") << QByteArray("[]") << "invalid_request" << "";
        QTest::newRow("too large") << QByteArray(16 * 1024 + 1, ' ') << "invalid_request" << "";
        QTest::newRow("no id") << QByteArray(R"({"command":"toggle"})") << "invalid_request" << "";
        QTest::newRow("numeric id") << QByteArray(R"({"id":5,"command":"toggle"})") << "invalid_request"
                                    << "";
        QTest::newRow("empty id") << QByteArray(R"({"id":"","command":"toggle"})") << "invalid_request" << "";
        QTest::newRow("long id") << (R"({"id":")" + QByteArray(129, 'a') + R"(","command":"toggle"})")
                                 << "invalid_request" << "";
        QTest::newRow("no command") << QByteArray(R"({"id":"a"})") << "invalid_request" << "a";
        QTest::newRow("unknown command")
            << QByteArray(R"({"id":"a","command":"reboot"})") << "unsupported" << "a";
        QTest::newRow("unknown argument")
            << QByteArray(R"({"id":"a","command":"toggle","x":1})") << "invalid_request" << "a";
        QTest::newRow("all not bool")
            << QByteArray(R"({"id":"a","command":"dismiss","all":1})") << "invalid_request" << "a";
        QTest::newRow("overlay id type")
            << QByteArray(R"({"id":"a","command":"expand","overlay_id":3})") << "invalid_request" << "a";
        // A badly formed id is invalid; only a well-formed unknown one is not_found (by the engine).
        QTest::newRow("overlay id form")
            << QByteArray(R"({"id":"a","command":"minimize","overlay_id":"a b"})") << "invalid_request"
            << "a";
        QTest::newRow("overlay id long")
            << QByteArray("{\"id\":\"a\",\"command\":\"dismiss\",\"overlay_id\":\"") + QByteArray(129, 'x') +
                   "\"}"
            << "invalid_request" << "a";
        QTest::newRow("get_state args")
            << QByteArray(R"({"id":"a","command":"get_state","all":true})") << "invalid_request" << "a";
    }

    void envelopeRejections() {
        QFETCH(QByteArray, text);
        QFETCH(QString, code);
        QFETCH(QString, id);
        const ParseResult result = parseRequest(text, ParseContext{{kHa}, &m_registry});
        QVERIFY(result.error);
        QCOMPARE(errorCodeName(result.error->code), code);
        QCOMPARE(result.id, id);
        QVERIFY(!result.error->message.isEmpty());
    }

    void simpleCommands() {
        ParseResult result = parseRequest(R"({"id":"a","command":"dismiss","all":true,"overlay_id":"x"})",
                                          ParseContext{{kHa}, &m_registry});
        QVERIFY(!result.error);
        QCOMPARE(result.request.command, Command::Dismiss);
        QVERIFY(result.request.all);
        QCOMPARE(result.request.overlayId, QStringLiteral("x"));

        result = parseRequest(R"({"id":"a","command":"minimize"})", ParseContext{{kHa}, &m_registry});
        QVERIFY(!result.error);
        QCOMPARE(result.request.command, Command::Minimize);
        QVERIFY(result.request.overlayId.isEmpty());

        result = parseRequest(R"({"id":"b","command":"get_state"})", ParseContext{{kHa}, &m_registry});
        QVERIFY(!result.error);
        QCOMPARE(result.request.command, Command::GetState);
        QCOMPARE(result.request.id, QStringLiteral("b"));
    }

    void showCameraWithDefaults() {
        const ParseResult result = parse(show(cameraContent()));
        QVERIFY2(!result.error, qPrintable(result.error ? result.error->message : QString()));
        const ShowSpec &spec = result.request.show;
        QCOMPARE(spec.content.type, QStringLiteral("camera"));
        QCOMPARE(spec.content.title, QStringLiteral("Front door"));
        QCOMPARE(spec.content.cameras.size(), 1);
        const Camera &camera = spec.content.cameras.first();
        QCOMPARE(camera.entity, QStringLiteral("camera.front_door"));
        QCOMPARE(camera.snapshotInterval, 10);
        QCOMPARE(camera.sources.size(), 2);
        QCOMPARE(camera.sources.at(0).kind, QStringLiteral("hls"));
        QCOMPARE(camera.sources.at(0).url, QUrl(kHls));
        QCOMPARE(spec.presentation, Presentation::Passive);
        QCOMPARE(spec.position, QStringLiteral("top_right"));
        QCOMPARE(spec.width, 0.28);
        // A camera takes the shape of its own picture unless the request fixes an aspect.
        QCOMPARE(spec.aspect, QStringLiteral("auto"));
        QCOMPARE(spec.margin, -1);
        QCOMPARE(spec.duration, 30);
        QCOMPARE(spec.priority, 50);
        QVERIFY(spec.muted);
        QVERIFY(spec.pauseMedia);
        QVERIFY(spec.expandable);
        QCOMPARE(spec.animation, QStringLiteral("fade"));
        QVERIFY(!result.request.needsResolve);
        QVERIFY(result.request.arguments.contains(QStringLiteral("content")));
        QVERIFY(!result.request.arguments.contains(QStringLiteral("id")));
    }

    void cameraAspect() {
        ParseResult result =
            parse(show(cameraContent(), {{QStringLiteral("aspect"), QStringLiteral("16:9")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.aspect, QStringLiteral("16:9"));
        result = parse(show(QJsonObject{{QStringLiteral("type"), QStringLiteral("image")},
                                        {QStringLiteral("url"), kHa + QStringLiteral("/i.jpg")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.aspect, QStringLiteral("16:9"));
        QJsonObject camera = cameraContent();
        camera.remove(QStringLiteral("type"));
        result = parse(open(QStringLiteral("camera"), camera));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.aspect, QStringLiteral("auto"));
        result = parse(open(QStringLiteral("image"),
                            QJsonObject{{QStringLiteral("url"), kHa + QStringLiteral("/i.jpg")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.aspect, QStringLiteral("16:9"));
    }

    // An automation names "the doorbell overlay" by the key it showed it with.
    void targetsByKey_data() {
        QTest::addColumn<QString>("command");
        QTest::newRow("expand") << "expand";
        QTest::newRow("minimize") << "minimize";
        QTest::newRow("dismiss") << "dismiss";
    }

    void targetsByKey() {
        QFETCH(QString, command);
        const ParseContext context{{kHa}, &m_registry};
        ParseResult result = parseRequest(
            QStringLiteral(R"({"id":"a","command":"%1","key":"doorbell"})").arg(command).toUtf8(), context);
        QVERIFY(!result.error);
        QCOMPARE(result.request.key, QStringLiteral("doorbell"));
        QVERIFY(result.request.overlayId.isEmpty());

        result =
            parseRequest(QStringLiteral(R"({"id":"a","command":"%1","key":"doorbell","overlay_id":"g-1"})")
                             .arg(command)
                             .toUtf8(),
                         context);
        QCOMPARE(result.error->code, ErrorCode::InvalidRequest);
        QCOMPARE(result.error->message, QStringLiteral("key cannot go with overlay_id"));

        for (const QByteArray &bad : {QByteArray(R"("Door")"), QByteArray(R"("")"), QByteArray("1"),
                                      QByteArray("\"") + QByteArray(65, 'a') + QByteArray("\"")}) {
            result = parseRequest(QStringLiteral(R"({"id":"a","command":"%1","key":%2})")
                                      .arg(command, QString::fromUtf8(bad))
                                      .toUtf8(),
                                  context);
            QVERIFY2(result.error && result.error->code == ErrorCode::InvalidRequest, bad.constData());
        }
    }

    void keyIsNotForToggle() {
        const ParseResult result = parseRequest(R"({"id":"a","command":"toggle","key":"doorbell"})",
                                                ParseContext{{kHa}, &m_registry});
        QCOMPARE(result.error->code, ErrorCode::InvalidRequest);
    }

    void showDefaultsComeFromTheSettings() {
        ParseContext context{{kHa}, &m_registry};
        context.defaultPosition = QStringLiteral("bottom_left");
        context.defaultDuration = 0;
        context.defaultPauseMedia = false;
        ParseResult result = parseRequest(json(show(cameraContent())), context);
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.position, QStringLiteral("bottom_left"));
        QCOMPARE(result.request.show.duration, 0);
        QVERIFY(!result.request.show.pauseMedia);
        // What the request says wins.
        result =
            parseRequest(json(show(cameraContent(), {{QStringLiteral("position"), QStringLiteral("center")},
                                                     {QStringLiteral("duration"), 5},
                                                     {QStringLiteral("pause_media"), true}})),
                         context);
        QCOMPARE(result.request.show.position, QStringLiteral("center"));
        QCOMPARE(result.request.show.duration, 5);
        QVERIFY(result.request.show.pauseMedia);
        // An experience keeps its own placement and policy.
        result = parseRequest(json(open(QStringLiteral("tv-controls"))), context);
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.position, QStringLiteral("center"));
        QCOMPARE(result.request.show.duration, 0);
    }

    void showEveryOption() {
        const QJsonObject extra{{QStringLiteral("presentation"), QStringLiteral("fullscreen")},
                                {QStringLiteral("position"), QStringLiteral("bottom_left")},
                                {QStringLiteral("width"), 0.5},
                                {QStringLiteral("aspect"), QStringLiteral("4:3")},
                                {QStringLiteral("margin"), 40},
                                {QStringLiteral("radius"), 0},
                                {QStringLiteral("opacity"), 0.2},
                                {QStringLiteral("duration"), 0},
                                {QStringLiteral("priority"), 100},
                                {QStringLiteral("muted"), false},
                                {QStringLiteral("pause_media"), true},
                                {QStringLiteral("expandable"), false},
                                {QStringLiteral("animation"), QStringLiteral("slide")},
                                {QStringLiteral("key"), QStringLiteral("door.bell-1_x")}};
        const ParseResult result = parse(show(cameraContent(), extra));
        QVERIFY(!result.error);
        const ShowSpec &spec = result.request.show;
        QCOMPARE(spec.presentation, Presentation::Fullscreen);
        QCOMPARE(spec.position, QStringLiteral("bottom_left"));
        QCOMPARE(spec.width, 0.5);
        QCOMPARE(spec.aspect, QStringLiteral("4:3"));
        QCOMPARE(spec.margin, 40);
        QCOMPARE(spec.radius, 0);
        QCOMPARE(spec.opacity, 0.2);
        QCOMPARE(spec.duration, 0);
        QCOMPARE(spec.priority, 100);
        QVERIFY(!spec.muted);
        QVERIFY(spec.pauseMedia);
        QVERIFY(!spec.expandable);
        QCOMPARE(spec.animation, QStringLiteral("slide"));
        QCOMPARE(spec.key, QStringLiteral("door.bell-1_x"));
    }

    void cameraByEntityOnlyNeedsResolving() {
        const QJsonObject content{{QStringLiteral("type"), QStringLiteral("camera")},
                                  {QStringLiteral("entity"), QStringLiteral("camera.garage")}};
        const ParseResult result = parse(show(content));
        QVERIFY(!result.error);
        QVERIFY(result.request.needsResolve);
        QVERIFY(result.request.show.content.cameras.first().sources.isEmpty());
        QCOMPARE(result.request.show.content.cameras.first().snapshotInterval, 5);
    }

    void textContentDefaultsToAutoAspect() {
        ParseResult result = parse(show(notification()));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.aspect, QStringLiteral("auto"));
        QCOMPARE(result.request.show.content.title, QStringLiteral("Hi"));

        QJsonObject full = notification();
        full.insert(QStringLiteral("message"), QString(500, QLatin1Char('m')));
        full.insert(QStringLiteral("icon"), QStringLiteral("dialog-information"));
        result = parse(show(full));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.message.size(), 500);
        QCOMPARE(result.request.show.content.icon, QStringLiteral("dialog-information"));
    }

    void showCardParses() {
        const ParseResult result = parse(show(card()));
        QVERIFY(!result.error);
        const Content &content = result.request.show.content;
        QCOMPARE(content.type, QStringLiteral("card"));
        QCOMPARE(content.title, QStringLiteral("Films"));
        QVERIFY(content.card.layout == CardLayout::List);
        QCOMPARE(content.card.title, QStringLiteral("Films"));
        QCOMPARE(content.card.items.size(), 1);
        QCOMPARE(content.card.items.first().label, QStringLiteral("Alien"));
        QCOMPARE(content.card.items.first().ref, QString(22, u'r'));
        QCOMPARE(content.card.expires, 60);
        QVERIFY(!result.request.needsResolve);
        // A card is as tall as its content, like other text.
        QCOMPARE(result.request.show.aspect, QStringLiteral("auto"));

        const auto code = [this](const QJsonObject &changes) {
            return errorCodeName(parse(show(card(changes))).error->code);
        };
        QCOMPARE(code({{QStringLiteral("mood"), 1}}), QStringLiteral("invalid_request"));
        QCOMPARE(code({{QStringLiteral("schema"), 2}}), QStringLiteral("unsupported"));
        QCOMPARE(code({{QStringLiteral("layout"), QStringLiteral("table")}}), QStringLiteral("unsupported"));
    }

    // Numbers no double holds, and nesting without end: refused, never an error of another kind.
    void cardsThatCannotBeMeasured_data() {
        QTest::addColumn<QByteArray>("field");
        QTest::newRow("huge page_size") << "\"page_size\":1" + QByteArray(400, '0');
        QTest::newRow("huge negative page_size") << "\"page_size\":-1" + QByteArray(5000, '0');
        QTest::newRow("huge exponent") << QByteArray("\"expires\":1e999");
        QTest::newRow("nested too deeply") << "\"summary\":" + QByteArray(3000, '[') + QByteArray(3000, ']');
        QTest::newRow("nested") << "\"summary\":" + QByteArray(500, '[') + QByteArray(500, ']');
        QTest::newRow("half a character") << QByteArray(R"("summary":"a\ud800b")");
        QTest::newRow("half a character in a key") << QByteArray(R"("a\ud800b":1)");
    }

    void cardsThatCannotBeMeasured() {
        QFETCH(QByteArray, field);
        const QByteArray text = R"({"id":"r1","command":"show","content":{"type":"card","schema":1,)"
                                R"("layout":"text","title":"t","items":[{"text":"x"}],)" +
                                field + "}}";
        const ParseResult result = parseRequest(text, ParseContext{{kHa}, &m_registry});
        QVERIFY(result.error);
        QCOMPARE(errorCodeName(result.error->code), QStringLiteral("invalid_request"));
    }

    void expiresShortensDuration() {
        const auto duration = [this](int asked) {
            return parse(show(card(), {{QStringLiteral("duration"), asked}})).request.show.duration;
        };
        QCOMPARE(duration(300), 60);
        QCOMPARE(duration(60), 60);
        QCOMPARE(duration(20), 20);
        // The default duration counts like one that was asked for.
        QCOMPARE(parse(show(card())).request.show.duration, 30);
        QCOMPARE(parse(show(card({{QStringLiteral("expires"), 5}}))).request.show.duration, 5);
    }

    void durationZeroWithExpiresUsesExpires() {
        const QJsonObject forever{{QStringLiteral("duration"), 0}};
        QCOMPARE(parse(show(card(), forever)).request.show.duration, 60);
        QJsonObject plain =
            card({{QStringLiteral("items"),
                   QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("Alien")}}}}});
        plain.remove(QStringLiteral("expires"));
        const ParseResult result = parse(show(plain, forever));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.duration, 0);
    }

    void cardIsNotAnExperience() {
        const QString id = QStringLiteral("card");
        QCOMPARE(errorCodeName(parse(open(id, card())).error->code), QStringLiteral("not_found"));
        const ParseResult shown = parse(show({{QStringLiteral("type"), QStringLiteral("experience")},
                                              {QStringLiteral("experience"), id},
                                              {QStringLiteral("params"), card()}}));
        QCOMPARE(errorCodeName(shown.error->code), QStringLiteral("not_found"));
    }

    // A reference is for the bridge only: the state and the events name the card, not its refs.
    void refsStayOutOfStateAndEvents() {
        const QString ref(22, u'r');
        const QJsonObject action{{QStringLiteral("label"), QStringLiteral("Play")},
                                 {QStringLiteral("ref"), ref}};
        const ShowSpec spec =
            parse(show(card({{QStringLiteral("actions"), QJsonArray{action}}}))).request.show;
        Engine engine([] { return qint64(0); }, QStringLiteral("g"));
        QVERIFY(!engine.show(spec, Origin::Automation).error);
        const QJsonObject active = engine.stateJson().value(QStringLiteral("active")).toObject();
        QCOMPARE(active.value(QStringLiteral("content_type")).toString(), QStringLiteral("card"));
        QCOMPARE(active.value(QStringLiteral("title")).toString(), QStringLiteral("Films"));
        QVERIFY(!json(engine.stateJson()).contains(ref.toUtf8()));
        const QJsonObject event = overlayEvent(QStringLiteral("shown"), *engine.active(), QString());
        QVERIFY(!json(event).contains(ref.toUtf8()));
        // Private like any other text: nothing of it while the session is locked.
        QVERIFY(engine.setLocked(true));
        QVERIFY(engine.show(spec, Origin::Automation).error->code == ErrorCode::Locked);
    }

    void controlCharactersRejected_data() {
        QTest::addColumn<QJsonObject>("content");
        QTest::addColumn<bool>("accepted");
        auto note = [](const QString &key, const QString &value) {
            QJsonObject n = notification();
            n.insert(key, value);
            return n;
        };
        auto sensor = [](const QString &key, const QString &value) {
            QJsonObject item{{QStringLiteral("label"), QStringLiteral("l")},
                             {QStringLiteral("value"), QStringLiteral("v")}};
            item.insert(key, value);
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("sensor")},
                               {QStringLiteral("title"), QStringLiteral("S")},
                               {QStringLiteral("items"), QJsonArray{item}}};
        };
        QTest::newRow("title bell") << note(QStringLiteral("title"), QStringLiteral("a\x07"
                                                                                    "b"))
                                    << false;
        QTest::newRow("title newline") << note(QStringLiteral("title"), QStringLiteral("a\nb")) << false;
        QTest::newRow("label newline") << sensor(QStringLiteral("label"), QStringLiteral("a\nb")) << false;
        QTest::newRow("value delete") << sensor(QStringLiteral("value"), QStringLiteral("a\x7f"
                                                                                        "b"))
                                      << false;
        QTest::newRow("unit nul") << sensor(QStringLiteral("unit"), QString(QChar(0))) << false;
        QTest::newRow("unit empty") << sensor(QStringLiteral("unit"), QString()) << false;
        QTest::newRow("message tab") << note(QStringLiteral("message"), QStringLiteral("a\tb")) << false;
        QTest::newRow("message newline") << note(QStringLiteral("message"), QStringLiteral("a\nb")) << true;
        QTest::newRow("rich text is just text")
            << note(QStringLiteral("title"), QStringLiteral("<img src=x>")) << true;
    }

    void controlCharactersRejected() {
        QFETCH(QJsonObject, content);
        QFETCH(bool, accepted);
        const ParseResult result = parse(show(content));
        QCOMPARE(!result.error, accepted);
        if (!accepted)
            QCOMPARE(result.error->code, ErrorCode::InvalidRequest);
    }

    void sensorContent() {
        const QJsonObject content{
            {QStringLiteral("type"), QStringLiteral("sensor")},
            {QStringLiteral("title"), QStringLiteral("Climate")},
            {QStringLiteral("items"),
             QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("Inside")},
                                    {QStringLiteral("value"), QStringLiteral("21.5")},
                                    {QStringLiteral("unit"), QStringLiteral("°C")}},
                        QJsonObject{{QStringLiteral("label"), QStringLiteral("Door")},
                                    {QStringLiteral("value"), QStringLiteral("open")}}}}};
        const ParseResult result = parse(show(content));
        QVERIFY(!result.error);
        const Content &parsed = result.request.show.content;
        QCOMPARE(parsed.items.size(), 2);
        QCOMPARE(parsed.items.at(0).unit, QStringLiteral("°C"));
        QCOMPARE(parsed.items.at(1).value, QStringLiteral("open"));
        QVERIFY(parsed.items.at(1).unit.isEmpty());
    }

    void contractBounds() {
        // Contracts, section 1: a component is never stricter than these.
        const QJsonObject sensor{
            {QStringLiteral("type"), QStringLiteral("sensor")},
            {QStringLiteral("title"), QStringLiteral("S")},
            {QStringLiteral("items"), QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("t")},
                                                             {QStringLiteral("value"), 21.5}}}}};
        ParseResult result = parse(show(sensor));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.items.first().value, QStringLiteral("21.5"));

        QJsonObject camera = cameraContent();
        camera.insert(QStringLiteral("entity"), QStringLiteral("camera.") + QString(255, QLatin1Char('a')));
        QVERIFY(!parse(show(camera)).error);

        QJsonObject note = notification();
        note.insert(QStringLiteral("icon"), QString(128, QLatin1Char('i')));
        QVERIFY(!parse(show(note)).error);
    }

    void imageAndVideo() {
        for (const QString &type : {QStringLiteral("image"), QStringLiteral("video")}) {
            const QJsonObject content{{QStringLiteral("type"), type},
                                      {QStringLiteral("url"), kHa + QStringLiteral("/local/a.jpg")},
                                      {QStringLiteral("title"), QStringLiteral("T")}};
            const ParseResult result = parse(show(content));
            QVERIFY(!result.error);
            QCOMPARE(result.request.show.content.type, type);
            QCOMPARE(result.request.show.content.url, QUrl(kHa + QStringLiteral("/local/a.jpg")));
            QCOMPARE(result.request.show.content.title, QStringLiteral("T"));
        }
    }

    void contentRejections_data() {
        QTest::addColumn<QJsonObject>("request");
        QTest::addColumn<QString>("code");

        auto without = [](QJsonObject object, const QString &key) {
            object.remove(key);
            return object;
        };
        auto with = [](QJsonObject object, const QString &key, const QJsonValue &value) {
            object.insert(key, value);
            return object;
        };
        const QJsonObject camera = cameraContent();
        const QJsonObject image{{QStringLiteral("type"), QStringLiteral("image")},
                                {QStringLiteral("url"), kHa + QStringLiteral("/a.png")}};

        QTest::newRow("content missing") << QJsonObject{{QStringLiteral("id"), QStringLiteral("r1")},
                                                        {QStringLiteral("command"), QStringLiteral("show")}}
                                         << "invalid_request";
        QTest::newRow("content not object")
            << with(show({}), QStringLiteral("content"), 3) << "invalid_request";
        QTest::newRow("type unknown")
            << show({{QStringLiteral("type"), QStringLiteral("web")}}) << "invalid_request";
        QTest::newRow("type missing")
            << show({{QStringLiteral("title"), QStringLiteral("x")}}) << "invalid_request";
        QTest::newRow("camera no entity")
            << show(without(camera, QStringLiteral("entity"))) << "invalid_request";
        QTest::newRow("camera bad entity")
            << show(with(camera, QStringLiteral("entity"), QStringLiteral("light.kitchen")))
            << "invalid_request";
        QTest::newRow("camera entity with space")
            << show(with(camera, QStringLiteral("entity"), QStringLiteral("camera.a b")))
            << "invalid_request";
        QTest::newRow("camera unknown field")
            << show(with(camera, QStringLiteral("x"), 1)) << "invalid_request";
        QTest::newRow("camera empty sources")
            << show(with(camera, QStringLiteral("sources"), QJsonArray())) << "invalid_request";
        QTest::newRow("camera sources not list")
            << show(with(camera, QStringLiteral("sources"), 1)) << "invalid_request";
        QTest::newRow("camera source not object")
            << show(with(camera, QStringLiteral("sources"), QJsonArray{1})) << "invalid_request";
        QTest::newRow("camera source bad kind")
            << show(with(camera, QStringLiteral("sources"),
                         QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("rtsp")},
                                                {QStringLiteral("url"), kHls}}}))
            << "invalid_request";
        QTest::newRow("camera source no kind")
            << show(with(camera, QStringLiteral("sources"),
                         QJsonArray{QJsonObject{{QStringLiteral("url"), kHls}}}))
            << "invalid_request";
        QTest::newRow("camera source extra field")
            << show(with(camera, QStringLiteral("sources"),
                         QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("hls")},
                                                {QStringLiteral("url"), kHls},
                                                {QStringLiteral("headers"), QJsonObject()}}}))
            << "invalid_request";
        QTest::newRow("camera source untrusted")
            << show(with(camera, QStringLiteral("sources"),
                         QJsonArray{
                             QJsonObject{{QStringLiteral("kind"), QStringLiteral("hls")},
                                         {QStringLiteral("url"), QStringLiteral("https://evil.example/x")}}}))
            << "untrusted";
        QTest::newRow("snapshot interval 0")
            << show(with(camera, QStringLiteral("snapshot_interval"), 0)) << "invalid_request";
        QTest::newRow("snapshot interval 61")
            << show(with(camera, QStringLiteral("snapshot_interval"), 61)) << "invalid_request";
        QTest::newRow("snapshot interval fraction")
            << show(with(camera, QStringLiteral("snapshot_interval"), 2.5)) << "invalid_request";
        QTest::newRow("title empty") << show(with(camera, QStringLiteral("title"), QString()))
                                     << "invalid_request";
        QTest::newRow("title not string")
            << show(with(camera, QStringLiteral("title"), 1)) << "invalid_request";
        QTest::newRow("image no url") << show(without(image, QStringLiteral("url"))) << "invalid_request";
        QTest::newRow("image file url")
            << show(with(image, QStringLiteral("url"), QStringLiteral("file:///etc/passwd")))
            << "invalid_request";
        QTest::newRow("image user info")
            << show(with(image, QStringLiteral("url"), QStringLiteral("https://u:p@ha.local:8123/a.png")))
            << "invalid_request";
        QTest::newRow("image other port")
            << show(with(image, QStringLiteral("url"), QStringLiteral("https://ha.local/a"))) << "untrusted";
        QTest::newRow("image extra") << show(with(image, QStringLiteral("muted"), true)) << "invalid_request";
        QTest::newRow("notification no title")
            << show({{QStringLiteral("type"), QStringLiteral("notification")}}) << "invalid_request";
        QTest::newRow("notification empty message")
            << show(with(notification(), QStringLiteral("message"), QString())) << "invalid_request";
        QTest::newRow("notification long message")
            << show(with(notification(), QStringLiteral("message"), QString(501, QLatin1Char('m'))))
            << "invalid_request";
        QTest::newRow("notification icon path")
            << show(with(notification(), QStringLiteral("icon"), QStringLiteral("/usr/share/icon.png")))
            << "invalid_request";
        QTest::newRow("notification unknown")
            << show(with(notification(), QStringLiteral("url"), kHa)) << "invalid_request";
        const QJsonObject sensor{{QStringLiteral("type"), QStringLiteral("sensor")},
                                 {QStringLiteral("title"), QStringLiteral("S")}};
        QTest::newRow("sensor no items") << show(sensor) << "invalid_request";
        QTest::newRow("sensor nine items")
            << show(with(sensor, QStringLiteral("items"),
                         QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("a")},
                                                {QStringLiteral("value"), QStringLiteral("b")}},
                                    1, 2, 3, 4, 5, 6, 7, 8}))
            << "invalid_request";
        QTest::newRow("sensor item not object")
            << show(with(sensor, QStringLiteral("items"), QJsonArray{1})) << "invalid_request";
        QTest::newRow("sensor boolean value")
            << show(with(sensor, QStringLiteral("items"),
                         QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("a")},
                                                {QStringLiteral("value"), true}}}))
            << "invalid_request";
        QTest::newRow("camera entity too long")
            << show(with(camera, QStringLiteral("entity"),
                         QStringLiteral("camera.") + QString(256, QLatin1Char('a'))))
            << "invalid_request";
        QTest::newRow("sensor item unknown")
            << show(with(sensor, QStringLiteral("items"),
                         QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("a")},
                                                {QStringLiteral("value"), QStringLiteral("b")},
                                                {QStringLiteral("icon"), QStringLiteral("c")}}}))
            << "invalid_request";
        QTest::newRow("experience unknown") << show({{QStringLiteral("type"), QStringLiteral("experience")},
                                                     {QStringLiteral("experience"), QStringLiteral("nope")}})
                                            << "not_found";
        QTest::newRow("experience missing id")
            << show({{QStringLiteral("type"), QStringLiteral("experience")}}) << "invalid_request";
        QTest::newRow("experience extra")
            << show({{QStringLiteral("type"), QStringLiteral("experience")},
                     {QStringLiteral("experience"), QStringLiteral("tv-controls")},
                     {QStringLiteral("x"), 1}})
            << "invalid_request";
        QTest::newRow("experience passive not supported")
            << show({{QStringLiteral("type"), QStringLiteral("experience")},
                     {QStringLiteral("experience"), QStringLiteral("tv-controls")}})
            << "invalid_request";
    }

    void contentRejections() {
        QFETCH(QJsonObject, request);
        QFETCH(QString, code);
        const ParseResult result = parse(request);
        QVERIFY(result.error);
        QCOMPARE(errorCodeName(result.error->code), code);
        QCOMPARE(result.id, QStringLiteral("r1"));
    }

    void optionRejections_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::newRow("presentation") << "presentation" << QJsonValue(QStringLiteral("big"));
        QTest::newRow("position") << "position" << QJsonValue(QStringLiteral("middle"));
        QTest::newRow("width low") << "width" << QJsonValue(0.09);
        QTest::newRow("width high") << "width" << QJsonValue(1.01);
        QTest::newRow("width string") << "width" << QJsonValue(QStringLiteral("0.5"));
        QTest::newRow("aspect") << "aspect" << QJsonValue(QStringLiteral("21:9"));
        QTest::newRow("margin") << "margin" << QJsonValue(401);
        QTest::newRow("margin negative") << "margin" << QJsonValue(-1);
        QTest::newRow("radius") << "radius" << QJsonValue(65);
        QTest::newRow("opacity") << "opacity" << QJsonValue(0.1);
        QTest::newRow("duration") << "duration" << QJsonValue(3601);
        QTest::newRow("duration bool") << "duration" << QJsonValue(true);
        QTest::newRow("priority") << "priority" << QJsonValue(101);
        QTest::newRow("muted") << "muted" << QJsonValue(QStringLiteral("yes"));
        QTest::newRow("pause_media") << "pause_media" << QJsonValue(1);
        QTest::newRow("expandable") << "expandable" << QJsonValue(0);
        QTest::newRow("animation") << "animation" << QJsonValue(QStringLiteral("spin"));
        QTest::newRow("key upper") << "key" << QJsonValue(QStringLiteral("Door"));
        QTest::newRow("key long") << "key" << QJsonValue(QString(65, QLatin1Char('k')));
        QTest::newRow("key empty") << "key" << QJsonValue(QString());
        QTest::newRow("unknown") << "colour" << QJsonValue(QStringLiteral("red"));
    }

    void optionRejections() {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        const ParseResult result = parse(show(notification(), {{key, value}}));
        QVERIFY(result.error);
        QCOMPARE(result.error->code, ErrorCode::InvalidRequest);
    }

    void openExperiences() {
        ParseResult result = parse(open(QStringLiteral("tv-controls")));
        QVERIFY(!result.error);
        QCOMPARE(result.request.command, Command::Open);
        const ShowSpec &spec = result.request.show;
        QCOMPARE(spec.content.experience, QStringLiteral("tv-controls"));
        QCOMPARE(spec.content.type, QStringLiteral("tv-controls"));
        QCOMPARE(spec.presentation, Presentation::Fullscreen);
        QCOMPARE(spec.duration, 0);
        QVERIFY(!spec.pauseMedia);

        result = parse(open(QStringLiteral("tv-controls"), QJsonObject(),
                            {{QStringLiteral("presentation"), QStringLiteral("interactive")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.presentation, Presentation::Interactive);

        QJsonObject camera = cameraContent();
        camera.remove(QStringLiteral("type"));
        result = parse(open(QStringLiteral("camera"), camera));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.type, QStringLiteral("camera"));
        QCOMPARE(result.request.show.content.title, QStringLiteral("Front door"));
        QVERIFY(result.request.show.pauseMedia);
        QVERIFY(result.request.show.muted);

        result = parse(open(QStringLiteral("camera"),
                            QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.a")}},
                            {{QStringLiteral("pause_media"), false}}));
        QVERIFY(!result.error);
        QVERIFY(!result.request.show.pauseMedia);
        QVERIFY(result.request.needsResolve);

        result = parse(open(QStringLiteral("video"),
                            QJsonObject{{QStringLiteral("url"), kHa + QStringLiteral("/v.mp4")}}));
        QVERIFY(!result.error);
        QVERIFY(result.request.show.pauseMedia);
        QVERIFY(!result.request.show.muted);

        result = parse(open(QStringLiteral("image"),
                            QJsonObject{{QStringLiteral("url"), kHa + QStringLiteral("/i.jpg")}},
                            {{QStringLiteral("presentation"), QStringLiteral("passive")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.presentation, Presentation::Passive);
    }

    void openCamerasGrid() {
        QJsonArray cameras;
        for (int i = 0; i < 3; ++i)
            cameras.append(QJsonObject{{QStringLiteral("entity"), QStringLiteral("camera.c%1").arg(i)}});
        ParseResult result =
            parse(open(QStringLiteral("cameras"), QJsonObject{{QStringLiteral("cameras"), cameras}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.cameras.size(), 3);
        QVERIFY(result.request.needsResolve);

        const QJsonArray one{cameras.first()};
        result = parse(open(QStringLiteral("cameras"), QJsonObject{{QStringLiteral("cameras"), one}}));
        QVERIFY(result.error);

        QJsonArray seven = cameras;
        for (int i = 0; i < 4; ++i)
            seven.append(cameras.first());
        result = parse(open(QStringLiteral("cameras"), QJsonObject{{QStringLiteral("cameras"), seven}}));
        QVERIFY(result.error);

        result = parse(open(QStringLiteral("cameras"),
                            QJsonObject{{QStringLiteral("cameras"), QJsonArray{cameras.first(), 1}}}));
        QVERIFY(result.error);
        QCOMPARE(result.error->message, QStringLiteral("params.cameras must be an object"));

        const QJsonArray bad{cameras.first(), QJsonObject{{QStringLiteral("entity"), QStringLiteral("x")}}};
        result = parse(open(QStringLiteral("cameras"), QJsonObject{{QStringLiteral("cameras"), bad}}));
        QVERIFY(result.error);
        QCOMPARE(result.error->code, ErrorCode::InvalidRequest);

        result = parse(open(QStringLiteral("cameras"), QJsonObject{{QStringLiteral("cameras"), cameras},
                                                                   {QStringLiteral("layout"), 1}}));
        QVERIFY(result.error);
    }

    // Content compares field by field, lists included (an experience is not opened twice).
    void contentEquality() {
        Content a;
        a.cameras = {{QStringLiteral("camera.a"),
                      QStringLiteral("A"),
                      {{QStringLiteral("hls"), QUrl(QStringLiteral("https://ha.local/a.m3u8"))}},
                      5}};
        a.items = {{QStringLiteral("Temperature"), QStringLiteral("21"), QStringLiteral("°C")}};
        a.weather.hours = {{QStringLiteral("10:00"), QStringLiteral("sunny"), 1}};
        Content b = a;
        QVERIFY(a == b);
        b.cameras[0].sources[0].url = QUrl(QStringLiteral("https://ha.local/b.m3u8"));
        QVERIFY(!(a == b));
        b = a;
        b.cameras[0].snapshotInterval = 6;
        QVERIFY(!(a == b));
        b = a;
        b.items[0].unit = QStringLiteral("K");
        QVERIFY(!(a == b));
        b = a;
        b.weather.hours[0].temperature = 2;
        QVERIFY(!(a == b));
        b = a;
        b.endsAt = 1;
        QVERIFY(!(a == b));
        b = a;
        b.card.items = {CardItem()};
        QVERIFY(!(a == b));
    }

    void openTimer() {
        ParseResult result = parse(open(QStringLiteral("timer"), timerParams()));
        QVERIFY2(!result.error, qPrintable(result.error ? result.error->message : QString()));
        const Content &content = result.request.show.content;
        QCOMPARE(content.type, QStringLiteral("timer"));
        QCOMPARE(content.experience, QStringLiteral("timer"));
        QCOMPARE(content.endsAt, 1765280000.5);
        QCOMPARE(content.timerDuration, 300);
        QCOMPARE(content.title, QString());
        QCOMPARE(result.request.show.presentation, Presentation::Fullscreen);
        QVERIFY(result.request.show.pauseMedia);
        QCOMPARE(result.request.show.duration, 0);

        result = parse(open(QStringLiteral("timer"),
                            timerParams({{QStringLiteral("label"), QStringLiteral("Pasta")},
                                         {QStringLiteral("duration"), 86400},
                                         {QStringLiteral("ends_at"), 0}}),
                            {{QStringLiteral("presentation"), QStringLiteral("interactive")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.title, QStringLiteral("Pasta"));
        QCOMPARE(result.request.show.content.timerDuration, 86400);
        QCOMPARE(result.request.show.presentation, Presentation::Interactive);

        // The same card as content of a show.
        result = parse(show({{QStringLiteral("type"), QStringLiteral("experience")},
                             {QStringLiteral("experience"), QStringLiteral("timer")},
                             {QStringLiteral("params"), timerParams()}},
                            {{QStringLiteral("presentation"), QStringLiteral("interactive")}}));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.timerDuration, 300);
    }

    void openWeather() {
        const QJsonArray hours{hour(QStringLiteral("00:00")), hour(QStringLiteral("23:59"))};
        ParseResult result = parse(open(QStringLiteral("weather"),
                                        weatherParams({{QStringLiteral("title"), QStringLiteral("Home")},
                                                       {QStringLiteral("hours"), hours}}),
                                        {{QStringLiteral("presentation"), QStringLiteral("interactive")}}));
        QVERIFY2(!result.error, qPrintable(result.error ? result.error->message : QString()));
        const Content &content = result.request.show.content;
        QCOMPARE(content.type, QStringLiteral("weather"));
        QCOMPARE(content.title, QStringLiteral("Home"));
        QCOMPARE(content.weather.condition, QStringLiteral("partlycloudy"));
        QCOMPARE(content.weather.temperature, 21.5);
        QCOMPARE(content.weather.unit, QStringLiteral("°C"));
        QCOMPARE(content.weather.hours.size(), 2);
        QCOMPARE(content.weather.hours.at(1),
                 (WeatherHour{QStringLiteral("23:59"), QStringLiteral("rainy"), -3}));
        QCOMPARE(result.request.show.presentation, Presentation::Interactive);

        // No title, no hours, an empty list of hours, eight hours.
        QVERIFY(!parse(open(QStringLiteral("weather"), weatherParams())).error);
        QVERIFY(
            !parse(open(QStringLiteral("weather"), weatherParams({{QStringLiteral("hours"), QJsonArray()}})))
                 .error);
        QJsonArray eight;
        for (int i = 0; i < 8; ++i)
            eight.append(hour(QStringLiteral("1%1:00").arg(i)));
        result = parse(open(QStringLiteral("weather"), weatherParams({{QStringLiteral("hours"), eight}})));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.weather.hours.size(), 8);
    }

    void timerAndWeatherRejections_data() {
        QTest::addColumn<QJsonObject>("request");
        const auto timer = [](const QJsonObject &params) { return open(QStringLiteral("timer"), params); };
        const auto weather = [](const QJsonObject &params) {
            return open(QStringLiteral("weather"), params);
        };
        QTest::newRow("timer no params") << open(QStringLiteral("timer"));
        QTest::newRow("timer no ends_at") << timer({{QStringLiteral("duration"), 5}});
        QTest::newRow("timer no duration") << timer({{QStringLiteral("ends_at"), 5}});
        QTest::newRow("timer ends_at bool") << timer(timerParams({{QStringLiteral("ends_at"), true}}));
        QTest::newRow("timer ends_at text")
            << timer(timerParams({{QStringLiteral("ends_at"), QStringLiteral("5")}}));
        QTest::newRow("timer ends_at negative") << timer(timerParams({{QStringLiteral("ends_at"), -1}}));
        QTest::newRow("timer ends_at past 9999") << timer(timerParams({{QStringLiteral("ends_at"), 3e11}}));
        QTest::newRow("timer duration 0") << timer(timerParams({{QStringLiteral("duration"), 0}}));
        QTest::newRow("timer duration a day and a second")
            << timer(timerParams({{QStringLiteral("duration"), 86401}}));
        QTest::newRow("timer duration fraction") << timer(timerParams({{QStringLiteral("duration"), 1.5}}));
        QTest::newRow("timer duration bool") << timer(timerParams({{QStringLiteral("duration"), true}}));
        QTest::newRow("timer label empty") << timer(timerParams({{QStringLiteral("label"), QString()}}));
        QTest::newRow("timer label long")
            << timer(timerParams({{QStringLiteral("label"), QString(201, QLatin1Char('a'))}}));
        QTest::newRow("timer label number") << timer(timerParams({{QStringLiteral("label"), 4}}));
        QTest::newRow("timer label control")
            << timer(timerParams({{QStringLiteral("label"), QStringLiteral("a\nb")}}));
        QTest::newRow("timer unknown key")
            << timer(timerParams({{QStringLiteral("title"), QStringLiteral("x")}}));
        QTest::newRow("timer passive") << open(QStringLiteral("timer"), timerParams(),
                                               {{QStringLiteral("presentation"), QStringLiteral("passive")}});

        QTest::newRow("weather no params") << open(QStringLiteral("weather"));
        QTest::newRow("weather no current") << weather({{QStringLiteral("title"), QStringLiteral("x")}});
        QTest::newRow("weather current not object") << weather({{QStringLiteral("current"), 4}});
        QTest::newRow("weather title empty")
            << weather(weatherParams({{QStringLiteral("title"), QString()}}));
        QTest::newRow("weather title long")
            << weather(weatherParams({{QStringLiteral("title"), QString(201, QLatin1Char('a'))}}));
        QTest::newRow("weather unknown key")
            << weather(weatherParams({{QStringLiteral("unit"), QStringLiteral("C")}}));
        QTest::newRow("current condition upper") << weather(
            {{QStringLiteral("current"), current({{QStringLiteral("condition"), QStringLiteral("Sunny")}})}});
        QTest::newRow("current condition long")
            << weather({{QStringLiteral("current"),
                         current({{QStringLiteral("condition"), QString(33, QLatin1Char('a'))}})}});
        QTest::newRow("current condition digits") << weather(
            {{QStringLiteral("current"), current({{QStringLiteral("condition"), QStringLiteral("rain2")}})}});
        QTest::newRow("current temperature bool")
            << weather({{QStringLiteral("current"), current({{QStringLiteral("temperature"), true}})}});
        QTest::newRow("current temperature text") << weather(
            {{QStringLiteral("current"), current({{QStringLiteral("temperature"), QStringLiteral("21")}})}});
        QTest::newRow("current temperature missing") << weather(
            {{QStringLiteral("current"), QJsonObject{{QStringLiteral("condition"), QStringLiteral("sunny")},
                                                     {QStringLiteral("unit"), QStringLiteral("C")}}}});
        QTest::newRow("current unit missing") << weather(
            {{QStringLiteral("current"), QJsonObject{{QStringLiteral("condition"), QStringLiteral("sunny")},
                                                     {QStringLiteral("temperature"), 1}}}});
        QTest::newRow("current unit long")
            << weather({{QStringLiteral("current"),
                         current({{QStringLiteral("unit"), QString(17, QLatin1Char('u'))}})}});
        QTest::newRow("current unknown key")
            << weather({{QStringLiteral("current"), current({{QStringLiteral("humidity"), 50}})}});
        QJsonArray nine;
        for (int i = 0; i < 9; ++i)
            nine.append(hour(QStringLiteral("10:00")));
        QTest::newRow("nine hours") << weather(weatherParams({{QStringLiteral("hours"), nine}}));
        QTest::newRow("hours not list")
            << weather(weatherParams({{QStringLiteral("hours"), hour(QStringLiteral("10:00"))}}));
        QTest::newRow("hour not object")
            << weather(weatherParams({{QStringLiteral("hours"), QJsonArray{4}}}));
        QTest::newRow("hour 24:00") << weather(
            weatherParams({{QStringLiteral("hours"), QJsonArray{hour(QStringLiteral("24:00"))}}}));
        QTest::newRow("hour 9:00") << weather(
            weatherParams({{QStringLiteral("hours"), QJsonArray{hour(QStringLiteral("9:00"))}}}));
        QTest::newRow("hour 10:60") << weather(
            weatherParams({{QStringLiteral("hours"), QJsonArray{hour(QStringLiteral("10:60"))}}}));
        QTest::newRow("hour condition") << weather(
            weatherParams({{QStringLiteral("hours"),
                            QJsonArray{hour(QStringLiteral("10:00"),
                                            {{QStringLiteral("condition"), QStringLiteral("a b")}})}}}));
        QTest::newRow("hour temperature bool") << weather(weatherParams(
            {{QStringLiteral("hours"),
              QJsonArray{hour(QStringLiteral("10:00"), {{QStringLiteral("temperature"), false}})}}}));
        QTest::newRow("hour unit") << weather(weatherParams(
            {{QStringLiteral("hours"),
              QJsonArray{hour(QStringLiteral("10:00"), {{QStringLiteral("unit"), QStringLiteral("C")}})}}}));
        QTest::newRow("weather passive")
            << open(QStringLiteral("weather"), weatherParams(),
                    {{QStringLiteral("presentation"), QStringLiteral("passive")}});
    }

    void timerAndWeatherRejections() {
        QFETCH(QJsonObject, request);
        const ParseResult result = parse(request);
        QVERIFY(result.error);
        QCOMPARE(result.error->code, ErrorCode::InvalidRequest);
    }

    // A number too large for a double is not a finite temperature.
    void infiniteTemperatureRejected() {
        const QByteArray text = R"({"id": "r1", "command": "open", "experience": "weather", "params":
            {"current": {"condition": "sunny", "temperature": 1e999, "unit": "C"}}})";
        const ParseResult result = parseRequest(text, ParseContext{{kHa}, &m_registry});
        QVERIFY(result.error);
    }

    void openRejections_data() {
        QTest::addColumn<QJsonObject>("request");
        QTest::addColumn<QString>("code");
        QTest::newRow("unknown experience") << open(QStringLiteral("browser")) << "not_found";
        QTest::newRow("experience id form") << open(QStringLiteral("no/such")) << "invalid_request";
        QTest::newRow("dashboard without web engine")
            << open(QStringLiteral("dashboard"), QJsonObject{{QStringLiteral("url"), kHa}}) << "unsupported";
        QTest::newRow("no experience") << QJsonObject{{QStringLiteral("id"), QStringLiteral("r1")},
                                                      {QStringLiteral("command"), QStringLiteral("open")}}
                                       << "invalid_request";
        QTest::newRow("params not object") << open(QStringLiteral("image"), 4) << "invalid_request";
        QTest::newRow("tv-controls params")
            << open(QStringLiteral("tv-controls"), QJsonObject{{QStringLiteral("a"), 1}})
            << "invalid_request";
        QTest::newRow("tv-controls passive")
            << open(QStringLiteral("tv-controls"), QJsonValue::Undefined,
                    {{QStringLiteral("presentation"), QStringLiteral("passive")}})
            << "invalid_request";
        QTest::newRow("tv-controls pause media") << open(QStringLiteral("tv-controls"), QJsonValue::Undefined,
                                                         {{QStringLiteral("pause_media"), true}})
                                                 << "invalid_request";
        QTest::newRow("image untrusted")
            << open(QStringLiteral("image"),
                    QJsonObject{{QStringLiteral("url"), QStringLiteral("http://x.org/a")}})
            << "untrusted";
        QTest::newRow("image url missing")
            << open(QStringLiteral("image"), QJsonObject()) << "invalid_request";
        QTest::newRow("camera params not object")
            << open(QStringLiteral("camera"), QJsonValue::Undefined) << "invalid_request";
        QTest::newRow("camera typed params")
            << open(QStringLiteral("camera"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("camera")},
                                {QStringLiteral("entity"), QStringLiteral("camera.a")}})
            << "invalid_request";
        QTest::newRow("unknown option")
            << open(QStringLiteral("tv-controls"), QJsonValue::Undefined, {{QStringLiteral("width"), 0.5}})
            << "invalid_request";
    }

    void openRejections() {
        QFETCH(QJsonObject, request);
        QFETCH(QString, code);
        const ParseResult result = parse(request);
        QVERIFY(result.error);
        QCOMPARE(errorCodeName(result.error->code), code);
    }

    void dashboardWithWebEngine() {
        const ParseResult result =
            parse(open(QStringLiteral("dashboard"),
                       QJsonObject{{QStringLiteral("url"), kHa + QStringLiteral("/lovelace")}}),
                  true);
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.type, QStringLiteral("dashboard"));
        QCOMPARE(result.request.show.presentation, Presentation::Fullscreen);
    }

    void showExperienceContent() {
        const QJsonObject content{{QStringLiteral("type"), QStringLiteral("experience")},
                                  {QStringLiteral("experience"), QStringLiteral("image")},
                                  {QStringLiteral("params"), QJsonObject{{QStringLiteral("url"), kHa}}}};
        const ParseResult result = parse(show(content));
        QVERIFY(!result.error);
        QCOMPARE(result.request.show.content.experience, QStringLiteral("image"));
        QCOMPARE(result.request.show.presentation, Presentation::Passive);
    }

    void refreshAsksByEntity_data() {
        QTest::addColumn<QJsonObject>("original");
        QJsonObject withSources = cameraContent();
        withSources.remove(QStringLiteral("type"));
        QJsonArray grid;
        for (int i = 0; i < 2; ++i) {
            QJsonObject camera = withSources;
            camera.insert(QStringLiteral("entity"), QStringLiteral("camera.c%1").arg(i));
            if (i == 1)
                camera.remove(QStringLiteral("title"));
            grid.append(camera);
        }
        QTest::newRow("show camera") << show(cameraContent(),
                                             {{QStringLiteral("presentation"), QStringLiteral("interactive")},
                                              {QStringLiteral("margin"), 10},
                                              {QStringLiteral("priority"), 70}});
        QTest::newRow("open camera") << open(QStringLiteral("camera"), withSources,
                                             {{QStringLiteral("pause_media"), false}});
        QTest::newRow("open cameras")
            << open(QStringLiteral("cameras"), QJsonObject{{QStringLiteral("cameras"), grid}});
    }

    void refreshAsksByEntity() {
        QFETCH(QJsonObject, original);
        const ParseResult first = parse(original);
        QVERIFY(!first.error);
        QVERIFY(!first.request.needsResolve);
        const auto refresh = refreshRequest(first.request.show, QStringLiteral("glance.t-1"), 2500);
        QVERIFY(refresh);
        QJsonObject request = *refresh;
        request.insert(QStringLiteral("id"), QStringLiteral("r2"));
        const ParseResult again = parse(request);
        QVERIFY2(!again.error, qPrintable(again.error ? again.error->message : QString()));
        QCOMPARE(again.request.command, Command::Show);
        QVERIFY(again.request.needsResolve);
        const ShowSpec &before = first.request.show;
        const ShowSpec &after = again.request.show;
        QCOMPARE(after.key, QStringLiteral("glance.t-1"));
        QCOMPARE(after.duration, 3);
        QCOMPARE(after.content.experience, before.content.experience);
        QCOMPARE(after.content.cameras.size(), before.content.cameras.size());
        for (qsizetype i = 0; i < after.content.cameras.size(); ++i) {
            QCOMPARE(after.content.cameras.at(i).entity, before.content.cameras.at(i).entity);
            QCOMPARE(after.content.cameras.at(i).title, before.content.cameras.at(i).title);
            QCOMPARE(after.content.cameras.at(i).snapshotInterval,
                     before.content.cameras.at(i).snapshotInterval);
            QVERIFY(after.content.cameras.at(i).sources.isEmpty());
        }
        QCOMPARE(after.presentation, before.presentation);
        QCOMPARE(after.position, before.position);
        QCOMPARE(after.width, before.width);
        QCOMPARE(after.margin, before.margin);
        QCOMPARE(after.priority, before.priority);
        QCOMPARE(after.muted, before.muted);
        QCOMPARE(after.pauseMedia, before.pauseMedia);
        QCOMPARE(after.expandable, before.expandable);
        QCOMPARE(after.animation, before.animation);
        QVERIFY(!request.value(QStringLiteral("content")).toObject().contains(QStringLiteral("sources")));
    }

    void refreshDuration() {
        const ParseResult first = parse(show(cameraContent()));
        QCOMPARE(
            refreshRequest(first.request.show, QStringLiteral("k"), -1)->value(QStringLiteral("duration")),
            0);
        QCOMPARE(
            refreshRequest(first.request.show, QStringLiteral("k"), 0)->value(QStringLiteral("duration")), 1);
        QCOMPARE(refreshRequest(first.request.show, QStringLiteral("k"), 9'000'000)
                     ->value(QStringLiteral("duration")),
                 3600);
    }

    void untrustedCameraOrigins() {
        const auto source = [](const QString &url) {
            return QJsonArray{
                QJsonObject{{QStringLiteral("kind"), QStringLiteral("mjpeg")}, {QStringLiteral("url"), url}}};
        };
        const QString other = QStringLiteral("http://Other.LAN/api/camera_proxy_stream/camera.x?authSig=1");
        const QString origin = QStringLiteral("http://other.lan:80");
        QJsonObject camera = cameraContent();
        camera.insert(QStringLiteral("sources"), source(other));
        // Refused while parsing, and the origin is found for each place a camera can sit.
        ParseResult result = parse(show(camera));
        QCOMPARE(result.error->code, ErrorCode::Untrusted);
        QCOMPARE(untrustedCameraOrigin(result.request.command, result.request.arguments, {kHa}), origin);
        QJsonObject params = camera;
        params.remove(QStringLiteral("type"));
        const QJsonObject nested{{QStringLiteral("type"), QStringLiteral("experience")},
                                 {QStringLiteral("experience"), QStringLiteral("camera")},
                                 {QStringLiteral("params"), params}};
        QCOMPARE(untrustedCameraOrigin(Command::Show, show(nested), {kHa}), origin);
        QCOMPARE(untrustedCameraOrigin(Command::Open, open(QStringLiteral("camera"), params), {kHa}), origin);
        QJsonObject trusted = params;
        trusted.insert(QStringLiteral("sources"), source(kHls));
        const QJsonObject grid{{QStringLiteral("cameras"), QJsonArray{trusted, params}}};
        result = parse(open(QStringLiteral("cameras"), grid));
        QCOMPARE(result.error->code, ErrorCode::Untrusted);
        QCOMPARE(untrustedCameraOrigin(Command::Open, open(QStringLiteral("cameras"), grid), {kHa}), origin);
        // Nothing for trusted, invalid or missing URLs, other content and other commands.
        QCOMPARE(untrustedCameraOrigin(Command::Show, show(cameraContent()), {kHa}), QString());
        camera.insert(QStringLiteral("sources"), source(QStringLiteral("ftp://x.lan/a")));
        QCOMPARE(untrustedCameraOrigin(Command::Show, show(camera), {kHa}), QString());
        const QJsonObject image{{QStringLiteral("type"), QStringLiteral("image")},
                                {QStringLiteral("url"), other}};
        QCOMPARE(untrustedCameraOrigin(Command::Show, show(image), {kHa}), QString());
        QCOMPARE(untrustedCameraOrigin(Command::Open, open(QStringLiteral("image"), image), {kHa}),
                 QString());
        QCOMPARE(untrustedCameraOrigin(Command::Dismiss, show(camera), {kHa}), QString());
        // An origin too long to show is not reported.
        camera.insert(QStringLiteral("sources"),
                      source(QStringLiteral("https://%1lan/a")
                                 .arg(QString(50, QLatin1Char('a')).append(QLatin1Char('.')).repeated(6))));
        QCOMPARE(untrustedCameraOrigin(Command::Show, show(camera), {kHa}), QString());
    }

    void noRefreshWithoutEntities() {
        // Not cameras.
        QVERIFY(!refreshRequest(parse(show(notification())).request.show, QStringLiteral("k"), -1));
        // A camera without an entity (requests always name one; nothing to ask by otherwise).
        ShowSpec spec = parse(show(cameraContent())).request.show;
        spec.content.cameras.first().entity.clear();
        QVERIFY(!refreshRequest(spec, QStringLiteral("k"), -1));
    }
};

QTEST_GUILESS_MAIN(RequestTest)
#include "tst_request.moc"
