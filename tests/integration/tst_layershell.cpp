// The layer-shell adapter against a real compositor: a private, headless KWin started by
// with-kwin.sh (own runtime, config, cache, state and data directories, own session bus).
#include "layershellsurface.h"
#include "serviceprocess.h"

#include <LayerShellQt/Window>

#include <QGuiApplication>
#include <QPainter>
#include <QRasterWindow>
#include <QTest>

using namespace testing;

namespace {

class Window : public QRasterWindow {
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(QRect(QPoint(), size()), Qt::darkBlue);
    }
};

glance::Placement corner() {
    glance::Placement placement;
    placement.anchors = Qt::TopEdge | Qt::RightEdge;
    placement.margins = QMargins(0, 40, 40, 0);
    placement.size = QSize(540, 304);
    return placement;
}

glance::Placement whole() {
    glance::Placement placement;
    placement.anchors = Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge;
    placement.size = QSize(1920, 1080);
    return placement;
}

} // namespace

class LayerShellTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() {
        QCOMPARE(QGuiApplication::platformName(), QStringLiteral("wayland"));
        QCOMPARE(glance::makeSurfaceBackend(QGuiApplication::platformName())->name(),
                 QStringLiteral("layer-shell"));
    }

    void passiveSurface() {
        Window window;
        glance::LayerShellSurface surface;
        surface.attach(&window);
        surface.configure(&window, corner(), false);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QCOMPARE(window.size(), QSize(540, 304));
        QCOMPARE(LayerShellQt::Window::get(&window)->layer(), LayerShellQt::Window::LayerOverlay);
        QCOMPARE(LayerShellQt::Window::get(&window)->keyboardInteractivity(),
                 LayerShellQt::Window::KeyboardInteractivityNone);
        QTest::qWait(500);
        QVERIFY(!window.isActive());
    }

    void exclusiveSurfaceTakesFocus() {
        Window window;
        glance::LayerShellSurface surface;
        surface.attach(&window);
        surface.configure(&window, corner(), true);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QTRY_VERIFY(window.isActive());
    }

    void remapBackToPassive() {
        Window window;
        glance::LayerShellSurface surface;
        surface.attach(&window);
        surface.configure(&window, corner(), true);
        window.show();
        QTRY_VERIFY(window.isActive());
        window.hide();
        surface.configure(&window, corner(), false);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QTest::qWait(500);
        QVERIFY(!window.isActive());
    }

    void fullscreenCoversOutput() {
        Window window;
        glance::LayerShellSurface surface;
        surface.attach(&window);
        surface.configure(&window, whole(), true);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QTRY_COMPARE(window.size(), QSize(1920, 1080));
    }

    // A mapped surface takes a new size (a camera's picture arrived) without being mapped again.
    void resizeWhileMapped() {
        Window window;
        glance::LayerShellSurface surface;
        surface.attach(&window);
        surface.configure(&window, corner(), false);
        window.show();
        QTRY_VERIFY(window.isExposed());
        QCOMPARE(window.size(), QSize(540, 304));
        glance::Placement square = corner();
        square.size = QSize(404, 452);
        surface.configure(&window, square, false);
        QTRY_COMPARE(window.size(), QSize(404, 452));
        QVERIFY(window.isExposed());
    }

    void serviceMapsOnWayland() {
        ServiceProcess service;
        QVERIFY(service.startReady());
        QVERIFY(service.indexOf(QStringLiteral("surface backend \"layer-shell\"")) >= 0);
        QCOMPARE(
            runCli({QStringLiteral("show"), QStringLiteral("--notify"), QStringLiteral("Doorbell")}).exitCode,
            0);
        QVERIFY(service.waitForLine(QStringLiteral("surface passive")));
        QCOMPARE(runCli({QStringLiteral("dismiss")}).exitCode, 0);
        QVERIFY(service.waitForLine(QStringLiteral("surface unmapped")));
        QCOMPARE(service.stop(), 0);
    }
};

QTEST_MAIN(LayerShellTest)
#include "tst_layershell.moc"
