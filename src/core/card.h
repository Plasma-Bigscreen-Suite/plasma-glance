// The `card` content type (contracts, section 2, "Cards"): its values, its strict parser, and which
// page and which button the remote is on. No I/O.
#pragma once

#include "protocol.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

namespace glance {

// In the order of cardLayoutNames().
enum class CardLayout { Text, KeyValue, List, PosterGrid, Chart, Comparison, Steps };
enum class CardState { Ready, Empty, Offline, Error };

// One item of any layout; what a layout does not have stays empty.
struct CardItem {
    QString label; // for `text` and `steps`: their `text`
    QString detail;
    QString value;
    QString unit;
    QString ref;
    QUrl image;         // empty also when its origin is not trusted
    double number = 0;  // chart: `value`
    QStringList values; // comparison: one per column

    bool operator==(const CardItem &) const = default;
};

struct CardAction {
    QString label;
    QString ref;

    bool operator==(const CardAction &) const = default;
};

struct Card {
    CardLayout layout = CardLayout::Text;
    CardState state = CardState::Ready;
    QString title;
    QString summary;
    QString unit;
    QStringList columns;
    QList<CardItem> items;
    QList<CardAction> actions;
    int pageSize = 1;
    int expires = 0; // seconds from when it is accepted, whatever its state then; 0: none

    bool operator==(const Card &) const = default;
};

inline constexpr int kMaxCardBytes = 12000;

// The layouts Glance shows, as a request names them.
QStringList cardLayoutNames();

// A number of a chart as it is written: with its sign, to at most three decimals; very large and very
// small ones as 1.5e+20.
QString chartNumber(double number);
// The same number for a screen reader, with every digit the card gave: the shortest text that reads back as
// this number.
QString spokenNumber(double number);
// The same number as chartNumber() writes it and then ever shorter, for where that has no room: with fewer
// decimals while three digits are left, then, from a thousand on and very small, as a power of ten with
// `digits` digits and fewer, down to `least`.
QStringList chartForms(double number, int digits = 4, int least = 1);
// The length of its bar, 0..1: its magnitude in terms of the largest on the card, on any page.
double chartFraction(const Card &card, const CardItem &item);

// The bytes that count towards kMaxCardBytes: compact UTF-8 JSON in which a number counts by its
// value, not by its spelling. Nothing for text that has no UTF-8 form.
std::optional<qsizetype> cardSize(const QJsonValue &value);

// Reads a `content` object of the type "card". `card` is complete only when no error is returned.
std::optional<Error> parseCard(const QJsonObject &object, const QStringList &trustedOrigins, Card *card);

// Where the remote is on a card: the page, and on it the focus.
struct CardCursor {
    int page = 0;
    int focus = -1; // index into the page's targets: its items with a ref, then the actions; -1: none

    // At least 1.
    static int pages(const Card &card);
    // The indexes of the items on the page.
    QList<int> pageItems(const Card &card) const;
    // How many targets the page has.
    int targets(const Card &card) const;
    // An arrow key goes to the next or previous target and, past the edge of the page, to the next
    // or previous page; at the very ends nothing moves. False for any other key.
    bool move(const Card &card, int key);
    // Where to go on when `now` takes the place of `before`: the same reference, wherever it is now, or
    // the same button; without either the first target. A page without any is the same page.
    static CardCursor follow(const Card &before, const CardCursor &was, const Card &now);
    // The ref of the target in focus; empty without one.
    QString selectedRef(const Card &card) const;

    bool operator==(const CardCursor &) const = default;
};

} // namespace glance
