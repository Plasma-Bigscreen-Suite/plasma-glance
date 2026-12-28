// Pictures of the views in the real overlay window (offscreen), drawn over a stand-in for the programme
// as the television would show them, and what is checked about each: the view loads without a complaint,
// everything is inside it, no text is elided and, on a card, nothing touches anything else.
// They go to $GLANCE_SHOTS_DIR when it is set, else to a temporary folder.
#pragma once

#include "carddesk.h"
#include "cardspecs.h"
#include "geometry.h"
#include "overlaywindow.h"

#include <QDir>
#include <QIcon>
#include <QLinearGradient>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <functional>

namespace testing {

using namespace glance;

// A stand-in for the programme: an evening sky with hills, so the panel's translucency shows.
inline QImage programme(const QSize &screen) {
    QImage image(screen, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    QLinearGradient sky(0, 0, 0, screen.height());
    sky.setColorAt(0, QColor(0x2b, 0x4c, 0x7e));
    sky.setColorAt(0.6, QColor(0xe0, 0x8a, 0x4f));
    sky.setColorAt(1, QColor(0x3a, 0x2a, 0x3f));
    painter.fillRect(image.rect(), sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x23, 0x3d, 0x2b));
    painter.drawEllipse(
        QRectF(-0.2 * screen.width(), 0.7 * screen.height(), 0.9 * screen.width(), 0.6 * screen.height()));
    painter.setBrush(QColor(0x1b, 0x30, 0x22));
    painter.drawEllipse(
        QRectF(0.4 * screen.width(), 0.65 * screen.height(), 0.9 * screen.width(), 0.7 * screen.height()));
    painter.setBrush(QColor(0xff, 0xe6, 0xa8));
    painter.drawEllipse(QPointF(0.75 * screen.width(), 0.35 * screen.height()), 0.05 * screen.height(),
                        0.05 * screen.height());
    return image;
}

// The first item below `item` of class `className`.
inline QQuickItem *findItem(QQuickItem *item, const char *className) {
    for (QQuickItem *child : item->childItems()) {
        if (child->inherits(className))
            return child;
        if (QQuickItem *found = findItem(child, className))
            return found;
    }
    return nullptr;
}

// All items below `item` with this name, also those a Repeater made.
inline QList<QQuickItem *> namedItems(const QQuickItem *item, const QString &name) {
    QList<QQuickItem *> found;
    for (QQuickItem *child : item->childItems()) {
        if (child->objectName() == name)
            found.append(child);
        found += namedItems(child, name);
    }
    return found;
}

// Every item below `item` that is shown lies inside `bounds` (scene coordinates).
inline void checkInside(QQuickItem *item, const QRectF &bounds, const QString &where) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible() || child->width() <= 0 || child->height() <= 0)
            continue;
        const QRectF rect = child->mapRectToScene(QRectF(0, 0, child->width(), child->height()));
        QVERIFY2(bounds.adjusted(-0.5, -0.5, 0.5, 0.5).contains(rect),
                 qPrintable(QStringLiteral("%1: %2 %3,%4 %5x%6 outside")
                                .arg(where, QString::fromLatin1(child->metaObject()->className()))
                                .arg(rect.x())
                                .arg(rect.y())
                                .arg(rect.width())
                                .arg(rect.height())));
        checkInside(child, bounds, where);
    }
}

// Every Text under `item` that is shown fits its box or elides.
inline void checkText(QQuickItem *item, const QString &where) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible())
            continue;
        if (child->inherits("QQuickText")) {
            const bool truncated = child->property("truncated").toBool();
            QVERIFY2(!truncated, qPrintable(where + QStringLiteral(": elided \"") +
                                            child->property("text").toString() + QLatin1Char('"')));
        }
        checkText(child, where);
    }
}

// Where a Text really draws, which can be more than its box (scene coordinates).
inline QRectF drawn(QQuickItem *text) {
    const double height = text->property("contentHeight").toDouble();
    const bool centred = text->property("verticalAlignment").toInt() == Qt::AlignVCenter;
    return text->mapRectToScene(
        QRectF(0, centred ? (text->height() - height) / 2 : 0, text->width(), height));
}

// What a card is made of: its texts, and its rows and buttons, which hold the other texts.
struct Part {
    QRectF rect;
    bool box = false;
    QString name;
};

inline void collectParts(QQuickItem *item, QList<Part> *parts) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible() || child->width() <= 0 || child->height() <= 0)
            continue;
        if (child->inherits("QQuickText")) {
            if (!child->property("text").toString().isEmpty())
                parts->append({drawn(child), false, child->property("text").toString().left(20)});
        } else if (child->inherits("QQuickRectangle")) {
            const QRectF rect = child->mapRectToScene(QRectF(0, 0, child->width(), child->height()));
            parts->append({rect, true, QStringLiteral("box at %1,%2").arg(rect.x()).arg(rect.y())});
            // Its own texts are inside it, but for a pixel or so of a font higher than its line.
            QList<Part> inside;
            collectParts(child, &inside);
            for (const Part &part : std::as_const(inside))
                QVERIFY2(rect.adjusted(-0.5, -2, 0.5, 2).contains(part.rect),
                         qPrintable(QStringLiteral("\"%1\" is drawn outside its box").arg(part.name)));
        } else {
            collectParts(child, parts);
        }
    }
}

// Nothing on a card touches what is above, below or, for a button, beside it.
inline void checkApart(QQuickItem *view, const QString &where) {
    constexpr double gap = 2;
    QList<Part> parts;
    collectParts(view, &parts);
    if (QTest::currentTestFailed())
        return;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        for (qsizetype j = i + 1; j < parts.size(); ++j) {
            const Part &a = parts.at(i);
            const Part &b = parts.at(j);
            // A label may reach as far as the value beside it.
            const double beside = a.box && b.box ? gap : -0.5;
            QVERIFY2(!a.rect.adjusted(-beside, -gap, beside, gap).intersects(b.rect),
                     qPrintable(QStringLiteral("%1: \"%2\" (to y %3) touches \"%4\" (from y %5)")
                                    .arg(where, a.name)
                                    .arg(a.rect.bottom())
                                    .arg(b.name)
                                    .arg(b.rect.top())));
        }
    }
}

// The sentence of a card that is not ready is clear of the title above it and the buttons below.
inline void checkSentence(QQuickItem *view) {
    // The view is in a loader; ErrorState is beside that.
    QQuickItem *sentence = nullptr;
    const QList<QQuickItem *> beside = view->parentItem()->parentItem()->childItems();
    for (QQuickItem *item : beside) {
        if (QByteArray(item->metaObject()->className()).startsWith("ErrorState"))
            sentence = findItem(item, "QQuickText");
    }
    QVERIFY(sentence && sentence->isVisible());
    const QRectF rect = drawn(sentence);
    QVERIFY(view->mapRectToScene(QRectF(0, 0, view->width(), view->height())).contains(rect));
    QVERIFY(sentence->property("contentWidth").toDouble() <= sentence->width() + 0.5);
    QQuickItem *title = findItem(view, "QQuickText");
    QVERIFY(title->mapRectToScene(QRectF(0, 0, title->width(), title->height())).bottom() <= rect.top());
    const auto *buttons = view->findChild<QQuickItem *>(QStringLiteral("actions"));
    QVERIFY(buttons && buttons->isVisible());
    QVERIFY(buttons->mapToScene(QPointF(0, 0)).y() >= rect.bottom());
}

// The view the overlay's loader made for `provider`.
inline QQuickItem *viewOf(QQuickItem *item, QObject *provider) {
    for (QQuickItem *child : item->childItems()) {
        if (child->property("provider").value<QObject *>() == provider &&
            child->property("textScale").isValid())
            return child;
        if (QQuickItem *found = viewOf(child, provider))
            return found;
    }
    return nullptr;
}

// The base of a test that takes pictures.
class Shots : public QObject {
protected:
    void prepare() {
        m_context.cards = std::make_shared<CardDesk>();
        m_shots = qEnvironmentVariable("GLANCE_SHOTS_DIR");
        if (m_shots.isEmpty())
            m_shots = m_temp.path();
        QDir().mkpath(m_shots);
        // The television's icon theme when it is installed (the offscreen platform has no theme of its
        // own); without one the views draw discs.
        QIcon::setThemeSearchPaths(QIcon::themeSearchPaths() << QStringLiteral("/usr/share/icons"));
        QIcon::setThemeName(QStringLiteral("breeze"));
    }

    // Shows `provider` as Glance would place it on `screen` and saves the screen as `name`.png.
    // `check` looks at the view before the window closes. `video`: the picture a VideoOutput shows.
    // The offscreen software renderer draws no video, so the picture is painted where the view's
    // own VideoOutput says it shows it (its contentRect): the geometry is the view's, not the test's.
    void shoot(const QString &name, const QSize &screen, ContentProvider *provider, const ShowSpec &spec,
               Presentation presentation, const std::function<void(QQuickItem *view)> &check = {},
               const QImage &video = QImage(), bool mayElide = false) {
        const QRect rect = rectOf(
            screen, place(screen, spec, presentation, 0.05, provider->autoHeight(), provider->pictureSize()));
        QuickOverlayWindow window;
        QStringList warnings;
        connect(window.view()->engine(), &QQmlEngine::warnings, &window,
                [&warnings](const QList<QQmlError> &errors) {
                    for (const QQmlError &error : errors)
                        warnings.append(error.toString());
                });
        window.view()->engine()->addImageProvider(QStringLiteral("card"),
                                                  new CardImages(m_context.cards->pictures));
        window.view()->resize(rect.size());
        provider->setScreen(screen, 0.05);
        provider->setPresentation(presentation);
        window.setContent(provider, spec, presentation, 0, 1.0);
        // The offscreen platform has a small screen of its own; ErrorState and the corners follow it.
        if (spec.content.type == QLatin1String("card"))
            window.model()->set(spec, presentation, 0, referenceScale(screen), 1.0);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(window.view()));
        QTest::qWait(300);
        QVERIFY2(window.errors().isEmpty(), qPrintable(window.errors().join(QLatin1Char('\n'))));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
        QQuickItem *view = viewOf(window.view()->rootObject(), provider);
        QVERIFY(view);
        checkInside(view, QRectF(QPointF(0, 0), rect.size()), name);
        if (spec.content.type == QLatin1String("card"))
            checkApart(view, name);
        if (QTest::currentTestFailed())
            return;
        if (!mayElide)
            checkText(view, name);
        if (check)
            check(view);
        QImage surface = window.view()->grabWindow();
        if (!video.isNull()) {
            QQuickItem *output = findItem(view, "QQuickVideoOutput");
            QVERIFY(output);
            const QRectF where = output->mapRectToScene(output->property("contentRect").toRectF());
            QPainter onSurface(&surface);
            onSurface.setRenderHint(QPainter::SmoothPixmapTransform);
            onSurface.drawImage(where, video);
        }
        QCOMPARE(surface.size(), rect.size());
        // Inside the overscan-safe margin.
        const QRect safe =
            QRect(QPoint(0, 0), screen)
                .marginsRemoved(QMargins(qRound(0.05 * screen.width()), qRound(0.05 * screen.height()),
                                         qRound(0.05 * screen.width()), qRound(0.05 * screen.height())));
        QVERIFY(presentation == Presentation::Fullscreen && !sidePanel(spec.content) ? true
                                                                                     : safe.contains(rect));
        QImage image = programme(screen);
        QPainter painter(&image);
        painter.drawImage(rect.topLeft(), surface);
        painter.end();
        // Hardly compressed: that takes most of the time of a large one.
        const int quality = spec.content.type == QLatin1String("card") ? 90 : -1;
        QVERIFY(image.save(m_shots + QLatin1Char('/') + name + QStringLiteral(".png"), nullptr, quality));
        window.clearContent();
    }

    void screens() {
        QTest::addColumn<QSize>("screen");
        QTest::newRow("720p") << QSize(1280, 720);
        QTest::newRow("1080p") << QSize(1920, 1080);
        QTest::newRow("2160p") << QSize(3840, 2160);
    }

    // `content` as a card in the corner, in the middle and on the whole screen: card-<name>...png, after
    // `presses` of Down and, with `choose`, one of OK.
    void shootCard(const QString &name, const QSize &screen, const QJsonObject &content,
                   const std::function<void(QQuickItem *view)> &check = {}, bool mayElide = false,
                   int presses = 0, const std::function<void(ShowSpec *spec)> &change = {},
                   bool choose = false) {
        const QString size = QString::number(screen.height()) + QLatin1Char('p');
        for (const Presentation presentation :
             {Presentation::Passive, Presentation::Interactive, Presentation::Fullscreen}) {
            ShowSpec spec = cardSpec(content, presentation, m_trusted);
            if (presentation == Presentation::Interactive) {
                spec.position = QStringLiteral("center");
                spec.width = 0.5;
            }
            if (change)
                change(&spec);
            const auto provider = cardProvider(spec, m_context);
            for (int i = 0; i < presses; ++i)
                provider->handleKey(Qt::Key_Down);
            if (choose)
                provider->handleKey(Qt::Key_Return);
            QTRY_COMPARE(picturesIn(*provider), picturesOf(spec, *provider));
            shoot(QStringLiteral("card-%1-%2-%3").arg(name, presentationName(presentation), size), screen,
                  provider.get(), spec, presentation, check, QImage(), mayElide);
            if (QTest::currentTestFailed())
                return;
        }
    }

    // For the card providers; `m_trusted` is what their pictures may come from.
    ProviderContext m_context;
    QStringList m_trusted;

private:
    static int picturesIn(const ContentProvider &provider) {
        QStringList pictures = provider.property("pictures").toStringList();
        pictures.removeAll(QString());
        return static_cast<int>(pictures.size());
    }
    // How many pictures the items on the page name.
    static int picturesOf(const ShowSpec &spec, const ContentProvider &provider) {
        const QStringList labels = column(provider, QStringLiteral("label"));
        return static_cast<int>(std::count_if(
            spec.content.card.items.cbegin(), spec.content.card.items.cend(),
            [&](const CardItem &item) { return !item.image.isEmpty() && labels.contains(item.label); }));
    }

    QString m_shots;
    QTemporaryDir m_temp;
};

} // namespace testing
