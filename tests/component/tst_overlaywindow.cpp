// The QML overlay window under the offscreen platform: nothing reaches a real display.
#include "carddesk.h"
#include "cardspecs.h"
#include "overlaywindow.h"
#include "provider.h"
#include "providers/textprovider.h"

#include <QAccessible>
#include <QHash>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>

using namespace glance;

namespace {

// A provider that consumes Return, as a focused view (TV controls) would.
class KeyProvider : public TextProvider {
public:
    using TextProvider::TextProvider;
    bool handleKey(int key) override {
        ++presses;
        return key == Qt::Key_Return;
    }
    int presses = 0;
};

Content notification(const QString &icon = QString()) {
    Content content;
    content.type = QStringLiteral("notification");
    content.title = QStringLiteral("Door");
    content.message = QStringLiteral("Someone is at the door");
    content.icon = icon;
    return content;
}

bool sendKey(QWindow *window, int key, bool repeat = false) {
    QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, QString(), repeat);
    QCoreApplication::sendEvent(window, &event);
    return event.isAccepted();
}

// What was written to a temporary FILE.
QString contents(FILE *file) {
    std::rewind(file);
    QByteArray bytes;
    char buffer[4096];
    while (const size_t read = std::fread(buffer, 1, sizeof buffer, file))
        bytes.append(buffer, static_cast<qsizetype>(read));
    return QString::fromUtf8(bytes);
}

} // namespace

class OverlayWindowTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void loadsWithoutErrors() {
        QuickOverlayWindow window;
        QVERIFY2(window.errors().isEmpty(), qPrintable(window.errors().join(QLatin1Char('\n'))));
        QVERIFY(window.view()->rootObject());
        QCOMPARE(window.window(), window.view());
        QVERIFY(!window.screenSize().isEmpty());
        QCOMPARE(window.model()->position(), QStringLiteral("top_right"));
    }

    void presentationModel() {
        PresentationModel model;
        QSignalSpy changed(&model, &PresentationModel::changed);
        ShowSpec spec;
        spec.content = notification();
        spec.radius = 12;
        spec.opacity = 0.8;
        spec.position = QStringLiteral("bottom_left");
        spec.animation = QStringLiteral("slide");
        model.set(spec, Presentation::Passive, 200, 2.0, 1.25);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(model.title(), QStringLiteral("Door"));
        QCOMPARE(model.radius(), 12);
        QCOMPARE(model.opacity(), 0.8);
        QCOMPARE(model.animation(), QStringLiteral("slide"));
        QCOMPARE(model.motionMs(), 200);
        QVERIFY(!model.fullscreen());
        QCOMPARE(model.scale(), 2.0);
        QCOMPARE(model.position(), QStringLiteral("bottom_left"));
        QCOMPARE(model.textScale(), 1.25);
        // Fullscreen is square and opaque; "none" never animates.
        spec.animation = QStringLiteral("none");
        model.set(spec, Presentation::Fullscreen, 200, 1.0, 1.0);
        QCOMPARE(model.radius(), 0);
        QCOMPARE(model.opacity(), 1.0);
        QCOMPARE(model.motionMs(), 0);
        QVERIFY(model.fullscreen());
        // The quick menu stays a rounded side panel.
        spec.content.type = QStringLiteral("tv-controls");
        model.set(spec, Presentation::Fullscreen, 200, 1.0, 1.0);
        QCOMPARE(model.radius(), 12);
    }

    void contentReachesTheView() {
        QuickOverlayWindow window;
        TextProvider provider(notification(QStringLiteral("dialog-information")));
        provider.start();
        ShowSpec spec;
        spec.content = notification();
        window.setContent(&provider, spec, Presentation::Passive, 0, 1.5);
        QQuickItem *root = window.view()->rootObject();
        QCOMPARE(root->property("provider").value<QObject *>(), &provider);
        window.view()->resize(540, 200);
        window.show();
        QTRY_VERIFY(window.view()->isVisible());
        // The loader created the notification view and handed it the provider.
        QTRY_VERIFY(root->findChild<QQuickItem *>(QString(), Qt::FindChildrenRecursively));
        QVERIFY2(window.errors().isEmpty(), qPrintable(window.errors().join(QLatin1Char('\n'))));
        QCOMPARE(window.model()->title(), QStringLiteral("Door"));
        window.clearContent();
        QCOMPARE(root->property("provider").value<QObject *>(), nullptr);
        QCOMPARE(window.model()->title(), QString());

        Content sensor;
        sensor.type = QStringLiteral("sensor");
        sensor.title = QStringLiteral("Climate");
        sensor.items = {{QStringLiteral("Temperature"), QStringLiteral("21"), QStringLiteral("°C")}};
        TextProvider sensorProvider(sensor);
        sensorProvider.start();
        spec.content = sensor;
        window.setContent(&sensorProvider, spec, Presentation::Fullscreen, 150, 1.0);
        QVERIFY(window.model()->fullscreen());
        QTest::qWait(50);
        window.hide();
        QVERIFY(!window.view()->isVisible());
    }

    void everyBuiltinViewLoads() {
        QQmlEngine engine;
        const QStringList views = builtinViews(false);
        QVERIFY(views.contains(QStringLiteral("Overlay.qml")));
        QVERIFY(views.contains(QStringLiteral("CardTextView.qml")));
        QVERIFY(views.contains(QStringLiteral("CardRowsView.qml")));
        QVERIFY(views.contains(QStringLiteral("CardGridView.qml")));
        QVERIFY(views.contains(QStringLiteral("CardTableView.qml")));
        QVERIFY(views.contains(QStringLiteral("CardChartView.qml")));
        for (const QString &view : views) {
            QQmlComponent component(&engine, viewUrl(view));
            QVERIFY2(!component.isError(), qPrintable(component.errorString()));
        }
    }

    void webEngineBuildAddsTheDashboardView() {
        const QStringList plain = builtinViews(false);
        QVERIFY(!plain.contains(QStringLiteral("DashboardView.qml")));
        QCOMPARE(builtinViews(true), plain + QStringList{QStringLiteral("DashboardView.qml")});
    }

    void registryMakesEveryProvider() {
        ProviderRegistry registry;
        registerBuiltinProviders(registry, false);
        const QList<QPair<QString, QString>> types{
            {QStringLiteral("notification"), QStringLiteral("NotificationView.qml")},
            {QStringLiteral("sensor"), QStringLiteral("SensorView.qml")},
            {QStringLiteral("image"), QStringLiteral("PictureView.qml")},
            {QStringLiteral("camera"), QStringLiteral("CameraView.qml")},
            {QStringLiteral("cameras"), QStringLiteral("CamerasView.qml")},
            {QStringLiteral("video"), QStringLiteral("VideoView.qml")},
            {QStringLiteral("tv-controls"), QStringLiteral("ControlsView.qml")},
            {QStringLiteral("timer"), QStringLiteral("TimerView.qml")},
            {QStringLiteral("weather"), QStringLiteral("WeatherView.qml")},
            {QStringLiteral("card"), QStringLiteral("CardTextView.qml")}};
        for (const auto &[type, view] : types) {
            ShowSpec spec;
            spec.content.type = type;
            std::unique_ptr<ContentProvider> provider(registry.create(spec, ProviderContext(), nullptr));
            QCOMPARE(provider->view().fileName(), view);
        }
        ShowSpec unknown;
        unknown.content.type = QStringLiteral("dashboard");
        std::unique_ptr<ContentProvider> provider(registry.create(unknown, ProviderContext(), nullptr));
        QVERIFY(provider->view().isEmpty());
    }

    void selfCheck() {
        FILE *out = std::tmpfile();
        FILE *err = std::tmpfile();
        QCOMPARE(runSelfCheck(builtinViews(false), QStringLiteral("1.2.3"), out, err), 0);
        QCOMPARE(contents(out), QStringLiteral("ok 1.2.3 qt %1\n").arg(QString::fromLatin1(qVersion())));
        QCOMPARE(runSelfCheck({QStringLiteral("Missing.qml")}, QStringLiteral("1.2.3"), out, err), 1);
        QVERIFY(contents(err).startsWith(QStringLiteral("self-check failed:\n")));
        QVERIFY(contents(err).contains(QStringLiteral("Missing.qml")));
        std::fclose(out);
        std::fclose(err);
    }

    void selfCheckWithoutQtMultimedia() {
        // A view whose import is not there, as CameraView.qml is without Qt Multimedia's QML module, and
        // one that uses it, as CamerasView.qml does.
        const QStringList views{QStringLiteral("CardTextView.qml"), QStringLiteral("NoMultimedia.qml"),
                                QStringLiteral("UsesNoMultimedia.qml")};
        FILE *out = std::tmpfile();
        FILE *err = std::tmpfile();
        QCOMPARE(runSelfCheck(views, QStringLiteral("1.2.3"), out, err), 0);
        QVERIFY(contents(out).startsWith(QStringLiteral("ok 1.2.3 ")));
        QCOMPARE(contents(err),
                 QStringLiteral("Qt Multimedia's QML module is not installed; without it these do not "
                                "show: NoMultimedia.qml, UsesNoMultimedia.qml\n"));
        // Any other view that does not load still fails it.
        QCOMPARE(runSelfCheck(views + QStringList{QStringLiteral("Missing.qml")}, QStringLiteral("1.2.3"),
                              out, err),
                 1);
        std::fclose(out);
        std::fclose(err);
    }

    void textProviders() {
        Content sensor;
        sensor.type = QStringLiteral("sensor");
        sensor.items = {{QStringLiteral("A"), QStringLiteral("1"), QString()},
                        {QStringLiteral("B"), QStringLiteral("2"), QStringLiteral("W")}};
        TextProvider provider(sensor);
        QCOMPARE(provider.view(), viewUrl(QStringLiteral("SensorView.qml")));
        QCOMPARE(provider.autoHeight(), 96 + 2 * 56);
        QCOMPARE(provider.items().size(), 2);
        QSignalSpy status(&provider, &ContentProvider::statusChanged);
        provider.start();
        provider.start();
        QCOMPARE(status.size(), 1);
        QCOMPARE(provider.status(), QStringLiteral("ready"));
        TextProvider plain(notification());
        QCOMPARE(plain.view(), viewUrl(QStringLiteral("NotificationView.qml")));
        QCOMPARE(plain.autoHeight(), 200);
    }

    void iconImages() {
        QuickOverlayWindow window;
        auto *icons = dynamic_cast<QQuickImageProvider *>(
            window.view()->engine()->imageProvider(QStringLiteral("icon")));
        QVERIFY(icons);
        QSize size;
        icons->requestPixmap(QStringLiteral("no-such-icon-anywhere"), &size, QSize(32, 16));
        icons->requestPixmap(QStringLiteral("no-such-icon-anywhere"), &size, QSize());
        // Without an icon theme the pixmap is empty; the size is reported either way.
        QVERIFY(size.width() == 0 || size.width() == 64);
        // name@rrggbb: one colour wherever the icon (or the disc that stands in for it) is drawn.
        const QPixmap tinted =
            icons->requestPixmap(QStringLiteral("no-such-icon-anywhere@ff0000"), &size, QSize(32, 32));
        const QImage image = tinted.toImage().convertToFormat(QImage::Format_ARGB32);
        int drawn = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.alpha() < 128)
                    continue;
                ++drawn;
                QVERIFY(pixel.red() >= 250 && pixel.green() <= 5 && pixel.blue() <= 5);
            }
        }
        QVERIFY(image.isNull() || drawn > 0);
    }

    void keys() {
        QuickOverlayWindow window;
        QSignalSpy back(&window, &OverlayWindow::backRequested);
        KeyProvider provider(notification());
        ShowSpec spec;
        spec.content = notification();
        window.setContent(&provider, spec, Presentation::Interactive, 0, 1.0);
        // The provider consumes Return; back keys go one step back; anything else passes.
        QVERIFY(sendKey(window.view(), Qt::Key_Return));
        QCOMPARE(back.size(), 0);
        // Also while it is held: Louder in the quick menu goes on.
        const int presses = provider.presses;
        QVERIFY(sendKey(window.view(), Qt::Key_Return, true));
        QCOMPARE(provider.presses, presses + 1);
        sendKey(window.view(), Qt::Key_Escape);
        sendKey(window.view(), Qt::Key_Back);
        QCOMPARE(back.size(), 2);
        sendKey(window.view(), Qt::Key_A);
        QCOMPARE(back.size(), 2);
        // Without content, back still works.
        window.clearContent();
        sendKey(window.view(), Qt::Key_Return);
        sendKey(window.view(), Qt::Key_Escape);
        QCOMPARE(back.size(), 3);
        // Other events pass through.
        QEvent other(QEvent::User);
        QCoreApplication::sendEvent(window.view(), &other);
        QVERIFY(isBackKey(Qt::Key_Escape));
        QVERIFY(!isBackKey(Qt::Key_Return));
    }

    void lostOnlyWhenNotHidden() {
        QuickOverlayWindow window;
        QSignalSpy lost(&window, &OverlayWindow::lost);
        window.show();
        window.hide();
        QCOMPARE(lost.size(), 0);
        window.show();
        // The compositor closed it (the output went away).
        window.view()->setVisible(false);
        QCOMPARE(lost.size(), 1);
    }

    // The remote on a card in the real window: the row in focus is the filled one, the page turns, and
    // Back is left to the service.
    void cardKeys() {
        QuickOverlayWindow window;
        QSignalSpy back(&window, &OverlayWindow::backRequested);
        const ShowSpec spec = testing::cardSpec(
            testing::cardJson(QStringLiteral("list"), testing::films(3),
                              {{QStringLiteral("expires"), 60}, {QStringLiteral("page_size"), 2}}),
            Presentation::Interactive);
        const auto provider = testing::cardProvider(spec);
        window.view()->resize(540, provider->autoHeight());
        window.setContent(provider.get(), spec, Presentation::Interactive, 0, 1.0);
        window.show();
        // The labels of the rows with the focus.
        const auto focused = [&window] {
            QStringList labels;
            const auto *rows = window.view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("rows"));
            const QList<QQuickItem *> children = rows ? rows->childItems() : QList<QQuickItem *>();
            for (QQuickItem *row : children) {
                if (row->property("hasFocus").toBool() && row->property("color") == QColor(Qt::white))
                    labels.append(row->property("entry").toMap().value(QStringLiteral("label")).toString());
            }
            return labels;
        };
        QTRY_COMPARE(focused(), QStringList{QStringLiteral("Film 1")});
        QVERIFY(sendKey(window.view(), Qt::Key_Down));
        QCOMPARE(focused(), QStringList{QStringLiteral("Film 2")});
        QVERIFY(sendKey(window.view(), Qt::Key_Down));
        QTRY_COMPARE(focused(), QStringList{QStringLiteral("Film 3")});
        QVERIFY(sendKey(window.view(), Qt::Key_Up));
        QTRY_COMPARE(focused(), QStringList{QStringLiteral("Film 2")});
        QCOMPARE(back.size(), 0);
        sendKey(window.view(), Qt::Key_Escape);
        QCOMPARE(back.size(), 1);
        window.clearContent();
    }

    // What a screen reader gets from the views: roles and names, and where the focus is.
    void cardsSpeak_data() {
        QTest::addColumn<QJsonObject>("content");
        QTest::addColumn<QStringList>("spoken");
        const QJsonObject more{
            {QStringLiteral("summary"), QStringLiteral("In short")},
            {QStringLiteral("expires"), 60},
            {QStringLiteral("page_size"), 2},
            {QStringLiteral("actions"), QJsonArray{testing::cardAction(QStringLiteral("More"))}}};
        const QString pane = QStringLiteral("pane Tonight. In short");
        const QString button = QStringLiteral("button More");
        QTest::newRow("sensor") << testing::cardJson(QStringLiteral("key_value"), testing::readings(2))
                                << QStringList{QStringLiteral("pane Tonight (focus)"),
                                               QStringLiteral("row Reading 1: 1 °C"),
                                               QStringLiteral("row Reading 2: 2 °C")};
        QTest::newRow("rows") << testing::cardJson(QStringLiteral("key_value"), testing::readings(3), more)
                              << QStringList{pane, QStringLiteral("row Reading 1: 1 °C"),
                                             QStringLiteral("row Reading 2: 2 °C"),
                                             button + QStringLiteral(" (focus)"),
                                             QStringLiteral("text Page 1 of 2")};
        QTest::newRow("list") << testing::cardJson(QStringLiteral("list"), testing::films(2), more)
                              << QStringList{pane, QStringLiteral("row Film 1, 1921 (focus)"),
                                             QStringLiteral("row Film 2, 1922"), button};
        QTest::newRow("grid") << testing::cardJson(QStringLiteral("poster_grid"), testing::films(2), more)
                              << QStringList{pane, QStringLiteral("row Film 1, 1921 (focus)"),
                                             QStringLiteral("row Film 2, 1922"), button};
        QJsonObject table = more;
        table.insert(QStringLiteral("columns"), QJsonArray{QStringLiteral("A"), QStringLiteral("B")});
        QTest::newRow("comparison") << testing::cardJson(QStringLiteral("comparison"),
                                                         {testing::compared(QStringLiteral("Year"),
                                                                            {QStringLiteral("1922"),
                                                                             QStringLiteral("1927")})},
                                                         table)
                                    << QStringList{pane, QStringLiteral("row Year: A 1922, B 1927"),
                                                   button + QStringLiteral(" (focus)")};
        QTest::newRow("chart") << testing::cardJson(QStringLiteral("chart"),
                                                    testing::bars({{QStringLiteral("Mon"), -3}}), more)
                               << QStringList{pane, QStringLiteral("row Mon: -3"),
                                              button + QStringLiteral(" (focus)")};
        const QJsonArray texts = testing::textItems({QStringLiteral("Boil"), QStringLiteral("Drain")});
        QTest::newRow("steps") << testing::cardJson(QStringLiteral("steps"), texts, more)
                               << QStringList{pane, QStringLiteral("row 1. Boil"),
                                              QStringLiteral("row 2. Drain"),
                                              button + QStringLiteral(" (focus)")};
        QTest::newRow("text") << testing::cardJson(QStringLiteral("text"), texts, more)
                              << QStringList{pane, QStringLiteral("text Boil"), QStringLiteral("text Drain"),
                                             button + QStringLiteral(" (focus)")};
        QJsonObject offline = more;
        offline.insert(QStringLiteral("state"), QStringLiteral("offline"));
        QTest::newRow("not ready") << testing::cardJson(QStringLiteral("list"), {}, offline)
                                   << QStringList{pane, button + QStringLiteral(" (focus)")};
    }

    void cardsSpeak() {
        QFETCH(QJsonObject, content);
        QFETCH(QStringList, spoken);
        const ShowSpec spec = testing::cardSpec(content, Presentation::Interactive);
        const auto provider = testing::cardProvider(spec);
        QCOMPARE(spokenBy(provider.get(), spec), spoken);
    }

    // A choice that was not delivered is said on the screen and to a screen reader, and nothing moves.
    void undeliveredChoiceIsSaid() {
        ProviderContext context;
        context.cards = std::make_shared<CardDesk>();
        context.cards->select = [](const QString &, const std::function<void()> &failed) { failed(); };
        const ShowSpec spec =
            testing::cardSpec(testing::cardJson(QStringLiteral("list"), testing::films(2),
                                                {{QStringLiteral("expires"), 60},
                                                 {QStringLiteral("actions"),
                                                  QJsonArray{testing::cardAction(QStringLiteral("More"))}}}),
                              Presentation::Interactive);
        const auto provider = testing::cardProvider(spec, context);
        QuickOverlayWindow window;
        window.view()->resize(540, provider->autoHeight());
        window.setContent(provider.get(), spec, Presentation::Interactive, 0, 1.0);
        window.show();
        const auto item = [&window](const char *name) {
            return window.view()->rootObject()->findChild<QQuickItem *>(QLatin1String(name));
        };
        QTRY_VERIFY(item("sentence") && item("actions"));
        QTRY_COMPARE(window.view()->rootObject()->width(), 540.0);
        QVERIFY(!item("sentence")->isVisible());
        const double buttons = item("actions")->mapToScene(QPointF()).y();
        QVERIFY(sendKey(window.view(), Qt::Key_Return));
        QTRY_VERIFY(item("sentence")->isVisible());
        QCOMPARE(item("sentence")->property("text").toString(),
                 QStringLiteral("Home Assistant did not answer"));
        QVERIFY(!item("sentence")->property("truncated").toBool());
        QTest::qWait(50);
        QCOMPARE(item("actions")->mapToScene(QPointF()).y(), buttons);
        window.clearContent();
        QCOMPARE(spokenBy(provider.get(), spec),
                 (QStringList{QStringLiteral("pane Tonight"), QStringLiteral("row Film 1, 1921 (focus)"),
                              QStringLiteral("row Film 2, 1922"), QStringLiteral("button More"),
                              QStringLiteral("text Home Assistant did not answer")}));
    }

    // The same view, for a sensor overlay.
    void sensorSpeaks() {
        ShowSpec spec;
        spec.content.type = QStringLiteral("sensor");
        spec.content.title = QStringLiteral("Climate");
        spec.content.items = {{QStringLiteral("Hall"), QStringLiteral("21"), QStringLiteral("°C")},
                              {QStringLiteral("Door"), QStringLiteral("shut"), QString()}};
        TextProvider provider(spec.content);
        provider.start();
        QCOMPARE(spokenBy(&provider, spec),
                 (QStringList{QStringLiteral("pane Climate"), QStringLiteral("row Hall: 21 °C"),
                              QStringLiteral("row Door: shut")}));
    }

private:
    // The items below `item` with a role and a name of their own, in order. The texts inside a row or a
    // button repeat it, and a title repeats its pane.
    static void collectSpoken(QQuickItem *item, QStringList *spoken) {
        static const QHash<QAccessible::Role, QString> roles{
            {QAccessible::Pane, QStringLiteral("pane ")},
            {QAccessible::ListItem, QStringLiteral("row ")},
            {QAccessible::Button, QStringLiteral("button ")},
            {QAccessible::StaticText, QStringLiteral("text ")}};
        for (QQuickItem *child : item->childItems()) {
            if (!child->isVisible())
                continue;
            QAccessibleInterface *reader = QAccessible::queryAccessibleInterface(child);
            const QString role = reader ? roles.value(reader->role()) : QString();
            const QString name = role.isEmpty() ? QString() : reader->text(QAccessible::Name);
            const bool repeated = reader && reader->role() == QAccessible::StaticText && !spoken->isEmpty() &&
                                  spoken->first().contains(child->property("text").toString());
            if (!name.isEmpty() && !repeated)
                spoken->append(role + name +
                               (reader->state().focused ? QStringLiteral(" (focus)") : QString()));
            if (role.isEmpty() || reader->role() == QAccessible::Pane)
                collectSpoken(child, spoken);
        }
    }

    static QStringList spokenBy(ContentProvider *provider, const ShowSpec &spec) {
        QuickOverlayWindow window;
        window.view()->resize(540, 700);
        window.setContent(provider, spec, Presentation::Interactive, 0, 1.0);
        window.show();
        QStringList spoken;
        if (QTest::qWaitForWindowExposed(window.view())) {
            // Not the sentence of ErrorState, which the pane says.
            collectSpoken(window.view()->rootObject(), &spoken);
        }
        window.clearContent();
        return spoken;
    }
};

QTEST_MAIN(OverlayWindowTest)
#include "tst_overlaywindow.moc"
