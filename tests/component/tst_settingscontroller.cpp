// The settings window's model and navigation, driven with remote keys only, against the real
// service parts on the test's private bus, a fake bridge and a fake user systemd.
#include "fakebridge.h"
#include "fakescreensaver.h"
#include "fakesystemd.h"
#include "harness.h"
#include "settingscontroller.h"
#include "stubhome.h"
#include "update.h"
#include "updatetimer.h"

#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QInputMethod>
#include <QJsonArray>
#include <QScopeGuard>
#include <QTemporaryDir>

using namespace testing;
using glance::SettingsController;
using glance::UpdateTimer;

namespace {

enum Section { Overlays, Appearance, Sources, Updates, Try };

struct Fixture {
    explicit Fixture(bool withSystemd = true, const QByteArray &settings = QByteArray())
        : harness(1500, settings) {
        if (withSystemd)
            QVERIFY(systemd.start());
        updates = std::make_unique<UpdateTimer>(QDBusConnection::sessionBus(), 2000);
        QTRY_VERIFY(updates->state() != UpdateTimer::State::Unknown);
        model = std::make_unique<SettingsController>(*harness.settings, *harness.service, *harness.bridge,
                                                     *updates);
    }

    bool press(int key, bool repeat = false) { return model->key(key, repeat); }
    void press(int key, int times) {
        for (int i = 0; i < times; ++i)
            press(key);
    }
    // From anywhere to a row: Back up to the sections first.
    void goTo(int section, int row) {
        while (model->page() != QLatin1String("sections"))
            press(Qt::Key_Escape);
        press(Qt::Key_Up, 10);
        press(Qt::Key_Down, section);
        press(Qt::Key_Return);
        press(Qt::Key_Down, row);
        QCOMPARE(model->section(), section);
        QCOMPARE(model->row(), row);
    }
    QVariantMap row(int index) const { return model->rows().at(index).toMap(); }
    QString value(int index) const { return row(index).value(QStringLiteral("value")).toString(); }
    QString itemLabel(int index) const {
        return model->items().at(index).toMap().value(QStringLiteral("label")).toString();
    }
    const glance::Settings &settings() const { return harness.settings->settings(); }

    FakeSystemd systemd;
    Harness harness;
    std::unique_ptr<UpdateTimer> updates;
    std::unique_ptr<SettingsController> model;
};

QString statusValue(const SettingsController &model, const QString &label) {
    for (const QVariant &line : model.status()) {
        if (line.toMap().value(QStringLiteral("label")).toString() == label)
            return line.toMap().value(QStringLiteral("value")).toString();
    }
    return QStringLiteral("<missing>");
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

class SettingsControllerTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void statusCard() {
        Fixture f;
        QCOMPARE(statusValue(*f.model, QStringLiteral("Version")), QStringLiteral("1.2.3"));
        QCOMPARE(statusValue(*f.model, QStringLiteral("Service")), QStringLiteral("Running"));
        QCOMPARE(statusValue(*f.model, QStringLiteral("Bridge")), QStringLiteral("Not running"));
        QCOMPARE(statusValue(*f.model, QStringLiteral("Trusted origins")), QStringLiteral("None"));
        QCOMPARE(statusValue(*f.model, QStringLiteral("Showing")), QStringLiteral("Nothing"));
        QSignalSpy status(f.model.get(), &SettingsController::statusChanged);
        f.harness.run(notify(QStringLiteral("a")));
        f.harness.run(notify(QStringLiteral("b")));
        QVERIFY(!status.isEmpty());
        QCOMPARE(statusValue(*f.model, QStringLiteral("Showing")),
                 QStringLiteral("Notification, passive, 1 waiting"));

        FakeBridge bridge;
        QVERIFY(bridge.start());
        QTRY_COMPARE(statusValue(*f.model, QStringLiteral("Bridge")), QStringLiteral("Connected"));
        bridge.stop();
        QTRY_COMPARE(statusValue(*f.model, QStringLiteral("Bridge")), QStringLiteral("Not running"));
        FakeBridge old(BridgeInterfaces{true, true, false, true, true}, QStringLiteral("old-bridge"));
        QVERIFY(old.start());
        QTRY_COMPARE(statusValue(*f.model, QStringLiteral("Bridge")),
                     QStringLiteral("Connected, no camera requests"));
    }

    void sectionsAndRowsByKeys() {
        Fixture f;
        QCOMPARE(f.model->page(), QStringLiteral("sections"));
        QCOMPARE(f.model->sections().size(), 5);
        QVERIFY(f.model->hint().contains(QStringLiteral("Back: close")));
        // Up at the top and Down at the bottom stay.
        QVERIFY(f.press(Qt::Key_Up));
        QCOMPARE(f.model->section(), 0);
        f.press(Qt::Key_Down, 9);
        QCOMPARE(f.model->section(), Try);
        QCOMPARE(f.model->rows().size(), 3);
        // Keys the window does not use.
        QVERIFY(!f.press(Qt::Key_Left));
        QVERIFY(!f.press(Qt::Key_A));
        // Right opens, Left goes back from a row without a value.
        QVERIFY(f.press(Qt::Key_Right));
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.model->row(), 0);
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: do it")));
        QVERIFY(!f.press(Qt::Key_Right));
        f.press(Qt::Key_Down, 5);
        QCOMPARE(f.model->row(), 2);
        QVERIFY(f.press(Qt::Key_Left));
        QCOMPARE(f.model->page(), QStringLiteral("sections"));
        QVERIFY(!f.model->previewShown());
        // Back at the top asks for the window to close.
        QSignalSpy close(f.model.get(), &SettingsController::closeRequested);
        QVERIFY(f.press(Qt::Key_Back));
        QCOMPARE(close.size(), 1);
        // Every row of every section shows a label, a one-line hint and a kind.
        for (int section = Overlays; section <= Try; ++section) {
            f.goTo(section, 0);
            for (const QVariant &row : f.model->rows()) {
                QVERIFY(!row.toMap().value(QStringLiteral("label")).toString().isEmpty());
                QVERIFY(!row.toMap().value(QStringLiteral("hint")).toString().isEmpty());
            }
        }
    }

    void overlayDefaultsInPlace() {
        Fixture f;
        f.goTo(Overlays, 0);
        QVERIFY(f.model->previewShown());
        QVERIFY(f.model->hint().contains(QStringLiteral("Left/Right: change")));
        QCOMPARE(f.value(0), QStringLiteral("Top right"));
        QVERIFY(f.model->hint().contains(QStringLiteral("Default: Top right")));
        const QRectF topRight = f.model->previewRect();
        QVERIFY(topRight.x() > 960);
        f.press(Qt::Key_Right);
        QCOMPARE(f.settings().defaultPosition, QStringLiteral("top_left"));
        QCOMPARE(f.model->message(), QStringLiteral("Saved"));
        QVERIFY(f.model->previewRect().x() < 960);
        // Choices wrap around.
        f.press(Qt::Key_Left);
        f.press(Qt::Key_Left);
        QCOMPARE(f.settings().defaultPosition, QStringLiteral("center"));
        QCOMPARE(f.value(0), QStringLiteral("Centre"));

        // A stepper stops at its ends.
        f.press(Qt::Key_Down);
        QVERIFY(f.model->hint().contains(QStringLiteral("hold: faster")));
        QCOMPARE(f.value(1), QStringLiteral("30 s"));
        f.press(Qt::Key_Right);
        QCOMPARE(f.settings().defaultDuration, 45);
        f.press(Qt::Key_Left, 20);
        QCOMPARE(f.settings().defaultDuration, 0);
        QCOMPARE(f.value(1), QStringLiteral("Until dismissed"));
        // Held: faster.
        for (int i = 0; i < 6; ++i)
            f.press(Qt::Key_Right, true);
        // Four single steps, then two at a time.
        QCOMPARE(f.settings().defaultDuration, 90);
        QCOMPARE(f.value(1), QStringLiteral("1 min 30 s"));
        f.press(Qt::Key_Right, 10);
        QCOMPARE(f.value(1), QStringLiteral("1 h"));

        // A switch: Right is on, Left is off, OK flips.
        f.press(Qt::Key_Down);
        QVERIFY(f.model->hint().contains(
            QStringLiteral("OK: on/off   Left/Right: off/on   Back: sections   Default: On")));
        QCOMPARE(f.value(2), QStringLiteral("On"));
        f.press(Qt::Key_Left);
        QVERIFY(!f.settings().defaultPauseMedia);
        f.press(Qt::Key_Right);
        QVERIFY(f.settings().defaultPauseMedia);
        f.press(Qt::Key_Return);
        QVERIFY(!f.settings().defaultPauseMedia);

        // The defaults reach the next request.
        f.harness.run(notify(QStringLiteral("x")));
        QCOMPARE(f.harness.service->stateJson()
                     .value(QStringLiteral("active"))
                     .toObject()
                     .value(QStringLiteral("expires_at"))
                     .toInteger(),
                 1'700'000'000 + 3600);
    }

    void durationsBetweenPresets() {
        Fixture f(true, R"({"default_duration": 37, "overscan": 0.025})");
        f.goTo(Overlays, 1);
        QCOMPARE(f.value(1), QStringLiteral("37 s"));
        f.press(Qt::Key_Right);
        QCOMPARE(f.settings().defaultDuration, 45);
        f.harness.settings->save(
            glance::changeSettings(f.settings(), {{QStringLiteral("default_duration"), 37}}).settings);
        f.press(Qt::Key_Left);
        QCOMPARE(f.settings().defaultDuration, 30);
        f.harness.settings->save(
            glance::changeSettings(f.settings(), {{QStringLiteral("default_duration"), 61}}).settings);
        QCOMPARE(f.value(1), QStringLiteral("1 min 1 s"));
        f.goTo(Appearance, 1);
        QCOMPARE(f.value(1), QStringLiteral("2.5 %"));
        f.press(Qt::Key_Left);
        QCOMPARE(f.settings().overscan, 0.02);
    }

    void appearance() {
        Fixture f;
        f.goTo(Appearance, 0);
        QVERIFY(f.model->previewShown());
        QCOMPARE(f.model->motionMs(), 240);
        f.press(Qt::Key_Right);
        QCOMPARE(f.settings().motion, QStringLiteral("reduced"));
        QCOMPARE(f.model->motionMs(), 120);
        f.press(Qt::Key_Down);
        QCOMPARE(f.value(1), QStringLiteral("5 %"));
        f.press(Qt::Key_Right, 20);
        QCOMPARE(f.settings().overscan, 0.15);
        QCOMPARE(f.model->overscan(), 0.15);
        f.press(Qt::Key_Down);
        QCOMPARE(f.value(2), QStringLiteral("100 %"));
        const double height = f.model->previewRect().height();
        f.press(Qt::Key_Right);
        QCOMPARE(f.settings().textScale, 1.1);
        QCOMPARE(f.model->textScale(), 1.1);
        QVERIFY(f.model->previewRect().height() > height);
        f.press(Qt::Key_Left, 9);
        QCOMPARE(f.settings().textScale, 0.8);
        QCOMPARE(f.value(2), QStringLiteral("80 %"));
        QVERIFY(f.model->accent().isValid());
    }

    void choicesPage() {
        Fixture f;
        f.goTo(Overlays, 0);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("choices"));
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Position"));
        QVERIFY(!f.model->pageHint().isEmpty());
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: choose")));
        QCOMPARE(f.model->items().size(), 6);
        QCOMPARE(f.itemLabel(0), QStringLiteral("Default: Top right"));
        // The cursor starts on the current value.
        QCOMPARE(f.model->item(), 1);
        QVERIFY(f.model->items().at(1).toMap().value(QStringLiteral("selected")).toBool());
        f.press(Qt::Key_Down, 3);
        // Left and Right do nothing here; Back leaves without a change.
        QVERIFY(!f.press(Qt::Key_Right));
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.settings().defaultPosition, QStringLiteral("top_right"));
        // OK takes the value and returns to the same row.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down, 3);
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().defaultPosition, QStringLiteral("bottom_left"));
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.model->row(), 0);
        // "Default" resets it.
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->item(), 4);
        f.press(Qt::Key_Up, 10);
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().defaultPosition, QStringLiteral("top_right"));
        // A stepper's values too; one not among them selects none.
        f.harness.settings->save(
            glance::changeSettings(f.settings(), {{QStringLiteral("default_duration"), 37}}).settings);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->item(), 0);
        QCOMPARE(f.itemLabel(0), QStringLiteral("Default: 30 s"));
        f.press(Qt::Key_Down, 2);
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().defaultDuration, 5);
        // Not shown outside the visual sections.
        f.goTo(Sources, 0);
        QVERIFY(!f.model->previewShown());
    }

    void trustedOrigins() {
        Fixture f;
        f.goTo(Sources, 0);
        QCOMPARE(f.value(0), QStringLiteral("None"));
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: open the list")));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Trusted origins"));
        QVERIFY(f.model->pageHint().contains(QStringLiteral("(0 of 32)")));
        QCOMPARE(f.model->items().size(), 1);
        QCOMPARE(f.itemLabel(0), QStringLiteral("Add an origin…"));
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: add")));
        // Not the text entry: nothing to submit.
        QVERIFY(!f.model->submitText(QStringLiteral("https://x.lan")));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Add a trusted origin"));
        QVERIFY(f.model->pageHint().contains(QStringLiteral("https://")));
        QCOMPARE(f.model->editPlaceholder(), QStringLiteral("https://homeassistant.local:8123"));
        QVERIFY(Qt::InputMethodHints(f.model->editHints()).testFlag(Qt::ImhUrlCharactersOnly));
        QVERIFY(Qt::InputMethodHints(f.model->editHints()).testFlag(Qt::ImhNoAutoUppercase));
        QVERIFY(f.model->hint().contains(QStringLiteral("on-screen keyboard")));
        // The text field has the other keys.
        QVERIFY(!f.press(Qt::Key_Left));
        // Refused as the loader refuses it; the entry stays open.
        QVERIFY(!f.model->submitText(QStringLiteral("https://ha.lan/lovelace")));
        QCOMPARE(f.model->message(), QStringLiteral("That is not an origin, e.g. https://ha.local:8123"));
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        QVERIFY(f.model->submitText(QStringLiteral(" HTTPS://HA.lan:8123 ")));
        QCOMPARE(f.settings().trustedOrigins, QStringList{QStringLiteral("https://ha.lan:8123")});
        QCOMPARE(f.model->message(), QStringLiteral("Added https://ha.lan:8123"));
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QCOMPARE(f.model->item(), 1);
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: remove")));
        // A refusal is not left on the next page.
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Return);
        QVERIFY(!f.model->submitText(QStringLiteral("ftp://x")));
        QVERIFY(!f.model->message().isEmpty());
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->message(), QString());
        f.press(Qt::Key_Down);
        // Back from the entry adds nothing.
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        f.press(Qt::Key_Return);
        QVERIFY(!f.model->submitText(QStringLiteral("https://ha.lan:8123/")));
        QCOMPARE(f.model->message(), QStringLiteral("That is on the list already"));
        QVERIFY(f.model->submitText(QStringLiteral("http://192.0.2.1")));
        QCOMPARE(f.model->items().size(), 4);
        QCOMPARE(f.itemLabel(3), QStringLiteral("Remove all"));
        QVERIFY(f.model->items().at(3).toMap().value(QStringLiteral("destructive")).toBool());
        QCOMPARE(statusValue(*f.model, QStringLiteral("Trusted origins")), QStringLiteral("2"));

        // Removing asks first, with Cancel focused.
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("confirm"));
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Remove https://ha.lan:8123?"));
        // The message of the last step is not shown with the question.
        QCOMPARE(f.model->message(), QString());
        QVERIFY(f.model->pageHint().contains(QStringLiteral("Cancel is selected")));
        QCOMPARE(f.model->item(), 0);
        QCOMPARE(f.itemLabel(0), QStringLiteral("Cancel"));
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: confirm")));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QCOMPARE(f.model->item(), 1);
        QCOMPARE(f.settings().trustedOrigins.size(), 2);
        // Back cancels too.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QCOMPARE(f.settings().trustedOrigins.size(), 2);
        // Right, then OK, removes; the cursor lands on the next entry.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().trustedOrigins, QStringList{QStringLiteral("http://192.0.2.1:80")});
        QCOMPARE(f.model->item(), 1);
        QCOMPARE(f.itemLabel(1), QStringLiteral("http://192.0.2.1:80"));
        // Remove all.
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Remove all trusted origins?"));
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QVERIFY(f.settings().trustedOrigins.isEmpty());
        QCOMPARE(f.model->item(), 0);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.value(0), QStringLiteral("None"));
    }

    // The text entry's state machine: the field has the focus first, without the on-screen
    // keyboard; OK toggles it while the text is unchanged and saves once it has changed; Down goes
    // to Save and Cancel; Back closes the keyboard first, then leaves.
    void textEntry() {
        Fixture f;
        QSignalSpy reset(f.model.get(), &SettingsController::fieldReset);
        QSignalSpy keyboard(f.model.get(), &SettingsController::keyboardChanged);
        f.goTo(Sources, 0);
        f.press(Qt::Key_Return);
        // Text from before the entry opened is not kept.
        f.model->edited(QStringLiteral("stale"));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        QVERIFY(reset.size() > 0);
        QCOMPARE(f.model->editText(), QString());
        QCOMPARE(f.model->entryButtons(), (QStringList{QStringLiteral("Save"), QStringLiteral("Cancel")}));
        QCOMPARE(f.model->entryButton(), -1);
        QVERIFY(!f.model->keyboardShown());
        QCOMPARE(f.model->hint(),
                 QStringLiteral("Type on a keyboard   OK: on-screen keyboard   Down: Save   Back: cancel"));
        // Typing, the caret and Backspace are the field's; Up stays in it.
        QVERIFY(!f.press(Qt::Key_A));
        QVERIFY(!f.press(Qt::Key_Left));
        QVERIFY(!f.press(Qt::Key_Right));
        QVERIFY(!f.press(Qt::Key_Backspace));
        QVERIFY(f.press(Qt::Key_Up));
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        QCOMPARE(f.model->section(), static_cast<int>(Sources));

        // OK (Return or Select) on the unchanged field opens and closes the keyboard.
        const QRectF covered(0, 700, 1920, 380);
        f.model->setKeyboardRect(covered);
        QCOMPARE(f.model->keyboardRect(), QRectF());
        keyboard.clear();
        QVERIFY(f.press(Qt::Key_Return));
        QVERIFY(f.model->keyboardShown());
        QVERIFY(keyboard.size() > 0);
        QCOMPARE(f.model->keyboardRect(), covered);
        QCOMPARE(f.model->hint(), QStringLiteral("Type on the on-screen keyboard   Back: hide the keyboard"));
        f.press(Qt::Key_Return);
        QVERIFY(!f.model->keyboardShown());
        QCOMPARE(f.model->keyboardRect(), QRectF());
        f.press(Qt::Key_Select);
        QVERIFY(f.model->keyboardShown());
        f.press(Qt::Key_Select);
        QVERIFY(!f.model->keyboardShown());
        // Back closes the keyboard and stays.
        f.press(Qt::Key_Enter);
        QVERIFY(f.model->keyboardShown());
        f.press(Qt::Key_Back);
        QVERIFY(!f.model->keyboardShown());
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        // The keyboard closed by its own key (the input method says it is hidden).
        QInputMethod *inputMethod = QGuiApplication::inputMethod();
        f.press(Qt::Key_Select);
        Q_EMIT inputMethod->visibleChanged();
        QVERIFY(!f.model->keyboardShown());
        keyboard.clear();
        Q_EMIT inputMethod->visibleChanged();
        QCOMPARE(keyboard.size(), 0);
        // The rectangle comes from the input method (none offscreen).
        Q_EMIT inputMethod->keyboardRectangleChanged();
        f.press(Qt::Key_Select);
        QCOMPARE(f.model->keyboardRect(), inputMethod->keyboardRectangle());
        f.press(Qt::Key_Select);

        // A changed text: OK saves (a refusal keeps the page and the text), Select still toggles.
        f.model->edited(QStringLiteral("ftp://x"));
        QCOMPARE(f.model->hint(),
                 QStringLiteral("Type on a keyboard   OK: save   Down: Save   Back: cancel"));
        f.press(Qt::Key_Select);
        QCOMPARE(f.model->hint(),
                 QStringLiteral("Type on the on-screen keyboard   Enter: save   Back: hide the keyboard"));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(), QStringLiteral("That is not an origin, e.g. https://ha.local:8123"));
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        QVERIFY(f.model->keyboardShown());
        // Refused and unchanged since: OK closes the keyboard again.
        f.press(Qt::Key_Return);
        QVERIFY(!f.model->keyboardShown());
        QVERIFY(f.settings().trustedOrigins.isEmpty());

        // Down (or Tab) goes to the buttons and closes the keyboard; Left/Right move, Up and
        // Backtab return.
        f.press(Qt::Key_Select);
        f.press(Qt::Key_Down);
        QCOMPARE(f.model->entryButton(), 0);
        QVERIFY(!f.model->keyboardShown());
        QCOMPARE(f.model->hint(),
                 QStringLiteral("Left/Right: choose   OK: save   Up: text field   Back: cancel"));
        QVERIFY(f.press(Qt::Key_Down));
        QVERIFY(!f.press(Qt::Key_A));
        f.press(Qt::Key_Right);
        QCOMPARE(f.model->entryButton(), 1);
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: cancel")));
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Tab);
        QCOMPARE(f.model->entryButton(), 1);
        f.press(Qt::Key_Left);
        f.press(Qt::Key_Left);
        QCOMPARE(f.model->entryButton(), 0);
        f.press(Qt::Key_Backtab);
        QCOMPARE(f.model->entryButton(), -1);
        f.press(Qt::Key_Tab);
        QCOMPARE(f.model->entryButton(), 0);
        f.press(Qt::Key_Up);
        QCOMPARE(f.model->entryButton(), -1);
        // Save refuses the same text again, and keeps the focus on Save.
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("entry"));
        QCOMPARE(f.model->entryButton(), 0);
        QVERIFY(!f.model->message().isEmpty());
        // Cancel, and Back on a button, leave without saving.
        f.model->edited(QStringLiteral("https://no.lan"));
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QVERIFY(f.settings().trustedOrigins.isEmpty());
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->entryButton(), -1);
        f.model->edited(QStringLiteral("https://no.lan"));
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        // Escape on the field (keyboard closed) leaves too.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QVERIFY(f.settings().trustedOrigins.isEmpty());
        // Save on the button adds.
        f.press(Qt::Key_Return);
        f.model->edited(QStringLiteral("https://ok.lan"));
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().trustedOrigins, QStringList{QStringLiteral("https://ok.lan:443")});
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        // The on-screen keyboard's Enter on a typed text saves, and the keyboard goes with the page.
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QVERIFY(f.model->keyboardShown());
        f.model->edited(QStringLiteral("https://two.lan"));
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().trustedOrigins.size(), 2);
        QCOMPARE(f.model->page(), QStringLiteral("list"));
        QVERIFY(!f.model->keyboardShown());
        QCOMPARE(f.model->keyboardRect(), QRectF());
    }

    // A refused camera's origin is offered at the top of Sources; allowing it takes OK, a move away
    // from Cancel and OK again.
    void allowAPendingOrigin() {
        Fixture f;
        const QString ha = QStringLiteral("http://ha.lan:8123");
        f.goTo(Sources, 1);
        QCOMPARE(f.model->rows().size(), 2);
        QSignalSpy rows(f.model.get(), &SettingsController::rowsChanged);
        QCOMPARE(codeOf(f.harness.run(cameraFrom(QStringLiteral("a"), ha))), QStringLiteral("untrusted"));
        QVERIFY(!rows.isEmpty());
        QCOMPARE(statusValue(*f.model, QStringLiteral("Trusted origins")),
                 QStringLiteral("None, 1 to allow"));
        QCOMPARE(f.model->rows().size(), 3);
        QCOMPARE(f.row(0).value(QStringLiteral("key")).toString(), QStringLiteral("allow_origin"));
        QCOMPARE(f.row(0).value(QStringLiteral("label")).toString(),
                 QStringLiteral("Allow Home Assistant at ") + ha);
        QCOMPARE(f.row(0).value(QStringLiteral("kind")).toString(), QStringLiteral("action"));
        QVERIFY(f.row(0).value(QStringLiteral("hint")).toString().contains(QStringLiteral("refused")));
        QCOMPARE(f.value(0), QString());
        // Other sections do not show it.
        f.goTo(Overlays, 0);
        QCOMPARE(f.model->rows().size(), 3);
        f.goTo(Sources, 0);
        QVERIFY(f.model->hint().contains(QStringLiteral("OK: do it")));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("confirm"));
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Allow this address?"));
        QCOMPARE(f.model->pageHint(), ha + QStringLiteral(" sent a camera. Only allow an address you know: "
                                                          "pictures and cameras may then come from it."));
        QCOMPARE(f.model->items().size(), 3);
        QCOMPARE(f.itemLabel(0), QStringLiteral("Cancel"));
        QCOMPARE(f.itemLabel(1), QStringLiteral("Allow"));
        QCOMPARE(f.itemLabel(2), QStringLiteral("Forget this request"));
        QCOMPARE(f.model->item(), 0);
        // OK on Cancel and Back both leave it waiting.
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.harness.service->pendingOrigin(), ha);
        QVERIFY(f.settings().trustedOrigins.isEmpty());
        // Allow.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.settings().trustedOrigins, QStringList{ha});
        QCOMPARE(f.model->message(), QStringLiteral("Allowed ") + ha);
        QCOMPARE(f.harness.service->pendingOrigin(), QString());
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.model->row(), 0);
        QCOMPARE(f.row(0).value(QStringLiteral("key")).toString(), QStringLiteral("trusted_origins"));
        QCOMPARE(statusValue(*f.model, QStringLiteral("Trusted origins")), QStringLiteral("1"));
        QVERIFY(f.harness.run(cameraFrom(QStringLiteral("b"), ha)).value(QStringLiteral("ok")).toBool());

        // Forget a second one: it stays untrusted.
        const QString other = QStringLiteral("https://other.lan:8443");
        QCOMPARE(codeOf(f.harness.run(cameraFrom(QStringLiteral("c"), other))), QStringLiteral("untrusted"));
        QCOMPARE(statusValue(*f.model, QStringLiteral("Trusted origins")), QStringLiteral("1, 1 to allow"));
        f.goTo(Sources, 0);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Right, 2);
        QCOMPARE(f.model->item(), 2);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(), QStringLiteral("Forgot the request from ") + other);
        QCOMPARE(f.settings().trustedOrigins, QStringList{ha});
        QCOMPARE(f.harness.service->pendingOrigin(), QString());
        QCOMPARE(f.model->rows().size(), 2);

        // On the last row when the request goes away: the cursor stays on a row.
        QCOMPARE(codeOf(f.harness.run(cameraFrom(QStringLiteral("d"), other))), QStringLiteral("untrusted"));
        f.goTo(Sources, 2);
        f.harness.service->forgetPendingOrigin();
        QCOMPARE(f.model->row(), 1);
        QCOMPARE(f.model->rows().size(), 2);
    }

    void allowingIntoAFullList() {
        QStringList origins;
        for (int i = 0; i < glance::kMaxTrustedOrigins; ++i)
            origins.append(QStringLiteral("\"https://h%1.lan:443\"").arg(i));
        Fixture f(true, "{\"trusted_origins\": [" + origins.join(QLatin1Char(',')).toUtf8() + "]}");
        QCOMPARE(f.settings().trustedOrigins.size(), glance::kMaxTrustedOrigins);
        QCOMPARE(codeOf(f.harness.run(cameraFrom(QStringLiteral("a"), QStringLiteral("http://ha.lan:8123")))),
                 QStringLiteral("untrusted"));
        f.goTo(Sources, 0);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(),
                 QStringLiteral("The list of trusted origins is full; remove an entry first"));
        QCOMPARE(f.settings().trustedOrigins.size(), glance::kMaxTrustedOrigins);
        QCOMPARE(f.harness.service->pendingOrigin(), QStringLiteral("http://ha.lan:8123"));
    }

    void listLimitsAndCameras() {
        QJsonArray origins;
        for (int i = 0; i < glance::kMaxTrustedOrigins; ++i)
            origins.append(QStringLiteral("https://h%1.lan").arg(i));
        Fixture f(true, QJsonDocument(QJsonObject{{QStringLiteral("trusted_origins"), origins},
                                                  {QStringLiteral("cameras"),
                                                   QJsonArray{QStringLiteral("camera.door")}}})
                            .toJson());
        f.goTo(Sources, 0);
        QCOMPARE(f.value(0), QStringLiteral("32 origins"));
        QCOMPARE(f.value(1), QStringLiteral("1 camera"));
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QVERIFY(!f.model->submitText(QStringLiteral("https://new.lan")));
        QCOMPARE(f.model->message(), QStringLiteral("The list is full; remove an entry first"));
        f.press(Qt::Key_Escape);
        f.press(Qt::Key_Escape);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->pageTitle(), QStringLiteral("TV controls cameras"));
        QCOMPARE(f.itemLabel(0), QStringLiteral("Add a camera…"));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Add a camera"));
        QCOMPARE(f.model->editPlaceholder(), QStringLiteral("camera.front_door"));
        QVERIFY(Qt::InputMethodHints(f.model->editHints()).testFlag(Qt::ImhPreferLowercase));
        QVERIFY(f.model->pageHint().contains(QStringLiteral("camera.")));
        QVERIFY(!f.model->submitText(QStringLiteral("Camera.Garden")));
        QCOMPARE(f.model->message(), QStringLiteral("That is not a camera entity, e.g. camera.front_door"));
        QVERIFY(f.model->submitText(QStringLiteral("camera.garden")));
        QCOMPARE(f.settings().cameras,
                 (QStringList{QStringLiteral("camera.door"), QStringLiteral("camera.garden")}));
        QCOMPARE(f.value(1), QStringLiteral("2 cameras"));
        // The TV controls offer them at once.
        QTRY_COMPARE(f.harness.controls->input().cameras.size(), 2);
        // The file shrinks under an open list: the cursor stays on an item.
        f.press(Qt::Key_Down, 3);
        QCOMPARE(f.model->item(), 3);
        f.harness.writeSettings("{}");
        QTRY_COMPARE(f.model->item(), 0);
        QCOMPARE(f.model->items().size(), 1);
    }

    void actions() {
        Fixture f;
        f.goTo(Try, 0);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(), QStringLiteral("Test notification shown"));
        const QJsonObject active = f.harness.service->stateJson().value(QStringLiteral("active")).toObject();
        QCOMPARE(active.value(QStringLiteral("title")).toString(), QStringLiteral("Test notification"));
        QCOMPARE(active.value(QStringLiteral("key")).toString(), QStringLiteral("settings-test"));
        // Again: the same overlay, replaced in place.
        f.press(Qt::Key_Return);
        QCOMPARE(f.harness.service->stateJson().value(QStringLiteral("queued")).toInt(), 0);
        f.harness.run(
            command(QStringLiteral("d"), QStringLiteral("dismiss"), {{QStringLiteral("all"), true}}));
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(), QStringLiteral("TV controls opened"));
        QCOMPARE(f.harness.service->stateJson().value(QStringLiteral("experience")).toString(),
                 QStringLiteral("tv-controls"));
        // Refusals are said.
        FakeScreenSaver saver(true);
        QVERIFY(saver.start());
        saver.setActive(true);
        QTRY_VERIFY(f.harness.lock->locked());
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Return);
        QVERIFY(f.model->message().startsWith(QStringLiteral("Refused: ")));
    }

    void resetAll() {
        Fixture f(true, R"({"motion": "none", "cameras": ["camera.x"], "colour": "kept"})");
        f.goTo(Try, 2);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("confirm"));
        QCOMPARE(f.model->pageTitle(), QStringLiteral("Reset every setting?"));
        QCOMPARE(f.itemLabel(1), QStringLiteral("Reset"));
        // Cancel is the default.
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.settings().motion, QStringLiteral("none"));
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->page(), QStringLiteral("rows"));
        QCOMPARE(f.model->row(), 2);
        QCOMPARE(f.settings().motion, QStringLiteral("full"));
        QVERIFY(f.settings().cameras.isEmpty());
        QCOMPARE(f.model->message(), QStringLiteral("Every setting is back to its default"));
        // Only what this version does not know stays in the file.
        QFile file(f.harness.settings->path());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object(),
                 (QJsonObject{{QStringLiteral("colour"), QStringLiteral("kept")}}));
    }

    void nightlyUpdate() {
        Fixture f;
        f.goTo(Updates, 0);
        QCOMPARE(f.value(0), QStringLiteral("On"));
        QVERIFY(f.row(0).value(QStringLiteral("enabled")).toBool());
        f.press(Qt::Key_Left);
        QTRY_COMPARE(f.value(0), QStringLiteral("Off"));
        QTRY_COMPARE(f.model->message(), QStringLiteral("The nightly update is off"));
        QCOMPARE(f.systemd.calls.mid(1, 3),
                 (QStringList{QStringLiteral("StopUnit plasma-glance-update.timer replace"),
                              QStringLiteral("DisableUnitFiles plasma-glance-update.timer"),
                              QStringLiteral("Reload")}));
        f.systemd.calls.clear();
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.value(0), QStringLiteral("On"));
        QTRY_COMPARE(f.model->message(), QStringLiteral("The nightly update is on"));
        QCOMPARE(f.systemd.calls.mid(0, 3),
                 (QStringList{QStringLiteral("EnableUnitFiles plasma-glance-update.timer"),
                              QStringLiteral("Reload"),
                              QStringLiteral("StartUnit plasma-glance-update.timer replace")}));
        // Refused by systemd: said, and the state read again.
        f.systemd.refuse = {QStringLiteral("DisableUnitFiles")};
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model->message(), QStringLiteral("systemd refused the change"));
        f.systemd.refuse = {QStringLiteral("EnableUnitFiles")};
        f.systemd.timerState = QStringLiteral("disabled");
        f.updates->refresh();
        QTRY_COMPARE(f.value(0), QStringLiteral("Off"));
        QSignalSpy said(f.model.get(), &SettingsController::messageChanged);
        f.press(Qt::Key_Return);
        QTRY_VERIFY(!said.isEmpty());
        QCOMPARE(f.model->message(), QStringLiteral("systemd refused the change"));
        f.systemd.refuse.clear();
        // Update now.
        f.press(Qt::Key_Down);
        f.systemd.calls.clear();
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model->message(),
                     QStringLiteral("Looking for a newer release; Glance restarts if one is installed"));
        QVERIFY(f.systemd.calls.contains(QStringLiteral("StartUnit plasma-glance-update.service replace")));
        f.systemd.refuse = {QStringLiteral("StartUnit")};
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model->message(), QStringLiteral("systemd refused the update"));
    }

    void nightlyUpdateByTheSuite() {
        // Where the suite runs the timer, it is the suite that is asked, and named.
        Fixture f;
        QTemporaryDir data;
        const QByteArray home = qgetenv("HOME");
        const auto restore = qScopeGuard([home] { qputenv("HOME", home); });
        qputenv("HOME", data.path().toUtf8());
        QVERIFY(writeFile(data.path() + QStringLiteral("/services.json"), "{}"));
        QVERIFY(writeFile(data.path() + QStringLiteral("/.local/bin/bigscreen-suite"),
                          "#!/bin/sh\n[ \"$2\" = status ] || exit 1\n"
                          "echo '{\"load\": \"loaded\", \"enabled\": true}'\n",
                          true));
        UpdateTimer updates(QDBusConnection::sessionBus(), 2000, data.path(), QStringLiteral("0.1.0"));
        SettingsController model(*f.harness.settings, *f.harness.service, *f.harness.bridge, updates);
        for (int section = 0; section < Updates; ++section)
            model.key(Qt::Key_Down, false);
        QCOMPARE(model.rows().at(0).toMap().value(QStringLiteral("hint")).toString(),
                 QStringLiteral("bigscreen-suite has not said yet whether the update timer is on"));
        QTRY_COMPARE(updates.state(), UpdateTimer::State::On);
        model.key(Qt::Key_Return, false);
        model.key(Qt::Key_Return, false);
        QTRY_COMPARE(model.message(), QStringLiteral("bigscreen-suite refused the change"));
        model.key(Qt::Key_Down, false);
        model.key(Qt::Key_Return, false);
        QTRY_COMPARE(model.message(), QStringLiteral("bigscreen-suite refused the update"));
        QCOMPARE(f.systemd.calls.size(), 1);
    }

    void updatesCard() {
        Fixture f;
        // Not told where the updater keeps its record: the running version, nothing else.
        f.goTo(Updates, 0);
        QVERIFY(f.model->updateInfoShown());
        QCOMPARE(f.model->updateInfo().at(0).toMap().value(QStringLiteral("value")).toString(),
                 f.harness.service->stateJson().value(QStringLiteral("version")).toString());
        QCOMPARE(f.model->updateInfo().at(2).toMap().value(QStringLiteral("value")).toString(),
                 QStringLiteral("Never"));
        f.press(Qt::Key_Escape);
        QVERIFY(f.model->updateInfoShown());
        f.press(Qt::Key_Down);
        QVERIFY(!f.model->updateInfoShown());

        QTemporaryDir data;
        UpdateTimer updates(QDBusConnection::sessionBus(), 2000, data.path(), QStringLiteral("0.1.0"));
        QTRY_COMPARE(updates.state(), UpdateTimer::State::On);
        SettingsController model(*f.harness.settings, *f.harness.service, *f.harness.bridge, updates);
        const auto info = [&model](int line) {
            return model.updateInfo().at(line).toMap().value(QStringLiteral("value")).toString();
        };
        const auto label = [&model](int line) {
            return model.updateInfo().at(line).toMap().value(QStringLiteral("label")).toString();
        };
        QCOMPARE(label(0), QStringLiteral("Installed"));
        QCOMPARE(label(1), QStringLiteral("Staged"));
        QCOMPARE(label(2), QStringLiteral("Last check"));
        QCOMPARE(info(0), QStringLiteral("0.1.0"));
        QCOMPARE(info(1), QStringLiteral("Nothing"));
        glance::UpdateRecord record;
        record.checked = QStringLiteral("2026-12-06T04:41:00Z");
        record.result = QStringLiteral("Found v0.2.0, staged");
        record.staged = QStringLiteral("v0.2.0");
        record.reason = QStringLiteral("waiting until nothing is showing");
        QVERIFY(writeFile(data.path() + QStringLiteral("/update-state.json"),
                          glance::updateRecordToJson(record)));
        QCOMPARE(info(1), QStringLiteral("v0.2.0, waiting until nothing is showing"));
        const QString local = QDateTime::fromString(record.checked, Qt::ISODate)
                                  .toLocalTime()
                                  .toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        QCOMPARE(info(2), local + QStringLiteral(": Found v0.2.0, staged"));
        // A record without a reason.
        record.reason.clear();
        QVERIFY(writeFile(data.path() + QStringLiteral("/update-state.json"),
                          glance::updateRecordToJson(record)));
        QCOMPARE(info(1), QStringLiteral("v0.2.0, waiting"));
        QVERIFY(writeFile(data.path() + QStringLiteral("/releases/0.1.0/share/plasma-glance/BUILT_HERE"),
                          "they do not fit this system\n"));
        QCOMPARE(info(0), QStringLiteral("0.1.0, built here"));
        // Update now builds a release again whose build failed.
        QVERIFY(writeFile(data.path() + QStringLiteral("/build-failed"), "0.2.0\nno\n"));

        // Update now switches to it.
        for (int key : {Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Return, Qt::Key_Down})
            model.key(key, false);
        QCOMPARE(model.rows().at(1).toMap().value(QStringLiteral("hint")).toString(),
                 QStringLiteral("Switch to the staged v0.2.0 now"));
        f.systemd.calls.clear();
        model.key(Qt::Key_Return, false);
        QTRY_COMPARE(model.message(), QStringLiteral("Switching to v0.2.0; Glance restarts"));
        QVERIFY(f.systemd.calls.contains(QStringLiteral("StartUnit plasma-glance-update.service replace")));
        QVERIFY(!QFile::exists(data.path() + QStringLiteral("/build-failed")));
        // Installed since: the plain hint again.
        UpdateTimer newer(QDBusConnection::sessionBus(), 2000, data.path(), QStringLiteral("0.2.0"));
        SettingsController after(*f.harness.settings, *f.harness.service, *f.harness.bridge, newer);
        QCOMPARE(after.updateInfo().at(1).toMap().value(QStringLiteral("value")).toString(),
                 QStringLiteral("Nothing"));
    }

    void nightlyUpdateNotInstalled() {
        Fixture f(false);
        QCOMPARE(f.updates->state(), UpdateTimer::State::Missing);
        f.goTo(Updates, 0);
        QCOMPARE(f.value(0), QStringLiteral("Not installed"));
        QCOMPARE(f.row(0).value(QStringLiteral("hint")).toString(),
                 QStringLiteral("The update timer is not installed here"));
        QVERIFY(!f.row(0).value(QStringLiteral("enabled")).toBool());
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(), QStringLiteral("The nightly update is not installed here"));
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model->message(), QStringLiteral("The nightly update is not installed here"));
        // While systemd has not answered yet.
        UpdateTimer pending(QDBusConnection::sessionBus());
        SettingsController early(*f.harness.settings, *f.harness.service, *f.harness.bridge, pending);
        QCOMPARE(pending.state(), UpdateTimer::State::Unknown);
        early.key(Qt::Key_Down, false);
        early.key(Qt::Key_Down, false);
        early.key(Qt::Key_Down, false);
        QCOMPARE(early.rows().at(0).toMap().value(QStringLiteral("value")).toString(),
                 QStringLiteral("Unknown"));
        QCOMPARE(early.rows().at(0).toMap().value(QStringLiteral("hint")).toString(),
                 QStringLiteral("systemd has not said yet whether the update timer is on"));
    }

    void saveFailureIsSaid() {
        QTemporaryDir dir;
        QFile blocker(dir.filePath(QStringLiteral("file")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Fixture f;
        // A store whose folder cannot exist: under a plain file.
        glance::SettingsStore broken(dir.filePath(QStringLiteral("file/plasma-glance")));
        SettingsController model(broken, *f.harness.service, *f.harness.bridge, *f.updates);
        model.key(Qt::Key_Return, false);
        model.key(Qt::Key_Right, false);
        QCOMPARE(model.message(), QStringLiteral("The settings could not be saved"));
        QCOMPARE(broken.settings().defaultPosition, QStringLiteral("top_right"));
        // Text entered for a list: refused, and the entry stays open.
        model.key(Qt::Key_Escape, false);
        model.key(Qt::Key_Down, false);
        model.key(Qt::Key_Down, false);
        model.key(Qt::Key_Return, false);
        model.key(Qt::Key_Return, false);
        model.key(Qt::Key_Return, false);
        QCOMPARE(model.page(), QStringLiteral("entry"));
        QVERIFY(!model.submitText(QStringLiteral("https://a.lan")));
        QCOMPARE(model.message(), QStringLiteral("The settings could not be saved"));
        QCOMPARE(model.page(), QStringLiteral("entry"));
    }
};

QTEST_MAIN(SettingsControllerTest)
#include "tst_settingscontroller.moc"
