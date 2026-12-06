// The settings window with its real view (offscreen), driven with remote keys only: one window at a
// time, the lock, a walk over every page that checks the focus is always on exactly one item, every
// setting changed by keys, and a screenshot of every page. Screenshots go to $GLANCE_SHOTS_DIR when
// it is set (PNG files, 1920x1080), else to a temporary folder.
#include "fakescreensaver.h"
#include "fakesystemd.h"
#include "harness.h"
#include "iconimages.h"
#include "settingswindow.h"
#include "stubhome.h"
#include "updatetimer.h"

#include <QDir>
#include <QIcon>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>

using namespace testing;
using glance::SettingsWindow;

namespace {

struct Fixture {
    Fixture() : harness(1500, R"({"motion": "none"})") {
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

    void shoot(QQuickView *view, const QString &name) {
        // Let the view settle.
        QTest::qWait(150);
        const QImage image = view->grabWindow();
        QCOMPARE(image.size(), QSize(1920, 1080));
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
        QVERIFY(settings.defaultPauseMedia);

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

        // Sources: a list, its text entry with the on-screen keyboard's text, a confirmation.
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
        QTRY_VERIFY(entry->hasActiveFocus());
        QVERIFY(Qt::InputMethodHints(entry->property("inputMethodHints").toInt())
                    .testFlag(Qt::ImhUrlCharactersOnly));
        type(view, QStringLiteral("https://ha.lan:8123"));
        shoot(view, QStringLiteral("06-origin-entry"));
        key(view, Qt::Key_Return);
        QCOMPARE(settings.trustedOrigins, QStringList{QStringLiteral("https://ha.lan:8123")});
        QCOMPARE(model->page(), QStringLiteral("list"));
        QTRY_VERIFY(view->rootObject()->hasActiveFocus());
        checkFocus(view);
        shoot(view, QStringLiteral("07-origins-list"));
        // A refused text keeps the entry open; Back leaves it without adding.
        key(view, Qt::Key_Up);
        key(view, Qt::Key_Return);
        QTRY_VERIFY(entry->hasActiveFocus());
        QCOMPARE(entry->property("text").toString(), QString());
        type(view, QStringLiteral("ftp://x"));
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("entry"));
        key(view, Qt::Key_Escape);
        QCOMPARE(model->page(), QStringLiteral("list"));
        QCOMPARE(settings.trustedOrigins.size(), 1);
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("confirm"));
        checkFocus(view);
        // The earlier refusal is not shown with the question.
        QCOMPARE(model->message(), QString());
        shoot(view, QStringLiteral("08-remove-confirm"));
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
        shoot(view, QStringLiteral("09-updates"));

        // Try and reset.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QCOMPARE(model->message(), QStringLiteral("Test notification shown"));
        shoot(view, QStringLiteral("10-try"));
        key(view, Qt::Key_Down, 2);
        checkFocus(view);
        key(view, Qt::Key_Return);
        QCOMPARE(model->page(), QStringLiteral("confirm"));
        shoot(view, QStringLiteral("11-reset-confirm"));
        key(view, Qt::Key_Down);
        key(view, Qt::Key_Return);
        QCOMPARE(settings.textScale, 1.0);
        QVERIFY(settings.cameras.isEmpty());
        // Back to the top and closed.
        key(view, Qt::Key_Escape);
        key(view, Qt::Key_Escape);
        QTRY_VERIFY(!f.window->view());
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
