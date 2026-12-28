#include "card.h"

#include "fields.h"

#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace glance {

namespace {

constexpr double kMaxChartValue = 1e308;
// From here on a double no longer holds every whole number.
constexpr double kExactWhole = 9007199254740992.0; // 2^53
constexpr int kInexactNumberBytes = 24;

struct ItemText {
    const char *key;
    QString CardItem::*member;
    int maximum;
    bool required;
};

struct LayoutRule {
    const char *name;
    int mostItems;
    int pageSize;
    QList<ItemText> texts;
};

// In the order of CardLayout.
const QList<LayoutRule> &layoutRules() {
    static const QList<LayoutRule> rules{
        {"text", 24, 1, {{"text", &CardItem::label, 600, true}}},
        {"key_value",
         24,
         6,
         {{"label", &CardItem::label, 64, true},
          {"value", &CardItem::value, 120, true},
          {"unit", &CardItem::unit, 16, false}}},
        {"list", 24, 6, {{"label", &CardItem::label, 120, true}, {"detail", &CardItem::detail, 160, false}}},
        {"poster_grid",
         12,
         6,
         {{"label", &CardItem::label, 120, true}, {"detail", &CardItem::detail, 80, false}}},
        {"chart", 24, 8, {{"label", &CardItem::label, 32, true}}},
        {"comparison", 12, 6, {{"label", &CardItem::label, 64, true}}},
        {"steps", 24, 6, {{"text", &CardItem::label, 400, true}, {"detail", &CardItem::detail, 160, false}}},
    };
    return rules;
}

QRegularExpression whole(const QString &pattern) {
    return QRegularExpression(QRegularExpression::anchoredPattern(pattern));
}

bool isIpv4(const QString &text) {
    static const QString byte = QStringLiteral("(?:25[0-5]|2[0-4][0-9]|1[0-9][0-9]|[1-9]?[0-9])");
    static const QRegularExpression address =
        whole(byte + QStringLiteral("(?:\\.") + byte + QStringLiteral("){3}"));
    return address.match(text).hasMatch();
}

// The 16-bit groups of one side of an IPv6 address, where a final IPv4 address is two of them;
// -1 when one is malformed.
int ipv6Groups(const QString &text, bool ipv4Allowed) {
    static const QRegularExpression group = whole(QStringLiteral("[0-9A-Fa-f]{1,4}"));
    if (text.isEmpty())
        return 0;
    QStringList parts = text.split(QLatin1Char(':'));
    int count = 0;
    if (ipv4Allowed && isIpv4(parts.last())) {
        parts.removeLast();
        count = 2;
    }
    for (const QString &part : std::as_const(parts)) {
        if (!group.match(part).hasMatch())
            return -1;
    }
    return count + static_cast<int>(parts.size());
}

bool isIpv6(const QString &text) {
    const QString gap = QStringLiteral("::");
    const qsizetype at = text.indexOf(gap);
    if (at < 0)
        return ipv6Groups(text, true) == 8;
    if (text.indexOf(gap, at + 1) >= 0)
        return false;
    const int before = ipv6Groups(text.left(at), false);
    const int after = ipv6Groups(text.mid(at + 2), true);
    // The gap stands for at least one group.
    return before >= 0 && after >= 0 && before + after < 8;
}

// The contract's rule for the address of an image, written out because URL libraries differ in what
// they let pass. Whether it is trusted is another question.
bool isImageUrl(const QString &text) {
    static const QRegularExpression characters =
        whole(QStringLiteral("(?:[!#$&-;=?-\\[\\]_a-z~]|%[0-9A-Fa-f]{2})++"));
    static const QRegularExpression address =
        whole(QStringLiteral("[Hh][Tt][Tt][Pp][Ss]?://(?:\\[([^\\]%/?#]+)\\]|([^\\[\\]:@/?#]+))"
                             "(?::([0-9]*))?(?:[/?#].*)?"));
    static const QRegularExpression name =
        whole(QStringLiteral("(?=.{1,253}\\z)(?!-)[A-Za-z0-9_-]{1,63}(?<!-)"
                             "(?:\\.(?!-)[A-Za-z0-9_-]{1,63}(?<!-))*\\.?"));
    static const QRegularExpression numberAtTheEnd(QStringLiteral("(?:^|\\.)[0-9]+\\.?\\z"));
    if (text.size() > 1024 || !characters.match(text).hasMatch())
        return false;
    const QRegularExpressionMatch match = address.match(text);
    if (!match.hasMatch())
        return false;
    // An empty port is no port. A number too long for an int reads as 0.
    const QString port = match.captured(3);
    if (!port.isEmpty() && (port.toInt() < 1 || port.toInt() > 65535))
        return false;
    if (match.hasCaptured(1))
        return isIpv6(match.captured(1));
    const QString host = match.captured(2);
    return numberAtTheEnd.match(host).hasMatch() ? isIpv4(host) : name.match(host).hasMatch();
}

// What is wrong with a text of `minimum`..`maximum` code points; empty when nothing is.
// Half a surrogate pair does not get here: cardSize() refuses the card first.
QString textProblem(const QJsonValue &value, int minimum, int maximum) {
    const QString text = value.toString();
    const auto length =
        text.size() - std::count_if(text.begin(), text.end(), [](QChar c) { return c.isLowSurrogate(); });
    if (!value.isString() || length < minimum || length > maximum)
        return QStringLiteral("must be a string of %1 to %2 characters").arg(minimum).arg(maximum);
    const auto control = [](QChar c) {
        return c.unicode() < 0x20 || (c.unicode() >= 0x7f && c.unicode() < 0xa0);
    };
    if (std::any_of(text.begin(), text.end(), control))
        return QStringLiteral("must not contain control characters");
    return {};
}

// The fields of a card, by its own rules for text, references and images.
class CardFields : public Fields {
public:
    using Fields::Fields;

    void known(const QString &key) { take(key); }

    QString text(const QString &key, bool required, int maximum) {
        const QJsonValue value = take(key);
        if (value.isUndefined()) {
            if (required)
                invalid(key, QStringLiteral("is required"));
            return {};
        }
        return checked(key, value, 1, maximum);
    }

    QStringList texts(const QString &key, int least, int most, int minimum, int maximum) {
        QStringList list;
        const QJsonArray values = array(key, least, most);
        for (const QJsonValue &value : values)
            list.append(checked(key, value, minimum, maximum));
        return list;
    }

    QString ref(bool required) {
        static const QRegularExpression pattern = whole(QStringLiteral("[A-Za-z0-9_-]{22}"));
        const QString key = QStringLiteral("ref");
        const QJsonValue value = take(key);
        if (value.isUndefined() && !required)
            return {};
        if (!pattern.match(value.toString()).hasMatch())
            invalid(key, QStringLiteral("must be a reference of 22 letters, digits, _ or -"));
        return value.toString();
    }

    // Empty when the address is well formed but not trusted: that leaves a text tile.
    QUrl image(const QStringList &trustedOrigins) {
        const QString key = QStringLiteral("image");
        const QJsonValue value = take(key);
        QUrl url;
        if (value.isUndefined())
            return url;
        if (!isImageUrl(value.toString()))
            invalid(key, QStringLiteral("must be an http or https URL of at most 1024 characters"));
        else
            checkUrl(value.toString(), trustedOrigins, &url);
        return url;
    }

private:
    QString checked(const QString &key, const QJsonValue &value, int minimum, int maximum) {
        const QString problem = textProblem(value, minimum, maximum);
        if (!problem.isEmpty())
            invalid(key, problem);
        return value.toString();
    }
};

// What is judged before anything else, because a later schema or layout may have keys, bounds and a
// size that are unknown here.
std::optional<Error> judgeKind(const QJsonObject &object, CardLayout *layout) {
    static const QRegularExpression name = whole(QStringLiteral("[a-z0-9_]{1,64}"));
    const auto refuse = [](ErrorCode code, const char *message) {
        return Error{code, QLatin1String(message)};
    };
    const QJsonValue schema = object.value(QStringLiteral("schema"));
    const double number = schema.toDouble();
    if (!schema.isDouble() || !std::isfinite(number) || std::floor(number) != number)
        return refuse(ErrorCode::InvalidRequest, "content.schema must be a whole number");
    if (number != 1)
        return refuse(ErrorCode::Unsupported, "content.schema is not one Glance knows");
    const QString asked = object.value(QStringLiteral("layout")).toString();
    if (!name.match(asked).hasMatch())
        return refuse(ErrorCode::InvalidRequest, "content.layout must be the name of a layout");
    const qsizetype index = cardLayoutNames().indexOf(asked);
    if (index < 0)
        return refuse(ErrorCode::Unsupported, "content.layout is not one Glance knows");
    if (cardSize(object).value_or(kMaxCardBytes + 1) > kMaxCardBytes)
        return refuse(ErrorCode::InvalidRequest,
                      "content is larger than 12000 bytes or has half a character");
    *layout = static_cast<CardLayout>(index);
    return std::nullopt;
}

std::optional<Error> parseItem(const QJsonObject &object, const QStringList &trustedOrigins, const Card &card,
                               CardItem *item) {
    CardFields fields(object, QStringLiteral("content.items."));
    for (const ItemText &text : layoutRules().at(static_cast<int>(card.layout)).texts)
        item->*text.member = fields.text(QLatin1String(text.key), text.required, text.maximum);
    if (card.layout == CardLayout::List || card.layout == CardLayout::PosterGrid)
        item->ref = fields.ref(false);
    if (card.layout == CardLayout::PosterGrid)
        item->image = fields.image(trustedOrigins);
    if (card.layout == CardLayout::Chart)
        item->number = fields.requiredNumber(QStringLiteral("value"), -kMaxChartValue, kMaxChartValue);
    if (card.layout == CardLayout::Comparison) {
        const int columns = static_cast<int>(card.columns.size());
        item->values = fields.texts(QStringLiteral("values"), columns, columns, 0, 64);
    }
    fields.finish();
    return fields.error();
}

// The indexes of the items on the page that have a ref.
QList<int> refItems(const CardCursor &cursor, const Card &card) {
    QList<int> items = cursor.pageItems(card);
    items.removeIf([&card](int index) { return card.items.at(index).ref.isEmpty(); });
    return items;
}

} // namespace

QStringList cardLayoutNames() {
    QStringList names;
    for (const LayoutRule &rule : layoutRules())
        names.append(QLatin1String(rule.name));
    return names;
}

namespace {

// With at most `decimals` decimals, and none that says nothing.
QString withDecimals(double number, int decimals) {
    // Adding 0 takes the sign off a negative zero.
    QString text = QString::number(number + 0.0, 'f', decimals);
    if (!text.contains(QLatin1Char('.')))
        return text;
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

} // namespace

QString chartNumber(double number) {
    const double size = std::abs(number);
    if (size > 0 && (size < 1e-3 || size >= 1e12))
        return QString::number(number, 'g', 4);
    return withDecimals(number, 3);
}

QString spokenNumber(double number) {
    const double size = std::abs(number);
    const bool power = size > 0 && (size < 1e-3 || size >= 1e12);
    return QString::number(number + 0.0, power ? 'g' : 'f', QLocale::FloatingPointShortest);
}

QStringList chartForms(double number, int digits, int least) {
    const double size = std::abs(number);
    const bool power = size > 0 && (size < 1e-3 || size >= 1e12);
    QStringList forms;
    if (!power) {
        forms.append(chartNumber(number));
        for (const auto &[from, decimals] : {std::pair(1.0, 2), std::pair(10.0, 1), std::pair(100.0, 0)}) {
            if (size >= from)
                forms.append(withDecimals(number, decimals));
        }
    }
    if (power || size >= 1e3) {
        for (int left = digits; left >= least; --left)
            forms.append(QString::number(number, 'g', left));
    }
    forms.removeDuplicates();
    return forms;
}

double chartFraction(const Card &card, const CardItem &item) {
    double largest = 0;
    for (const CardItem &other : card.items)
        largest = std::max(largest, std::abs(other.number));
    return largest > 0 ? std::abs(item.number) / largest : 0;
}

std::optional<qsizetype> cardSize(const QJsonValue &value) {
    qsizetype size = 0;
    const auto text = [&size](const QString &part) {
        // The quotes around it, and a backslash before each of these two.
        size += 2 + part.toUtf8().size() + part.count(QLatin1Char('"')) + part.count(QLatin1Char('\\'));
        return part.isValidUtf16();
    };
    // A loop, so that no depth of nesting is too much.
    QList<QJsonValue> rest{value};
    while (!rest.isEmpty()) {
        const QJsonValue part = rest.takeLast();
        if (part.isString()) {
            if (!text(part.toString()))
                return std::nullopt;
        } else if (part.isObject()) {
            const QJsonObject object = part.toObject();
            size += 2 + qMax<qsizetype>(0, 2 * object.size() - 1); // braces, colons and commas
            for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
                if (!text(it.key()))
                    return std::nullopt;
                rest.append(it.value());
            }
        } else if (part.isArray()) {
            const QJsonArray array = part.toArray();
            size += 2 + qMax<qsizetype>(0, array.size() - 1);
            std::copy(array.begin(), array.end(), std::back_inserter(rest));
        } else if (part.isDouble()) {
            const double number = part.toDouble();
            const bool exact = std::floor(number) == number && std::abs(number) < kExactWhole;
            size += exact ? QString::number(static_cast<qint64>(number)).size() : kInexactNumberBytes;
        } else {
            size += part.isBool() && !part.toBool() ? 5 : 4; // false; true and null
        }
    }
    return size;
}

std::optional<Error> parseCard(const QJsonObject &object, const QStringList &trustedOrigins, Card *card) {
    *card = Card();
    if (const auto error = judgeKind(object, &card->layout))
        return error;
    const LayoutRule &rule = layoutRules().at(static_cast<int>(card->layout));
    CardFields fields(object, QStringLiteral("content."));
    for (const char *judged : {"type", "schema", "layout"})
        fields.known(QLatin1String(judged));

    // In the order of CardState.
    static const QStringList states{QStringLiteral("ready"), QStringLiteral("empty"),
                                    QStringLiteral("offline"), QStringLiteral("error")};
    card->state = static_cast<CardState>(
        states.indexOf(fields.choice(QStringLiteral("state"), states, states.first())));
    const bool ready = card->state == CardState::Ready;
    card->title = fields.text(QStringLiteral("title"), true, 200);
    card->summary = fields.text(QStringLiteral("summary"), !ready, 500);
    card->pageSize = fields.integer(QStringLiteral("page_size"), 1, 8, rule.pageSize);
    card->expires = fields.integer(QStringLiteral("expires"), 5, 3600, 0);
    if (card->layout == CardLayout::Comparison)
        card->columns = fields.texts(QStringLiteral("columns"), 2, 4, 1, 64);
    if (card->layout == CardLayout::Chart)
        card->unit = fields.text(QStringLiteral("unit"), false, 16);

    // Any other state than `ready` shows the summary in place of the items.
    QJsonArray items;
    if (ready || fields.has(QStringLiteral("items")))
        items = fields.array(QStringLiteral("items"), ready ? 1 : 0, ready ? rule.mostItems : 0);
    if (fields.failed())
        return fields.error();
    bool refs = false;
    for (const QJsonValue &entry : std::as_const(items)) {
        if (!entry.isObject()) {
            fields.invalid(QStringLiteral("items"), QStringLiteral("must hold objects"));
            break;
        }
        CardItem item;
        if (const auto error = parseItem(entry.toObject(), trustedOrigins, *card, &item))
            return error;
        refs = refs || !item.ref.isEmpty();
        card->items.append(item);
    }

    QJsonArray actions;
    if (fields.has(QStringLiteral("actions")))
        actions = fields.array(QStringLiteral("actions"), 0, 4);
    for (const QJsonValue &entry : std::as_const(actions)) {
        if (!entry.isObject()) {
            fields.invalid(QStringLiteral("actions"), QStringLiteral("must hold objects"));
            break;
        }
        CardFields action(entry.toObject(), QStringLiteral("content.actions."));
        CardAction parsed;
        parsed.label = action.text(QStringLiteral("label"), true, 40);
        parsed.ref = action.ref(true);
        action.finish();
        if (action.failed())
            return action.error();
        refs = true;
        card->actions.append(parsed);
    }
    if (refs && card->expires == 0)
        fields.invalid(QStringLiteral("expires"), QStringLiteral("is required in a card with a ref"));
    fields.finish();
    return fields.error();
}

int CardCursor::pages(const Card &card) {
    const int items = static_cast<int>(card.items.size());
    return qMax(1, (items + card.pageSize - 1) / card.pageSize);
}

QList<int> CardCursor::pageItems(const Card &card) const {
    QList<int> items;
    const int end = qMin((page + 1) * card.pageSize, static_cast<int>(card.items.size()));
    for (int index = page * card.pageSize; index < end; ++index)
        items.append(index);
    return items;
}

int CardCursor::targets(const Card &card) const {
    return static_cast<int>(refItems(*this, card).size() + card.actions.size());
}

bool CardCursor::move(const Card &card, int key) {
    if (key == Qt::Key_Right || key == Qt::Key_Down) {
        if (focus + 1 < targets(card)) {
            ++focus;
        } else if (page + 1 < pages(card)) {
            ++page;
            focus = targets(card) > 0 ? 0 : -1;
        }
        return true;
    }
    if (key == Qt::Key_Left || key == Qt::Key_Up) {
        if (focus > 0) {
            --focus;
        } else if (page > 0) {
            --page;
            focus = targets(card) - 1;
        }
        return true;
    }
    return false;
}

QString CardCursor::selectedRef(const Card &card) const {
    const QList<int> items = refItems(*this, card);
    if (focus < 0 || focus >= targets(card))
        return {};
    if (focus < items.size())
        return card.items.at(items.at(focus)).ref;
    return card.actions.at(focus - items.size()).ref;
}

CardCursor CardCursor::follow(const Card &before, const CardCursor &was, const Card &now) {
    CardCursor first;
    first.focus = first.targets(now) > 0 ? 0 : -1;
    CardCursor same;
    same.page = qMin(was.page, pages(now) - 1);
    const int onPage = static_cast<int>(refItems(was, before).size());
    if (was.focus < 0) {
        const bool plain = was.targets(before) == 0 && same.targets(now) == 0;
        return plain && before.layout == now.layout ? same : first;
    }
    if (was.focus < onPage) {
        const QString ref = was.selectedRef(before);
        const auto item = std::find_if(now.items.cbegin(), now.items.cend(),
                                       [&ref](const CardItem &other) { return other.ref == ref; });
        if (item == now.items.cend())
            return first;
        const int index = static_cast<int>(item - now.items.cbegin());
        same.page = index / now.pageSize;
        same.focus = static_cast<int>(refItems(same, now).indexOf(index));
        return same;
    }
    const int action = was.focus - onPage;
    if (action >= now.actions.size() || now.actions.at(action).label != before.actions.at(action).label)
        return first;
    same.focus = static_cast<int>(refItems(same, now).size()) + action;
    return same;
}

} // namespace glance
