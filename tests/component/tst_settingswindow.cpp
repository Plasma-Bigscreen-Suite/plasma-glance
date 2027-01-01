// The settings window with its real view (offscreen), driven with remote keys only: one window at a
// time, the lock, a walk over every page that checks the focus is always on exactly one item, every
// setting changed by keys, and a screenshot of every page. Screenshots go to $GLANCE_SHOTS_DIR when
// it is set (PNG files, 1920x1080), else to a temporary folder. There is no input method offscreen:
// the on-screen keyboard's text comes as input method events, its Enter as a key, and the part of
// the window it covers is set on the model (and drawn into the screenshots).
#include "fakescreensaver.h"
#include "fakesystemd.h"
#include "harness.h"
#include "iconimages.h"
#include "settingswindow.h"
#include "stubhome.h"
#include "updatetimer.h"

#include <QAccessible>
#include <QDir>
#include <QIcon>
#include <QInputMethodEvent>
#include <QJsonArray>
#include <QPainter>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>

#include <algorithm>

using namespace testing;
using glance::SettingsWindow;

namespace {

struct Fixture {
    explicit Fixture(const QByteArray &settings = R"({"motion": "none"})") : harness(1500, settings) {
        QVERIFY(systemd.start());
        // The updater staged a release last night and could not switch to it.
        glance::UpdateRecord record;
        record.checked = QStringLiteral("2026-12-06T04:41:00Z");
        record.result = QStringLiteral("Found v1.3.0, staged");
        record.staged = QStringLiteral("v1.3.0");
        record.reason = QStringLiteral("waiting until nothing is showing");
        QVERIFY(writeFile(data.path() + QStringLiteral("/update-state.json"),
                          glance::updateRecordToJson(record)));
        updates = std::make_unique<glance::UpdateTimer>(QDBusConnection::sessionBus(), 2000, data.path(),
                                                        QStringLiteral("1.2.3"));
        QTRY_VERIFY(updates->state() == glance::UpdateTimer::State::On);
        window = std::make_unique<SettingsWindow>(*harness.settings, *harness.service, *harness.bridge,
                                                  *updates, *harness.lock);
    }

    QQuickView *openView() {
        if (!window->open())
            return nullptr;
        QQuickView *view = window->view();
        view->showNormal();
        view->resize(1920, 1080);
        if (!QTest::qWaitForWindowExposed(view))
            return nullptr;
        return view;
    }

    FakeSystemd systemd;
    Harness harness;
    QTemporaryDir data;
    std::unique_ptr<glance::UpdateTimer> updates;
    std::unique_ptr<SettingsWindow> window;
};

// Every visible item that can hold the focus (it has a "focused" property), and how many hold it.
void collect(QQuickItem *item, int *focused, int *count) {
    if (!item->isVisible())
        return;
    const QVariant value = item->property("focused");
    if (value.isValid()) {
        ++*count;
        *focused += value.toBool() ? 1 : 0;
    }
    for (QQuickItem *child : item->childItems())
        collect(child, focused, count);
}

int focusedItems(QQuickItem *root, int *focusable) {
    int focused = 0;
    *focusable = 0;
    collect(root, &focused, focusable);
    return focused;
}

// Shows a camera whose stream comes from `origin`; Glance refuses it while the origin is not trusted.
QJsonObject cameraFrom(const QString &id, const QString &origin) {
    const QJsonObject source{
        {QStringLiteral("kind"), QStringLiteral("mjpeg")},
        {QStringLiteral("url"), origin + QStringLiteral("/api/camera_proxy_stream/camera.door")}};
    return {{QStringLiteral("id"), id},
            {QStringLiteral("command"), QStringLiteral("show")},
            {QStringLiteral("content"), QJsonObject{{QStringLiteral("type"), QStringLiteral("camera")},
                                                    {QStringLiteral("entity"), QStringLiteral("camera.door")},
                                                    {QStringLiteral("sources"), QJsonArray{source}}}}};
}

} // namespace

class SettingsWindowTest : public QObject {
    Q_OBJECT

    QString m_shots;
    QTemporaryDir m_temp;

    void key(QQuickView *view, int key, int times = 1) {
        for (int i = 0; i < times; ++i)
            QTest::keyClick(view, static_cast<Qt::Key>(key));
    }

    // Text as the on-screen keyboard sends it: one key event per character.
    void type(QQuickView *view, const QString &text) {
        for (const QChar c : text)
            QTest::keyClick(view, c.toLatin1());
    }

    // Text as the on-screen keyboard sends it: committed by the input method.
    void commit(QQuickItem *field, const QString &text) {
        QInputMethodEvent event;
        event.setCommitString(text);
        QCoreApplication::sendEvent(field, &event);
    }

    void shoot(QQuickView *view, const QString &name, const QRectF &keyboard = QRectF()) {
        // Let the view settle.
        QTest::qWait(150);
        QImage image = view->grabWindow();
        QCOMPARE(image.size(), QSize(1920, 1080));
        // Where the on-screen keyboard would be.
        if (!keyboard.isEmpty()) {
            QPainter painter(&image);
            painter.fillRect(keyboard, QColor(0x3a, 0x40, 0x4c));
            painter.setPen(Qt::white);
            QFont font = painter.font();
            font.setPixelSize(32);
            painter.setFont(font);
            painter.drawText(keyboard, Qt::AlignCenter, QStringLiteral("On-screen keyboard (simulated)"));
        }
        QVERIFY(image.save(m_shots + QLatin1Char('/') + name + QStringLiteral(".png")));
    }

    // Exactly one item has the focus, except while the text field has it.
    void checkFocus(QQuickView *view) {
        int focusable = 0;
        QCOMPARE(focusedItems(view->rootObject(), &focusable), 1);
        QVERIFY(focusable >= 2);
    }

private Q_SLOTS:
    void initTestCase() {
        m_shots = qEnvironmentVariable("GLANCE_SHOTS_DIR");
        if (m_shots.isEmpty())
            m_shots = m_temp.path();
        QDir().mkpath(m_shots);
    }

    void oneWindowAndBackCloses() {
        Fixture f;
        QSignalSpy open(f.window.get(), &SettingsWindow::openChanged);
        QVERIFY(!f.window->view());
        QQuickView *view = f.openView();
        QVERIFY(view);
        QCOMPARE(view->title(), QStringLiteral("Glance Settings"));
        QVERIFY2(view->errors().isEmpty(), qPrintable(view->errors().value(0).toString()));
        QVERIFY(f.window->open());
        QCOMPARE(f.window->view(), view);
        QCOMPARE(open.size(), 1);
        key(view, Qt::Key_Escape);
        QTRY_VERIFY(!f.window->view());
        QVERIFY(!f.window->model());
        QCOMPARE(open.size(), 2);
        f.window->close();
        QCOMPARE(open.size(), 2);
    }

    void theLock() {
        Fixture f;
        FakeScreenSaver saver(false);
        QVERIFY(saver.start());
        QVERIFY(f.openView());
        saver.setActive(true);
        QTRY_VERIFY(!f.window->view());
        QVERIFY(!f.window->open());
        QVERIFY(!f.window->view());
        saver.setActive(false);
        QTRY_VERIFY(!f.harness.lock->locked());
        QVERIFY(f.window->open());
    }

    void walkEveryPageWithKeysOnly() {
        Fixture f;
        QQuickView *view = f.openView();
        QVERIFY(view);
        glance::SettingsController *model = f.window->model();
        const glance::Settings &settings = f.harness.settings->settings();

        // Opening focuses the first section.
        QCOMPARE(model->page(), QStringLiteral("sections"));
        checkFocus(view);
        shoot(view, QStringLiteral("01-sections"));
        for (int i = 0; i < 4; ++i) {
            key(view, Qt::Key_Down);
            checkFocus(view);
            QCOMPARE(model->section(), i + 1);
        }
        key(view, Qt::Key_Up, 4);

        // Overlays: every row gets the focus, every value changes in place.
        key(view, Qt::Key_Return);
        checkFocus(view);
        shoot(view, QStringLiteral("02-overlays"));
        key(view, Qt::Key_Right);
        QCOMPARE(settings.defaultPosition, QStringLiteral("top_left"));
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("choices"));
        checkFocus(view);
        shoot(view, QStringLiteral("03-position-choices"));
        for (int i = 0; i < 6; ++i) {
            key(view, Qt::Key_Down);
            checkFocus(view);
        }
        key(view, Qt::Key_Return);
        QCOMPARE(settings.defaultPosition, QStringLiteral("center"));
        // Returning from the sub-page restores the row.
        QCOMPARE(model->row(), 0);
        key(view, Qt::Key_Down);
        checkFocus(view);
        key(view, Qt::Key_Left);
        QCOMPARE(settings.defaultDuration, 20);
        key(view, Qt::Key_Down);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QVERIFY(!settings.defaultPauseMedia);

        // Appearance.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Right);
        checkFocus(view);
        key(view, Qt::Key_Right);
        QCOMPARE(settings.motion, QStringLiteral("full"));
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Left);
        QCOMPARE(settings.overscan, 0.04);
        key(view, Qt::Key_Down);
        checkFocus(view);
        key(view, Qt::Key_Right, 2);
        QCOMPARE(settings.textScale, 1.25);
        shoot(view, QStringLiteral("04-appearance"));

        // Sources: a list, its text entry by a keyboard and by the on-screen keyboard, a
        // confirmation.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        checkFocus(view);
        shoot(view, QStringLiteral("05-sources"));
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("list"));
        checkFocus(view);
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("entry"));
        auto *entry = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("settingsEntry"));
        QVERIFY(entry);
        // The field has the focus at once, without the on-screen keyboard: focus alone never asks
        // for it, so an attached keyboard types straight in.
        QTRY_VERIFY(entry->hasActiveFocus());
        QVERIFY(!entry->property("activeFocusOnPress").toBool());
        QVERIFY(!model->keyboardShown());
        auto *accessible = QAccessible::queryAccessibleInterface(entry);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::EditableText);
        QCOMPARE(accessible->text(QAccessible::Name), model->pageTitle());
        QCOMPARE(entry->property("placeholderText").toString(), model->editPlaceholder());
        QVERIFY(model->hint().contains(QStringLiteral("OK: on-screen keyboard")));
        QVERIFY(Qt::InputMethodHints(entry->property("inputMethodHints").toInt())
                    .testFlag(Qt::ImhUrlCharactersOnly));
        checkFocus(view);
        shoot(view, QStringLiteral("06-origin-entry"));
        type(view, QStringLiteral("https://ha.lan:8123"));
        QCOMPARE(entry->property("text").toString(), QStringLiteral("https://ha.lan:8123"));
        // Left and Right move the caret; past either end they do nothing else.
        key(view, Qt::Key_Left, 5);
        QCOMPARE(entry->property("cursorPosition").toInt(), 14);
        key(view, Qt::Key_Right, 9);
        QCOMPARE(entry->property("cursorPosition").toInt(), 19);
        key(view, Qt::Key_Left, 25);
        QCOMPARE(entry->property("cursorPosition").toInt(), 0);
        QCOMPARE(model->page(), QStringLiteral("entry"));
        QCOMPARE(model->section(), 2);
        key(view, Qt::Key_End);
        // Down goes to Save, Right to Cancel, Up back to the field.
        key(view, Qt::Key_Down);
        QCOMPARE(model->entryButton(), 0);
        QTRY_VERIFY(view->rootObject()->hasActiveFocus());
        checkFocus(view);
        shoot(view, QStringLiteral("07-origin-save"));
        key(view, Qt::Key_Right);
        QCOMPARE(model->entryButton(), 1);
        checkFocus(view);
        key(view, Qt::Key_Up);
        QCOMPARE(model->entryButton(), -1);
        QTRY_VERIFY(entry->hasActiveFocus());
        checkFocus(view);
        // OK on Save adds it.
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        QCOMPARE(settings.trustedOrigins, QStringList{QStringLiteral("https://ha.lan:8123")});
        QCOMPARE(model->page(), QStringLiteral("list"));
        QTRY_VERIFY(view->rootObject()->hasActiveFocus());
        checkFocus(view);
        shoot(view, QStringLiteral("08-origins-list"));
        // OK on the untouched field opens the on-screen keyboard; the window keeps above it.
        key(view, Qt::Key_Up);
        key(view, Qt::Key_Return);
        QTRY_VERIFY(entry->hasActiveFocus());
        QCOMPARE(entry->property("text").toString(), QString());
        key(view, Qt::Key_Return);
        QVERIFY(model->keyboardShown());
        QVERIFY(model->hint().contains(QStringLiteral("Back: hide the keyboard")));
        const QRectF keyboard(474, 712, 972, 368);
        model->setKeyboardRect(keyboard);
        QVERIFY(entry->hasActiveFocus());
        commit(entry, QStringLiteral("ftp://x"));
        QCOMPARE(entry->property("text").toString(), QStringLiteral("ftp://x"));
        shoot(view, QStringLiteral("09-origin-on-screen-keyboard"), keyboard);
        // Its Enter saves; a refusal keeps the page, the text and the keyboard.
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("entry"));
        QVERIFY(model->message().startsWith(QStringLiteral("That is not an origin")));
        QVERIFY(model->keyboardShown());
        shoot(view, QStringLiteral("10-origin-refused"), keyboard);
        // Back hides the keyboard and stays; Back again leaves without adding.
        key(view, Qt::Key_Escape);
        QVERIFY(!model->keyboardShown());
        QCOMPARE(model->page(), QStringLiteral("entry"));
        QCOMPARE(entry->property("text").toString(), QStringLiteral("ftp://x"));
        key(view, Qt::Key_Escape);
        QCOMPARE(model->page(), QStringLiteral("list"));
        QCOMPARE(settings.trustedOrigins.size(), 1);
        model->setKeyboardRect(QRectF());
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("confirm"));
        checkFocus(view);
        // The earlier refusal is not shown with the question.
        QCOMPARE(model->message(), QString());
        shoot(view, QStringLiteral("11-remove-confirm"));
        key(view, Qt::Key_Right);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QVERIFY(settings.trustedOrigins.isEmpty());
        key(view, Qt::Key_Escape);
        // Cameras.
        key(view, Qt::Key_Down);
        checkFocus(view);
        key(view, Qt::Key_Return);
        key(view, Qt::Key_Return);
        QTRY_VERIFY(entry->hasActiveFocus());
        QCOMPARE(entry->property("text").toString(), QString());
        // A keyboard's Enter on a changed text saves.
        type(view, QStringLiteral("camera.garden"));
        key(view, Qt::Key_Return);
        QCOMPARE(settings.cameras, QStringList{QStringLiteral("camera.garden")});
        key(view, Qt::Key_Escape);

        // Updates.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        checkFocus(view);
        key(view, Qt::Key_Left);
        QTRY_COMPARE(f.updates->state(), glance::UpdateTimer::State::Off);
        key(view, Qt::Key_Down);
        checkFocus(view);
        auto *updateCard = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("settingsUpdateInfo"));
        QVERIFY(updateCard && updateCard->isVisible());
        QCOMPARE(model->rows().at(1).toMap().value(QStringLiteral("hint")).toString(),
                 QStringLiteral("Switch to the staged v1.3.0 now"));
        QCOMPARE(model->updateInfo().at(1).toMap().value(QStringLiteral("value")).toString(),
                 QStringLiteral("v1.3.0, automatic updates are off"));
        shoot(view, QStringLiteral("12-updates"));

        // Try and reset.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QCOMPARE(model->message(), QStringLiteral("Test notification shown"));
        shoot(view, QStringLiteral("13-try"));
        key(view, Qt::Key_Down, 2);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("confirm"));
        shoot(view, QStringLiteral("14-reset-confirm"));
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        QCOMPARE(settings.textScale, 1.0);
        QVERIFY(settings.cameras.isEmpty());
        // Back to the top and closed.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Escape);
        QTRY_VERIFY(!f.window->view());
    }

    // A camera from an origin that is not trusted: the status card says one waits, Sources offers it
    // first, and allowing it takes OK, Down and OK, with Cancel focused at first.
    void allowAPendingOriginByKeys() {
        Fixture f;
        const QString ha = QStringLiteral("http://homeassistant.local:8123");
        QCOMPARE(codeOf(f.harness.run(cameraFrom(QStringLiteral("a"), ha))), QStringLiteral("untrusted"));
        f.harness.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QQuickView *view = f.openView();
        QVERIFY(view);
        glance::SettingsController *model = f.window->model();
        key(view, Qt::Key_Down, 2);
        checkFocus(view);
        shoot(view, QStringLiteral("12-sources-pending"));
        key(view, Qt::Key_Return);
        checkFocus(view);
        QCOMPARE(model->rows().at(0).toMap().value(QStringLiteral("key")).toString(),
                 QStringLiteral("allow_origin"));
        shoot(view, QStringLiteral("13-allow-origin-row"));
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("confirm"));
        QCOMPARE(model->item(), 0);
        checkFocus(view);
        shoot(view, QStringLiteral("14-allow-origin-confirm"));
        key(view, Qt::Key_Down);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QCOMPARE(f.harness.settings->settings().trustedOrigins, QStringList{ha});
        QCOMPARE(model->page(), QStringLiteral("rows"));
        checkFocus(view);
        shoot(view, QStringLiteral("15-allowed"));
        key(view, Qt::Key_Escape, 2);
        QTRY_VERIFY(!f.window->view());
    }

    void aLongRecordStaysOnTheCard_data() {
        QTest::addColumn<int>("overscan");
        for (int percent = 0; percent <= 15; ++percent)
            QTest::addRow("margin %d %%", percent) << percent;
    }

    // The updater may write a thousand characters (why a release cannot be installed, and the packages
    // to install). At every edge margin the card then is no taller than with the usual records, which
    // are whole, and stays clear of the hint bar.
    void aLongRecordStaysOnTheCard() {
        QFETCH(int, overscan);
        Fixture f("{\"motion\": \"none\", \"overscan\": " + QByteArray::number(overscan / 100.0) + "}");
        const auto find = [&f](const char *name) {
            return f.window->view()->rootObject()->findChild<QQuickItem *>(QLatin1String(name));
        };
        const auto lastValue = [&find]() -> QQuickItem * {
            for (QQuickItem *row : find("settingsUpdateInfo")->childItems().first()->childItems()) {
                for (QQuickItem *text : row->childItems()) {
                    if (text->objectName() == QLatin1String("settingsUpdateValue2"))
                        return text;
                }
            }
            return nullptr;
        };
        qreal usualHeight = 0;
        const auto check = [&](const QString &result, const QString &staged, const QString &picture) {
            glance::UpdateRecord record;
            record.checked = QStringLiteral("2026-12-06T04:41:00Z");
            record.result = result;
            record.staged = staged;
            record.reason = QStringLiteral("waiting until nothing is showing");
            QVERIFY(writeFile(f.data.path() + QStringLiteral("/update-state.json"),
                              glance::updateRecordToJson(record)));
            QQuickView *view = f.openView();
            QVERIFY(view);
            key(view, Qt::Key_Down, 3);
            QTest::qWait(50);
            if (!picture.isEmpty())
                shoot(view, picture);
            QQuickItem *card = find("settingsUpdateInfo");
            QVERIFY(card->isVisible());
            QVERIFY(lastValue());
            QVERIFY(lastValue()->property("text").toString().endsWith(result));
            QCOMPARE(lastValue()->property("truncated").toBool(), result.size() == 1000);
            const qreal bottom = card->mapRectToItem(view->rootObject(), card->boundingRect()).bottom();
            const qreal hint = find("settingsHint")->y();
            QVERIFY2(bottom <= hint, qPrintable(QStringLiteral("%1 > %2").arg(bottom).arg(hint)));
            if (result.size() == 1000)
                QVERIFY2(card->height() <= usualHeight,
                         qPrintable(QStringLiteral("%1 > %2").arg(card->height()).arg(usualHeight)));
            else
                usualHeight = std::max(usualHeight, card->height());
            f.window->close();
            QTRY_VERIFY(!f.window->view());
        };
        const QString waiting = QStringLiteral("v1.3.0");
        check(QStringLiteral("Up to date (latest: v1.2.3)"), QString(), QString());
        check(QStringLiteral("v1.3.0 did not work here before; staying on 1.2.3"), QString(), QString());
        check(QStringLiteral("The installer is missing; install Plasma Glance again"), QString(), QString());
        check(QStringLiteral("Found v1.3.0, staged"), waiting, QString());
        QString why = QStringLiteral("v1.3.0 cannot be installed here: ");
        while (why.size() < 1000)
            why += QStringLiteral("qt6-qtdeclarative-devel ");
        why = why.left(999) + QLatin1Char('x');
        check(why, QString(), QStringLiteral("long-record-%1").arg(overscan));
        check(why, waiting, QStringLiteral("long-record-staged-%1").arg(overscan));
    }

    void nothingIsCutOffAtAnyEdgeMargin_data() {
        QTest::addColumn<int>("overscan");
        QTest::newRow("no margin") << 0;
        QTest::newRow("default") << 5;
        QTest::newRow("largest margin") << 15;
    }

    // On every page and sub-page, at the smallest, the default and the largest edge margin: no
    // text is cut short, the focused item (outline and larger size) is whole inside its list, and
    // the sections stay clear of the message line.
    void nothingIsCutOffAtAnyEdgeMargin() {
        QFETCH(int, overscan);
        // Long entries, so that values and list labels have to wrap.
        const QByteArray settings =
            "{\"motion\": \"none\", \"overscan\": " + QByteArray::number(overscan / 100.0) +
            ", \"trusted_origins\": [\"https://home-assistant.living-room.example.internal:8123\", "
            "\"https://a.lan\"], \"cameras\": [\"camera.front_door_doorbell_high_resolution_stream\"]}";
        Fixture f(settings);
        QCOMPARE(qRound(f.harness.settings->settings().overscan * 100), overscan);
        // A long origin waits to be allowed: its row and question have to wrap too.
        QCOMPARE(codeOf(f.harness.run(cameraFrom(
                     QStringLiteral("a"),
                     QStringLiteral("https://home-assistant-upstairs.living-room.example.internal:8123")))),
                 QStringLiteral("untrusted"));
        f.harness.run(command(QStringLiteral("d"), QStringLiteral("dismiss")));
        QQuickView *view = f.openView();
        QVERIFY(view);
        glance::SettingsController *model = f.window->model();
        QQuickItem *root = view->rootObject();
        auto *sections = root->findChild<QQuickItem *>(QStringLiteral("settingsSections"));
        auto *rows = root->findChild<QQuickItem *>(QStringLiteral("settingsRows"));
        auto *items = root->findChild<QQuickItem *>(QStringLiteral("settingsItems"));
        auto *message = root->findChild<QQuickItem *>(QStringLiteral("settingsMessage"));
        QVERIFY(sections && rows && items && message);
        int checks = 0;
        const auto check = [&](const QString &where) {
            QTest::qWait(30);
            ++checks;
            static const QStringList kept{QStringLiteral("section 3"),
                                          QStringLiteral("trusted_origins"),
                                          QStringLiteral("trusted_origins item 1"),
                                          QStringLiteral("allow_origin"),
                                          QStringLiteral("allow_origin item 2"),
                                          QStringLiteral("update_now")};
            if (kept.contains(where))
                shoot(view, QStringLiteral("margin-%1-%2")
                                .arg(overscan)
                                .arg(QString(where).replace(QLatin1Char(' '), QLatin1Char('-'))));
            for (QQuickItem *item : root->findChildren<QQuickItem *>()) {
                if (!item->inherits("QQuickText") || !item->isVisible())
                    continue;
                QVERIFY2(!item->property("truncated").toBool(),
                         qPrintable(where + QStringLiteral(": ") + item->property("text").toString()));
            }
            const QRectF column = sections->mapRectToItem(root, sections->childrenRect());
            QVERIFY2(!sections->isVisible() || column.bottom() <= message->y(), qPrintable(where));
            auto *card = root->findChild<QQuickItem *>(QStringLiteral("settingsUpdateInfo"));
            auto *hint = root->findChild<QQuickItem *>(QStringLiteral("settingsHint"));
            QVERIFY(card && hint);
            QVERIFY2(!card->isVisible() ||
                         card->mapRectToItem(root, card->boundingRect()).bottom() <= hint->y(),
                     qPrintable(where));
            for (QQuickItem *list : {rows, items}) {
                auto *current = list->property("currentItem").value<QQuickItem *>();
                if (!list->isVisible() || !current || !current->property("focused").toBool())
                    continue;
                const QRectF shown =
                    current->mapRectToItem(list, QRectF(0, 0, current->width(), current->height()));
                QVERIFY2(
                    shown.left() >= -0.5 && shown.top() >= -0.5 && shown.right() <= list->width() + 0.5 &&
                        shown.bottom() <= list->height() + 0.5,
                    qPrintable(where + QStringLiteral(": focused item %1,%2 %3x%4 outside its list %5x%6")
                                           .arg(shown.x())
                                           .arg(shown.y())
                                           .arg(shown.width())
                                           .arg(shown.height())
                                           .arg(list->width())
                                           .arg(list->height())));
            }
        };
        const auto press = [&](int k) { key(view, k); };
        const auto goTo = [&](int section, int row) {
            while (model->page() != QLatin1String("sections"))
                press(Qt::Key_Escape);
            for (int i = 0; i < 5; ++i)
                press(Qt::Key_Up);
            for (int i = 0; i < section; ++i)
                press(Qt::Key_Down);
            press(Qt::Key_Right);
            for (int i = 0; i < row; ++i)
                press(Qt::Key_Down);
        };
        // Every section, and every row of it.
        for (int section = 0; section < model->sections().size(); ++section) {
            check(QStringLiteral("section %1").arg(section));
            press(Qt::Key_Right);
            for (int row = 0; row < model->rows().size(); ++row) {
                check(model->rows().at(row).toMap().value(QStringLiteral("key")).toString());
                press(Qt::Key_Down);
            }
            press(Qt::Key_Escape);
            press(Qt::Key_Down);
        }
        // Every kind of sub-page, and every item on it.
        const auto walkItems = [&](const QString &where) {
            for (int item = 0; item < model->items().size(); ++item) {
                check(where + QStringLiteral(" item %1").arg(item));
                press(Qt::Key_Down);
            }
        };
        const QList<std::tuple<int, int, QString>> pages{
            {0, 0, QStringLiteral("default_position")}, {0, 1, QStringLiteral("default_duration")},
            {1, 0, QStringLiteral("motion")},           {1, 1, QStringLiteral("overscan")},
            {1, 2, QStringLiteral("text_scale")},       {2, 0, QStringLiteral("allow_origin")},
            {2, 1, QStringLiteral("trusted_origins")},  {2, 2, QStringLiteral("cameras")},
            {4, 2, QStringLiteral("reset_all")}};
        for (const auto &[section, row, name] : pages) {
            goTo(section, row);
            press(Qt::Key_Return);
            QVERIFY2(model->page() != QLatin1String("rows"), qPrintable(name));
            walkItems(name);
        }
        // A confirmation from a list, the text entry, and the longest messages.
        goTo(2, 1);
        press(Qt::Key_Return);
        press(Qt::Key_Down);
        press(Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("confirm"));
        walkItems(QStringLiteral("remove"));
        goTo(2, 1);
        press(Qt::Key_Return);
        press(Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("entry"));
        check(QStringLiteral("entry"));
        type(view, QStringLiteral("not an origin"));
        // The field, then each of its buttons.
        auto *field = root->findChild<QQuickItem *>(QStringLiteral("settingsEntryBox"));
        auto *hint = root->findChild<QQuickItem *>(QStringLiteral("settingsHint"));
        QVERIFY(field && hint);
        auto *buttonRow = root->findChild<QQuickItem *>(QStringLiteral("settingsEntryButtons"));
        QVERIFY(buttonRow);
        QList<QQuickItem *> buttons;
        for (QQuickItem *item : buttonRow->childItems()) {
            if (item->objectName() == QLatin1String("settingsEntryButton"))
                buttons.append(item);
        }
        QCOMPARE(buttons.size(), 2);
        for (int button = 0; button < buttons.size(); ++button) {
            press(button == 0 ? Qt::Key_Down : Qt::Key_Right);
            QCOMPARE(model->entryButton(), button);
            check(QStringLiteral("entry button %1").arg(button));
        }
        press(Qt::Key_Left);
        press(Qt::Key_Return);
        QVERIFY(!model->message().isEmpty());
        check(QStringLiteral("entry refused"));
        // With the on-screen keyboard (its rectangle as KWin reports it for a keyboard of 34 % of
        // the screen's height), the field, its buttons, the message and the hint bar are whole
        // above it, at every edge margin.
        const QRectF keyboard(474, 712, 972, 368);
        const auto aboveKeyboard = [&](const QString &where) {
            for (QQuickItem *item : QList<QQuickItem *>{field, message, hint} + buttons) {
                QVERIFY2(item->isVisible(), qPrintable(where));
                const QRectF shown = item->mapRectToItem(root, QRectF(0, 0, item->width(), item->height()));
                QVERIFY2(shown.top() >= -0.5 && shown.left() >= -0.5 &&
                             shown.right() <= root->width() + 0.5 && shown.bottom() <= keyboard.top() + 0.5,
                         qPrintable(where + QStringLiteral(": %1 at %2,%3 %4x%5 under the keyboard")
                                                .arg(item->objectName())
                                                .arg(shown.x())
                                                .arg(shown.y())
                                                .arg(shown.width())
                                                .arg(shown.height())));
            }
        };
        press(Qt::Key_Up);
        press(Qt::Key_Return);
        QVERIFY(model->keyboardShown());
        model->setKeyboardRect(keyboard);
        check(QStringLiteral("entry keyboard"));
        aboveKeyboard(QStringLiteral("entry keyboard"));
        shoot(view, QStringLiteral("margin-%1-entry-keyboard").arg(overscan), keyboard);
        commit(root->findChild<QQuickItem *>(QStringLiteral("settingsEntry")), QStringLiteral("x"));
        press(Qt::Key_Return);
        QVERIFY(!model->message().isEmpty());
        QVERIFY(model->keyboardShown());
        check(QStringLiteral("entry keyboard refused"));
        aboveKeyboard(QStringLiteral("entry keyboard refused"));
        // Hidden again: the window as before.
        press(Qt::Key_Escape);
        QVERIFY(!model->keyboardShown());
        QVERIFY(sections->isVisible());
        check(QStringLiteral("entry keyboard hidden"));
        model->setKeyboardRect(QRectF());
        goTo(3, 1);
        press(Qt::Key_Return);
        QTRY_VERIFY(!model->message().isEmpty());
        check(QStringLiteral("update now"));
        // The status card with an origin waiting to be allowed.
        goTo(2, 0);
        check(QStringLiteral("status pending"));
        QVERIFY(checks > 60);
    }

    void iconsNeverLeaveAHole() {
        glance::IconImages icons;
        QSize size;
        // Without any icon theme: a drawn disc of the size asked for.
        const QStringList paths = QIcon::themeSearchPaths();
        const QStringList fallbackPaths = QIcon::fallbackSearchPaths();
        QIcon::setThemeSearchPaths({});
        QIcon::setFallbackSearchPaths({});
        QIcon::setThemeName(QStringLiteral("none"));
        QPixmap pixmap = icons.requestPixmap(QStringLiteral("no-such-icon"), &size, QSize(32, 32));
        QCOMPARE(size, QSize(32, 32));
        QVERIFY(pixmap.toImage().pixelColor(16, 16).alpha() > 0);
        pixmap = icons.requestPixmap(QStringLiteral("no-such-icon"), &size, QSize());
        QCOMPARE(size, QSize(64, 64));
        // A theme that has only the fallback icon gives that instead.
        QTemporaryDir theme;
        QDir().mkpath(theme.filePath(QStringLiteral("t/32x32/apps")));
        QFile index(theme.filePath(QStringLiteral("t/index.theme")));
        QVERIFY(index.open(QIODevice::WriteOnly));
        index.write("[Icon Theme]\nName=t\nDirectories=32x32/apps\n\n[32x32/apps]\nSize=32\nType=Fixed\n");
        index.close();
        QImage red(32, 32, QImage::Format_ARGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(theme.filePath(QStringLiteral("t/32x32/apps/dialog-information.png"))));
        QIcon::setThemeSearchPaths({theme.path()});
        QIcon::setThemeName(QStringLiteral("t"));
        pixmap = icons.requestPixmap(QStringLiteral("no-such-icon"), &size, QSize(32, 32));
        QCOMPARE(pixmap.toImage().pixelColor(16, 16), QColor(Qt::red));
        QIcon::setThemeSearchPaths(paths);
        QIcon::setFallbackSearchPaths(fallbackPaths);
    }
};

QTEST_MAIN(SettingsWindowTest)
#include "tst_settingswindow.moc"
