#include "command.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

namespace glance::cli {

namespace {

constexpr int kMaxUrlLength = 2048;

const QString kScheme = QStringLiteral("plasma-glance");

// Every option takes a value except these.
const QSet<QString> kFlags{QStringLiteral("all")};

// The options each command accepts.
const QHash<QString, QSet<QString>> kOptions{
    {QStringLiteral("show"),
     {QStringLiteral("camera"), QStringLiteral("image"), QStringLiteral("video"), QStringLiteral("notify"),
      QStringLiteral("message"), QStringLiteral("icon"), QStringLiteral("title"), QStringLiteral("mode"),
      QStringLiteral("position"), QStringLiteral("duration"), QStringLiteral("priority"),
      QStringLiteral("key")}},
    {QStringLiteral("open"),
     {QStringLiteral("experience"), QStringLiteral("camera"), QStringLiteral("params"),
      QStringLiteral("mode")}},
    {QStringLiteral("expand"), {QStringLiteral("overlay"), QStringLiteral("key")}},
    {QStringLiteral("minimize"), {QStringLiteral("overlay"), QStringLiteral("key")}},
    {QStringLiteral("dismiss"), {QStringLiteral("overlay"), QStringLiteral("key"), QStringLiteral("all")}},
    {QStringLiteral("toggle"), {}},
    {QStringLiteral("state"), {}},
};

Parsed failure(const QString &message) {
    Parsed parsed;
    parsed.error = message;
    return parsed;
}

bool wholeNumber(const QString &text, int *value) {
    bool ok = false;
    *value = text.toInt(&ok);
    return ok;
}

Parsed build(const QString &command, const QHash<QString, QString> &options) {
    Parsed parsed;
    parsed.action = Action::Execute;
    QJsonObject &request = parsed.request;
    if (command == QLatin1String("state")) {
        request.insert(QStringLiteral("command"), QStringLiteral("get_state"));
        return parsed;
    }
    request.insert(QStringLiteral("command"), command);
    if (options.contains(QStringLiteral("overlay")))
        request.insert(QStringLiteral("overlay_id"), options.value(QStringLiteral("overlay")));
    if (options.contains(QStringLiteral("all")))
        request.insert(QStringLiteral("all"), true);
    if (options.contains(QStringLiteral("mode")))
        request.insert(QStringLiteral("presentation"), options.value(QStringLiteral("mode")));
    for (const QString &name : {QStringLiteral("position"), QStringLiteral("key")}) {
        if (options.contains(name))
            request.insert(name, options.value(name));
    }
    for (const QString &name : {QStringLiteral("duration"), QStringLiteral("priority")}) {
        if (!options.contains(name))
            continue;
        int value = 0;
        if (!wholeNumber(options.value(name), &value))
            return failure(QStringLiteral("--%1 needs a whole number").arg(name));
        request.insert(name, value);
    }

    if (command == QLatin1String("open")) {
        if (!options.contains(QStringLiteral("experience")))
            return failure(QStringLiteral("open needs --experience"));
        request.insert(QStringLiteral("experience"), options.value(QStringLiteral("experience")));
        if (options.contains(QStringLiteral("camera")) && options.contains(QStringLiteral("params")))
            return failure(QStringLiteral("--camera and --params do not go together"));
        if (options.contains(QStringLiteral("camera")))
            request.insert(QStringLiteral("params"),
                           QJsonObject{{QStringLiteral("entity"), options.value(QStringLiteral("camera"))}});
        if (options.contains(QStringLiteral("params"))) {
            // Passed on as it is: the service checks it like any other request.
            const QJsonDocument params =
                QJsonDocument::fromJson(options.value(QStringLiteral("params")).toUtf8());
            if (!params.isObject())
                return failure(QStringLiteral("--params needs a JSON object"));
            request.insert(QStringLiteral("params"), params.object());
        }
        return parsed;
    }
    if (command != QLatin1String("show"))
        return parsed;

    QStringList kinds;
    for (const QString &kind : {QStringLiteral("camera"), QStringLiteral("image"), QStringLiteral("video"),
                                QStringLiteral("notify")}) {
        if (options.contains(kind))
            kinds.append(kind);
    }
    if (kinds.size() != 1)
        return failure(QStringLiteral("show needs exactly one of --camera, --image, --video or --notify"));
    const QString kind = kinds.first();
    const bool notify = kind == QLatin1String("notify");
    for (const QString &name : {QStringLiteral("message"), QStringLiteral("icon")}) {
        if (options.contains(name) && !notify)
            return failure(QStringLiteral("--%1 goes with --notify").arg(name));
    }
    if (options.contains(QStringLiteral("title")) && notify)
        return failure(QStringLiteral("--notify is the title"));

    QJsonObject content;
    if (notify) {
        content.insert(QStringLiteral("type"), QStringLiteral("notification"));
        content.insert(QStringLiteral("title"), options.value(kind));
        for (const QString &name : {QStringLiteral("message"), QStringLiteral("icon")}) {
            if (options.contains(name))
                content.insert(name, options.value(name));
        }
    } else {
        content.insert(QStringLiteral("type"), kind);
        content.insert(kind == QLatin1String("camera") ? QStringLiteral("entity") : QStringLiteral("url"),
                       options.value(kind));
        if (options.contains(QStringLiteral("title")))
            content.insert(QStringLiteral("title"), options.value(QStringLiteral("title")));
    }
    request.insert(QStringLiteral("content"), content);
    return parsed;
}

} // namespace

Parsed parseArguments(const QStringList &arguments) {
    Parsed parsed;
    if (arguments.isEmpty())
        return failure(QStringLiteral("no command given"));
    const QString command = arguments.first();
    if (command == QLatin1String("help") || command == QLatin1String("--help") ||
        command == QLatin1String("-h"))
        return parsed;
    if (command == QLatin1String("version") || command == QLatin1String("--version")) {
        parsed.action = Action::Version;
        return arguments.size() == 1 ? parsed : failure(QStringLiteral("version takes no options"));
    }
    if (command == QLatin1String("update")) {
        parsed.action = Action::Update;
        return arguments.size() == 1 ? parsed : failure(QStringLiteral("update takes no options"));
    }
    if (command == QLatin1String("settings")) {
        parsed.action = Action::Settings;
        if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--close")) {
            parsed.action = Action::CloseSettings;
            return parsed;
        }
        return arguments.size() == 1 ? parsed : failure(QStringLiteral("settings takes only --close"));
    }
    if (!kOptions.contains(command))
        return failure(QStringLiteral("unknown command: %1").arg(command));

    QHash<QString, QString> options;
    for (qsizetype i = 1; i < arguments.size(); ++i) {
        QString name = arguments.at(i);
        // open ID is open --experience ID.
        if (command == QLatin1String("open") && i == 1 && !name.startsWith(QLatin1String("--"))) {
            options.insert(QStringLiteral("experience"), name);
            continue;
        }
        if (!name.startsWith(QLatin1String("--")))
            return failure(QStringLiteral("unexpected argument: %1").arg(name));
        name = name.mid(2);
        QString value;
        bool inlineValue = false;
        const qsizetype equals = name.indexOf(QLatin1Char('='));
        if (equals >= 0) {
            value = name.mid(equals + 1);
            name = name.left(equals);
            inlineValue = true;
        }
        if (!kOptions.value(command).contains(name))
            return failure(QStringLiteral("%1 has no option --%2").arg(command, name));
        if (options.contains(name))
            return failure(QStringLiteral("--%1 is given twice").arg(name));
        if (kFlags.contains(name)) {
            if (inlineValue)
                return failure(QStringLiteral("--%1 takes no value").arg(name));
        } else if (!inlineValue) {
            if (i + 1 >= arguments.size())
                return failure(QStringLiteral("--%1 needs a value").arg(name));
            value = arguments.at(++i);
        }
        options.insert(name, value);
    }
    return build(command, options);
}

bool isUrl(const QString &argument) {
    return argument.startsWith(kScheme + QLatin1Char(':'), Qt::CaseInsensitive);
}

Parsed parseUrl(const QString &text) {
    if (text.size() > kMaxUrlLength)
        return failure(QStringLiteral("the link is too long"));
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || url.scheme().toLower() != kScheme)
        return failure(QStringLiteral("not a plasma-glance link"));
    if (!url.userInfo().isEmpty() || url.port() != -1 || url.hasFragment())
        return failure(QStringLiteral("the link has parts that are not allowed"));
    // plasma-glance://show?... or plasma-glance:show?...
    QString command = url.host();
    const QString path = url.path();
    if (command.isEmpty())
        command = path;
    else if (!path.isEmpty() && path != QLatin1String("/"))
        return failure(QStringLiteral("the link has parts that are not allowed"));
    command = command.toLower();
    if (!kOptions.contains(command))
        return failure(QStringLiteral("a link cannot run: %1").arg(command));

    QStringList arguments{command};
    QSet<QString> seen;
    const QUrlQuery query(url);
    for (const auto &[name, value] : query.queryItems(QUrl::FullyDecoded)) {
        // Plain names only, so a name cannot carry a value of its own ("mode=fullscreen").
        static const QRegularExpression plain(QStringLiteral("^[a-z]{1,16}$"));
        if (!plain.match(name).hasMatch())
            return failure(QStringLiteral("the link has an option that is not allowed"));
        if (seen.contains(name))
            return failure(QStringLiteral("%1 is given twice").arg(name));
        seen.insert(name);
        if (kFlags.contains(name)) {
            if (value != QLatin1String("true"))
                return failure(QStringLiteral("%1 can only be true").arg(name));
            arguments.append(QStringLiteral("--") + name);
        } else {
            arguments.append(QStringLiteral("--") + name);
            arguments.append(value);
        }
    }
    return parseArguments(arguments);
}

QString usage() {
    return QStringLiteral(
        "Usage: plasma-glance COMMAND [OPTIONS]\n"
        "\n"
        "  show --camera ENTITY [--title TEXT]      a Home Assistant camera (resolved by Home Assistant)\n"
        "  show --image URL [--title TEXT]          a picture from a trusted origin\n"
        "  show --video URL [--title TEXT]          a video from a trusted origin\n"
        "  show --notify TITLE [--message TEXT] [--icon NAME]\n"
        "       show options: --mode passive|interactive|fullscreen  --position top_right|top_left|\n"
        "       bottom_right|bottom_left|center  --duration SECONDS  --priority 0..100  --key KEY\n"
        "  open ID | --experience ID [--camera ENTITY | --params JSON] [--mode interactive|fullscreen]\n"
        "       e.g. open tv-controls\n"
        "            open timer --params '{\"ends_at\": 1765280000, \"duration\": 300, \"label\": \"Tea\"}'\n"
        "  expand [--overlay ID | --key KEY]       minimize [--overlay ID | --key KEY]\n"
        "  dismiss [--overlay ID | --key KEY] [--all]\n"
        "  toggle                      state\n"
        "  settings [--close]          open (or close) the settings window on the television\n"
        "  update                      install a newer release, if there is one\n"
        "  version\n"
        "\n"
        "A plasma-glance:// link takes the same command and options, e.g.\n"
        "  plasma-glance://show?notify=Doorbell&message=Someone%20is%20at%20the%20door\n"
        "  plasma-glance://open?experience=tv-controls\n");
}

} // namespace glance::cli
