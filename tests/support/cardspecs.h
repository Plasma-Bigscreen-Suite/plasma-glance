// Card contents for tests, read by the real parser as a request would be, and the provider the
// service would make for them.
#pragma once

#include "card.h"
#include "provider.h"
#include "request.h"

#include <QFont>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTest>

#include <memory>

namespace testing {

inline QJsonObject cardJson(const QString &layout, const QJsonArray &items, const QJsonObject &extra = {}) {
    QJsonObject card{{QStringLiteral("type"), QStringLiteral("card")},
                     {QStringLiteral("schema"), 1},
                     {QStringLiteral("layout"), layout},
                     {QStringLiteral("title"), QStringLiteral("Tonight")},
                     {QStringLiteral("items"), items}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        card.insert(it.key(), it.value());
    return card;
}

inline QJsonArray textItems(const QStringList &texts) {
    QJsonArray items;
    for (const QString &text : texts)
        items.append(QJsonObject{{QStringLiteral("text"), text}});
    return items;
}

// "Reading 1" ... with the values 1 °C, 2 °C ...
inline QJsonArray readings(int count) {
    QJsonArray items;
    for (int i = 1; i <= count; ++i)
        items.append(QJsonObject{{QStringLiteral("label"), QStringLiteral("Reading %1").arg(i)},
                                 {QStringLiteral("value"), QString::number(i)},
                                 {QStringLiteral("unit"), QStringLiteral("°C")}});
    return items;
}

// "Film 1" ... each with a reference of its own.
inline QJsonArray films(int count) {
    QJsonArray items;
    for (int i = 1; i <= count; ++i)
        items.append(QJsonObject{{QStringLiteral("label"), QStringLiteral("Film %1").arg(i)},
                                 {QStringLiteral("detail"), QString::number(1920 + i)},
                                 {QStringLiteral("ref"), QString(22, QLatin1Char('A' + i))}});
    return items;
}

// The same films with a picture each: <origin>/poster/1 ...
inline QJsonArray posters(int count, const QString &origin) {
    QJsonArray items = films(count);
    for (int i = 0; i < count; ++i) {
        QJsonObject item = items.at(i).toObject();
        item.insert(QStringLiteral("image"), QStringLiteral("%1/poster/%2").arg(origin).arg(i + 1));
        items[i] = item;
    }
    return items;
}

// {label, value} for a chart.
inline QJsonArray bars(const QList<QPair<QString, double>> &numbers) {
    QJsonArray items;
    for (const auto &[label, value] : numbers)
        items.append(QJsonObject{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}});
    return items;
}

// A row of a comparison.
inline QJsonObject compared(const QString &label, const QStringList &values) {
    return {{QStringLiteral("label"), label}, {QStringLiteral("values"), QJsonArray::fromStringList(values)}};
}

// One of a card's buttons; every `mark` gives another reference.
inline QJsonObject cardAction(const QString &label, char mark = 'a') {
    return {{QStringLiteral("label"), label}, {QStringLiteral("ref"), QString(22, QLatin1Char(mark))}};
}

inline glance::ShowSpec cardSpec(const QJsonObject &content,
                                 glance::Presentation presentation = glance::Presentation::Passive,
                                 const QStringList &trustedOrigins = {}) {
    glance::ShowSpec spec;
    const auto error = glance::parseCard(content, trustedOrigins, &spec.content.card);
    if (error)
        qFatal("not a card: %s", qPrintable(error->message));
    spec.content.type = QStringLiteral("card");
    spec.content.title = spec.content.card.title;
    spec.aspect = QStringLiteral("auto");
    spec.presentation = presentation;
    return spec;
}

// As the presenter does it, up to the moment the card is placed.
inline std::unique_ptr<glance::ContentProvider> cardProvider(const glance::ShowSpec &spec,
                                                             const glance::ProviderContext &context = {}) {
    glance::ProviderRegistry registry;
    glance::registerBuiltinProviders(registry, false);
    std::unique_ptr<glance::ContentProvider> provider(registry.create(spec, context, nullptr));
    provider->setPresentation(spec.presentation);
    provider->start();
    return provider;
}

// `key` of every row a card provider shows.
inline QStringList column(const glance::ContentProvider &provider, const QString &key) {
    QStringList values;
    const QVariantList rows = provider.property("items").toList();
    for (const QVariant &row : rows)
        values.append(row.toMap().value(key).toString());
    return values;
}

// Pixels `text` takes on one line.
inline double advance(const QString &text, int pixelSize, bool bold = false) {
    QFont font;
    font.setPixelSize(pixelSize);
    font.setBold(bold);
    return QFontMetricsF(font).horizontalAdvance(text);
}

// Whether `shown`, in one or more lines `width` pixels wide, is all of `text` or, with an ellipsis, a part
// of it that ends with a whole word. The first word may be cut only when it has no room there.
inline bool keepsWords(const QString &shown, const QString &text, int pixelSize, double width) {
    const auto words = [](QString of) {
        return of.replace(QChar::LineSeparator, QLatin1Char(' '))
            .split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    };
    const QString dots(QChar(0x2026));
    const QStringList all = words(text);
    QStringList kept = words(shown);
    if (!shown.endsWith(dots))
        return kept == all;
    kept.last().chop(1);
    if (kept.size() <= all.size() && kept == all.first(kept.size()))
        return true;
    // But for the pixel that is kept free.
    const QString least = all.size() > 1 ? all.first() + dots : all.first();
    return kept.size() == 1 && all.first().startsWith(kept.first()) && advance(least, pixelSize) > width - 2;
}

} // namespace testing
