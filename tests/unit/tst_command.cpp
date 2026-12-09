#include "command.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

using namespace glance::cli;

namespace {

QString compact(const QJsonObject &object) {
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QStringList args(const char *text) {
    return QString::fromUtf8(text).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

} // namespace

class CommandTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void requests_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QString>("request");
        QTest::newRow("camera")
            << args("show --camera camera.front_door --mode fullscreen")
            << R"({"command":"show","content":{"entity":"camera.front_door","type":"camera"},"presentation":"fullscreen"})";
        QTest::newRow("image")
            << args("show --image=https://ha.local:8123/a.jpg --title Hi --duration 10 --priority 70")
            << "{\"command\":\"show\",\"content\":{\"title\":\"Hi\",\"type\":\"image\",\"url\":\"https://"
               "ha.local:8123/a.jpg\"},\"duration\":10,\"priority\":70}";
        QTest::newRow("video") << args("show --video https://h/v.mp4 --position center --key k")
                               << "{\"command\":\"show\",\"content\":{\"type\":\"video\",\"url\":\"https://h/"
                                  "v.mp4\"},\"key\":\"k\",\"position\":\"center\"}";
        QTest::newRow("notify")
            << (QStringList{QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Door bell"),
                            QStringLiteral("--message"), QStringLiteral("Someone is there"),
                            QStringLiteral("--icon"), QStringLiteral("bell")})
            << R"({"command":"show","content":{"icon":"bell","message":"Someone is there","title":"Door bell","type":"notification"}})";
        QTest::newRow("open") << args("open --experience tv-controls")
                              << R"({"command":"open","experience":"tv-controls"})";
        QTest::newRow("open camera")
            << args("open --experience camera --camera camera.x --mode interactive")
            << R"({"command":"open","experience":"camera","params":{"entity":"camera.x"},"presentation":"interactive"})";
        QTest::newRow("open by name")
            << args("open tv-controls") << R"({"command":"open","experience":"tv-controls"})";
        QTest::newRow("open timer")
            << (QStringList{QStringLiteral("open"), QStringLiteral("timer"), QStringLiteral("--params"),
                            QStringLiteral(R"({"ends_at": 1765280000, "duration": 300, "label": "Tea"})"),
                            QStringLiteral("--mode"), QStringLiteral("interactive")})
            << R"({"command":"open","experience":"timer","params":{"duration":300,"ends_at":1765280000,"label":"Tea"},"presentation":"interactive"})";
        QTest::newRow("open weather")
            << (QStringList{
                   QStringLiteral("open"), QStringLiteral("--experience"), QStringLiteral("weather"),
                   QStringLiteral("--params=") +
                       QStringLiteral(
                           R"({"current": {"condition": "sunny", "temperature": 21, "unit": "°C"}})")})
            << R"({"command":"open","experience":"weather","params":{"current":{"condition":"sunny","temperature":21,"unit":"°C"}}})";
        QTest::newRow("expand") << args("expand") << R"({"command":"expand"})";
        QTest::newRow("minimize") << args("minimize --overlay g-1")
                                  << R"({"command":"minimize","overlay_id":"g-1"})";
        QTest::newRow("dismiss all") << args("dismiss --all") << R"({"all":true,"command":"dismiss"})";
        QTest::newRow("toggle") << args("toggle") << R"({"command":"toggle"})";
        QTest::newRow("state") << args("state") << R"({"command":"get_state"})";
    }

    void requests() {
        QFETCH(QStringList, arguments);
        QFETCH(QString, request);
        const Parsed parsed = parseArguments(arguments);
        QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
        QCOMPARE(parsed.action, Action::Execute);
        QCOMPARE(compact(parsed.request), request);
    }

    void otherActions() {
        QCOMPARE(parseArguments(args("update")).action, Action::Update);
        QCOMPARE(parseArguments(args("settings")).action, Action::Settings);
        QCOMPARE(parseArguments({QStringLiteral("settings"), QStringLiteral("x")}).error,
                 QStringLiteral("settings takes only --close"));
        QCOMPARE(parseArguments({QStringLiteral("settings"), QStringLiteral("--close")}).action,
                 Action::CloseSettings);
        QCOMPARE(parseArguments({QStringLiteral("settings"), QStringLiteral("--close"), QStringLiteral("x")})
                     .error,
                 QStringLiteral("settings takes only --close"));
        QVERIFY(usage().contains(QStringLiteral("settings [--close]")));
        // A link cannot open the settings.
        QVERIFY(!parseUrl(QStringLiteral("plasma-glance://settings")).error.isEmpty());
        QVERIFY(usage().contains(QStringLiteral("settings")));
        QCOMPARE(parseArguments(args("version")).action, Action::Version);
        QCOMPARE(parseArguments(args("--version")).action, Action::Version);
        for (const char *help : {"help", "--help", "-h"}) {
            const Parsed parsed = parseArguments(args(help));
            QCOMPARE(parsed.action, Action::Help);
            QVERIFY(parsed.error.isEmpty());
        }
        QVERIFY(usage().contains(QStringLiteral("plasma-glance://")));
    }

    void errors_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("nothing") << QStringList();
        QTest::newRow("unknown command") << args("reboot");
        QTest::newRow("update options") << args("update --now");
        QTest::newRow("version options") << args("version x");
        QTest::newRow("positional") << args("show camera.x");
        QTest::newRow("unknown option") << args("show --file /etc/passwd");
        QTest::newRow("option of other command") << args("toggle --all");
        QTest::newRow("twice") << args("show --notify a --notify b");
        QTest::newRow("missing value") << args("show --notify");
        QTest::newRow("flag with value") << args("dismiss --all=yes");
        QTest::newRow("bad number") << args("show --notify a --duration ten");
        QTest::newRow("bad priority") << args("show --notify a --priority 1.5");
        QTest::newRow("no kind") << args("show --title x");
        QTest::newRow("two kinds") << args("show --notify a --image https://h/a");
        QTest::newRow("message without notify") << args("show --image https://h/a --message m");
        QTest::newRow("title with notify") << args("show --notify a --title b");
        QTest::newRow("open without experience") << args("open --camera camera.x");
        QTest::newRow("open named twice") << args("open timer --experience weather");
        QTest::newRow("open second positional") << args("open timer weather");
        QTest::newRow("params not json") << args("open timer --params nope");
        QTest::newRow("params not object") << args("open timer --params [1]");
        QTest::newRow("camera and params") << args("open camera --camera camera.x --params {}");
    }

    void errors() {
        QFETCH(QStringList, arguments);
        const Parsed parsed = parseArguments(arguments);
        QVERIFY(!parsed.error.isEmpty());
        QVERIFY(parsed.request.isEmpty());
    }

    void links_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("request");
        QTest::newRow("notify")
            << "plasma-glance://show?notify=Door%20bell&message=Hi%26there"
            << R"({"command":"show","content":{"message":"Hi&there","title":"Door bell","type":"notification"}})";
        QTest::newRow("no authority") << "plasma-glance:toggle" << R"({"command":"toggle"})";
        QTest::newRow("trailing slash") << "PLASMA-GLANCE://Expand/" << R"({"command":"expand"})";
        QTest::newRow("dismiss all") << "plasma-glance://dismiss?all=true"
                                     << R"({"all":true,"command":"dismiss"})";
        QTest::newRow("open") << "plasma-glance://open?experience=tv-controls"
                              << R"({"command":"open","experience":"tv-controls"})";
        QTest::newRow("open timer")
            << "plasma-glance://open?experience=timer&params=%7B%22ends_at%22%3A5%2C%22duration%22%3A5%7D"
            << R"({"command":"open","experience":"timer","params":{"duration":5,"ends_at":5}})";
    }

    void links() {
        QFETCH(QString, url);
        QFETCH(QString, request);
        QVERIFY(isUrl(url));
        const Parsed parsed = parseUrl(url);
        QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
        QCOMPARE(compact(parsed.request), request);
    }

    void hostileLinks_data() {
        QTest::addColumn<QString>("url");
        QTest::newRow("update") << "plasma-glance://update";
        QTest::newRow("version") << "plasma-glance://version";
        QTest::newRow("help") << "plasma-glance://help";
        QTest::newRow("other scheme") << "https://show?notify=a";
        QTest::newRow("user info") << "plasma-glance://me@show?notify=a";
        QTest::newRow("port") << "plasma-glance://show:80?notify=a";
        QTest::newRow("fragment") << "plasma-glance://show?notify=a#x";
        QTest::newRow("path") << "plasma-glance://show/etc/passwd?notify=a";
        QTest::newRow("twice") << "plasma-glance://show?notify=a&notify=b";
        QTest::newRow("flag value") << "plasma-glance://dismiss?all=1";
        QTest::newRow("unknown key") << "plasma-glance://show?notify=a&exec=rm";
        QTest::newRow("option injection") << "plasma-glance://show?notify=--all";
        QTest::newRow("too long") << QStringLiteral("plasma-glance://show?notify=") +
                                         QString(2100, QLatin1Char('a'));
        QTest::newRow("invalid") << "plasma-glance://sh ow";
        QTest::newRow("name with value") << "plasma-glance://show?notify%3Dhi=x";
    }

    void hostileLinks() {
        QFETCH(QString, url);
        const Parsed parsed = parseUrl(url);
        if (url.endsWith(QLatin1String("notify=--all"))) {
            // A value that looks like an option stays a value.
            QVERIFY(parsed.error.isEmpty());
            QCOMPARE(parsed.request.value(QStringLiteral("content"))
                         .toObject()
                         .value(QStringLiteral("title"))
                         .toString(),
                     QStringLiteral("--all"));
            QVERIFY(!parsed.request.contains(QStringLiteral("all")));
            return;
        }
        QVERIFY(!parsed.error.isEmpty());
        QVERIFY(parsed.request.isEmpty());
        QVERIFY(parsed.action != Action::Update);
    }

    void detectsLinks() {
        QVERIFY(isUrl(QStringLiteral("Plasma-Glance:toggle")));
        QVERIFY(!isUrl(QStringLiteral("show")));
    }
};

QTEST_GUILESS_MAIN(CommandTest)
#include "tst_command.moc"
