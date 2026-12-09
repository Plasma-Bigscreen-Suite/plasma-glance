#include "geometry.h"
#include "settings.h"

#include <QTest>

using namespace glance;

namespace {

// A camera overlay as Home Assistant asks for it: no aspect, so the camera's own shape.
ShowSpec cameraSpec(const QString &title = QStringLiteral("Front door")) {
    ShowSpec spec;
    spec.content.type = QStringLiteral("camera");
    spec.content.cameras = {Camera{QStringLiteral("camera.front_door"), title, {}, 5}};
    spec.aspect = QStringLiteral("auto");
    return spec;
}

QRect safeArea(const QSize &screen, double overscan) {
    const int x = qRound(overscan * screen.width());
    const int y = qRound(overscan * screen.height());
    return QRect(x, y, screen.width() - 2 * x, screen.height() - 2 * y);
}

} // namespace

class GeometryTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void scale() {
        QCOMPARE(referenceScale(QSize(1920, 1080)), 1.0);
        QCOMPARE(referenceScale(QSize(3840, 2160)), 2.0);
        QCOMPARE(referenceScale(QSize(1280, 720)), 720.0 / 1080.0);
        QCOMPARE(referenceScale(QSize()), 1.0);
    }

    void fullscreenCoversTheScreen() {
        const Placement p = place(QSize(3840, 2160), ShowSpec(), Presentation::Fullscreen, 0.05, 200);
        QCOMPARE(p.anchors, Qt::TopEdge | Qt::BottomEdge | Qt::LeftEdge | Qt::RightEdge);
        QCOMPARE(p.margins, QMargins());
        QCOMPARE(p.size, QSize(3840, 2160));
    }

    // The quick menu: every first-level tile inside the overscan-safe area, without scrolling, at
    // the resolutions televisions run and at every overscan the settings allow.
    void menuFitsOnOnePage_data() {
        QTest::addColumn<QSize>("screen");
        QTest::addColumn<double>("overscan");
        for (const QSize &screen : {QSize(1280, 720), QSize(1920, 1080), QSize(3840, 2160)}) {
            for (const double overscan : {0.0, 0.05, kMaxOverscan}) {
                const QByteArray name =
                    QByteArray::number(screen.height()) + "p overscan " + QByteArray::number(overscan);
                QTest::newRow(name.constData()) << screen << overscan;
            }
        }
    }

    void menuFitsOnOnePage() {
        QFETCH(QSize, screen);
        QFETCH(double, overscan);
        const MenuLayout layout = menuLayout(screen, overscan);
        const int marginX = qRound(overscan * screen.width());
        const int marginY = qRound(overscan * screen.height());
        const QRect safe(marginX, marginY, screen.width() - 2 * marginX, screen.height() - 2 * marginY);
        QVERIFY(safe.contains(layout.panel));
        // On the left edge, as tall as the safe area.
        QCOMPARE(layout.panel.topLeft(), safe.topLeft());
        QCOMPARE(layout.panel.height(), safe.height());
        QCOMPARE(layout.columns, kMenuColumns);
        const int rows = (kMenuTiles + kMenuColumns - 1) / kMenuColumns;
        QVERIFY2(layout.rowsFit >= rows, qPrintable(QString::number(layout.rowsFit)));
        // Every tile of the first level, laid out as the view lays it out, is inside the panel.
        for (int index = 0; index < kMenuTiles; ++index) {
            const int row = index / kMenuColumns;
            const int column = index % kMenuColumns;
            const QRect tile(layout.panel.x() + layout.padding + column * (layout.tileWidth + layout.gap),
                             layout.panel.y() + layout.padding + layout.headerHeight + layout.spacing +
                                 row * (layout.tileHeight + layout.gap),
                             layout.tileWidth, layout.tileHeight);
            QVERIFY2(layout.panel.contains(tile), qPrintable(QStringLiteral("tile %1").arg(index)));
        }
        // The footer below the last row that fits is inside too.
        const int footerTop = layout.panel.y() + layout.padding + layout.headerHeight + layout.spacing +
                              layout.rowsFit * (layout.tileHeight + layout.gap) - layout.gap + layout.spacing;
        QVERIFY(footerTop + layout.footerHeight + layout.padding <= layout.panel.bottom() + 1);
        // The programme stays visible: the panel takes less than half the width.
        QVERIFY(layout.panel.width() < screen.width() / 2);

        // The window is placed where the layout says, whatever the presentation.
        ShowSpec spec;
        spec.content.type = QStringLiteral("tv-controls");
        for (const Presentation presentation : {Presentation::Interactive, Presentation::Fullscreen}) {
            const Placement placement = place(screen, spec, presentation, overscan, 0);
            QCOMPARE(rectOf(screen, placement), layout.panel);
        }
    }

    void menuReferenceSizes() {
        const MenuLayout layout = menuLayout(QSize(1920, 1080), 0.05);
        QCOMPARE(layout.panel, QRect(96, 54, 712, 972));
        QCOMPARE(layout.tileWidth, MenuMetrics::tileWidth);
        QCOMPARE(layout.tileHeight, MenuMetrics::tileHeight);
        QCOMPARE(layout.rowsFit, 6);
        QCOMPARE(menuLayout(QSize(1280, 720), 0.05).panel, QRect(64, 36, 475, 648));
        // A screen narrower than the panel: the panel shrinks to the safe width.
        QCOMPARE(menuLayout(QSize(400, 1080), 0.0).panel.width(), 400);
        QCOMPARE(menuLayout(QSize(), 0.0).rowsFit, 0);
        Content content;
        content.type = QStringLiteral("notification");
        QVERIFY(!sidePanel(content));
    }

    void defaultsAt4k() {
        // top_right, 28% wide, 16:9, the overscan-safe margin of 5% on each edge.
        const Placement p = place(QSize(3840, 2160), ShowSpec(), Presentation::Passive, 0.05, 200);
        QCOMPARE(p.anchors, Qt::TopEdge | Qt::RightEdge);
        QCOMPARE(p.margins, QMargins(0, 108, 192, 0));
        QCOMPARE(p.size, QSize(1075, 605));
    }

    void positions_data() {
        QTest::addColumn<QString>("position");
        QTest::addColumn<int>("anchors");
        QTest::addColumn<QMargins>("margins");
        QTest::newRow("top_left") << "top_left" << int(Qt::TopEdge | Qt::LeftEdge) << QMargins(40, 40, 0, 0);
        QTest::newRow("bottom_right")
            << "bottom_right" << int(Qt::BottomEdge | Qt::RightEdge) << QMargins(0, 0, 40, 40);
        QTest::newRow("bottom_left") << "bottom_left" << int(Qt::BottomEdge | Qt::LeftEdge)
                                     << QMargins(40, 0, 0, 40);
        QTest::newRow("center") << "center" << 0 << QMargins();
    }

    void positions() {
        QFETCH(QString, position);
        QFETCH(int, anchors);
        QFETCH(QMargins, margins);
        ShowSpec spec;
        spec.position = position;
        spec.margin = 20;
        const Placement p = place(QSize(3840, 2160), spec, Presentation::Interactive, 0.05, 200);
        QCOMPARE(int(p.anchors), anchors);
        QCOMPARE(p.margins, margins);
    }

    void aspects_data() {
        QTest::addColumn<QString>("aspect");
        QTest::addColumn<QSize>("size");
        QTest::newRow("16:9") << "16:9" << QSize(960, 540);
        QTest::newRow("4:3") << "4:3" << QSize(960, 720);
        QTest::newRow("1:1") << "1:1" << QSize(960, 960);
        QTest::newRow("auto") << "auto" << QSize(960, 250);
    }

    void aspects() {
        QFETCH(QString, aspect);
        QFETCH(QSize, size);
        ShowSpec spec;
        spec.width = 0.5;
        spec.aspect = aspect;
        QCOMPARE(place(QSize(1920, 1080), spec, Presentation::Passive, 0.0, 250).size, size);
    }

    void tooTallKeepsTheAspect() {
        ShowSpec spec;
        spec.width = 1.0;
        spec.aspect = QStringLiteral("1:1");
        const Placement p = place(QSize(1920, 1080), spec, Presentation::Passive, 0.05, 0);
        QCOMPARE(p.size, QSize(972, 972));
    }

    void tooTallAutoIsCut() {
        ShowSpec spec;
        spec.aspect = QStringLiteral("auto");
        const Placement p = place(QSize(1920, 1080), spec, Presentation::Passive, 0.05, 5000);
        QCOMPARE(p.size.height(), 972);
        QCOMPARE(p.size.width(), 538);
    }

    void widthNeverPassesTheMargins() {
        ShowSpec spec;
        spec.width = 1.0;
        spec.aspect = QStringLiteral("auto");
        QCOMPARE(place(QSize(1920, 1080), spec, Presentation::Passive, 0.05, 100).size.width(), 1728);
    }

    void neverEmpty() {
        ShowSpec spec;
        spec.aspect = QStringLiteral("auto");
        spec.margin = 400;
        const Placement p = place(QSize(10, 100), spec, Presentation::Passive, 0.05, 0);
        QCOMPARE(p.size, QSize(1, 1));
    }

    void rects() {
        const QSize screen(1920, 1080);
        ShowSpec spec;
        spec.width = 0.5;
        spec.margin = 10;
        QCOMPARE(rectOf(screen, place(screen, spec, Presentation::Passive, 0.05, 0)),
                 QRect(950, 10, 960, 540));
        spec.position = QStringLiteral("bottom_left");
        QCOMPARE(rectOf(screen, place(screen, spec, Presentation::Passive, 0.05, 0)),
                 QRect(10, 530, 960, 540));
        spec.position = QStringLiteral("center");
        QCOMPARE(rectOf(screen, place(screen, spec, Presentation::Passive, 0.05, 0)),
                 QRect(480, 270, 960, 540));
        QCOMPARE(rectOf(screen, place(screen, spec, Presentation::Fullscreen, 0.05, 0)),
                 QRect(0, 0, 1920, 1080));
    }

    void marginScalesFrom1080p() {
        ShowSpec spec;
        spec.margin = 50;
        QCOMPARE(place(QSize(3840, 2160), spec, Presentation::Passive, 0.05, 0).margins,
                 QMargins(0, 100, 100, 0));
        QCOMPARE(place(QSize(1280, 720), spec, Presentation::Passive, 0.05, 0).margins,
                 QMargins(0, 33, 33, 0));
    }
    // What the owner saw: a square camera in a camera card. Before the fix the card was a fixed
    // 16:9 frame (the picture a narrow square between bars, its name over its bottom sixth), and
    // with aspect "auto" a camera, which has no text height, got a card one pixel tall.
    void squareCameraFillsItsCard() {
        const QSize screen(1920, 1080);
        ShowSpec spec = cameraSpec(QString());
        const Placement p = place(screen, spec, Presentation::Passive, 0.05, 0, QSize(1024, 1024));
        QCOMPARE(p.size, QSize(404, 404));
        // Not a line, and the same area as the 16:9 card of the same width (538x302).
        QVERIFY(qAbs(p.size.width() * p.size.height() - 538 * 303) < 538 * 3);
    }

    void followsPictureOnlyForAutoCameras() {
        QVERIFY(followsPicture(cameraSpec()));
        ShowSpec fixed = cameraSpec();
        fixed.aspect = QStringLiteral("16:9");
        QVERIFY(!followsPicture(fixed));
        ShowSpec text;
        text.content.type = QStringLiteral("notification");
        text.aspect = QStringLiteral("auto");
        QVERIFY(!followsPicture(text));
    }

    void displaySizes() {
        QCOMPARE(displaySize(QSize(640, 480), QRect(), 0), QSize(640, 480));
        QCOMPARE(displaySize(QSize(640, 480), QRect(0, 0, 600, 480), 0), QSize(600, 480));
        QCOMPARE(displaySize(QSize(640, 480), QRect(), 90), QSize(480, 640));
        QCOMPARE(displaySize(QSize(640, 480), QRect(), 180), QSize(640, 480));
        QCOMPARE(displaySize(QSize(640, 480), QRect(), 270), QSize(480, 640));
        QCOMPARE(displaySize(QSize(640, 480), QRect(), -90), QSize(480, 640));
    }

    void titleStrip() {
        QCOMPARE(cameraTitleHeight(QSize(1920, 1080), true, Presentation::Passive), 48);
        QCOMPARE(cameraTitleHeight(QSize(1280, 720), true, Presentation::Interactive), 32);
        QCOMPARE(cameraTitleHeight(QSize(1920, 1080), false, Presentation::Passive), 0);
        QCOMPARE(cameraTitleHeight(QSize(1920, 1080), true, Presentation::Fullscreen), 0);
    }

    // Before the first picture: the 16:9 card of the requested width, as before.
    void placeholderIsTheUsualCard() {
        QCOMPARE(pictureBox(538, QSize(), QSize(1728, 972)), QSize(538, 303));
        QCOMPARE(place(QSize(1920, 1080), cameraSpec(QString()), Presentation::Passive, 0.05, 0).size,
                 QSize(538, 303));
    }

    void cameraShapes_data() {
        QTest::addColumn<QSize>("screen");
        QTest::addColumn<QSize>("picture");
        QTest::addColumn<QString>("position");
        QTest::addColumn<double>("width");
        for (const QSize &screen : {QSize(1280, 720), QSize(1920, 1080)}) {
            for (const QSize &picture : {QSize(1920, 1080), QSize(1024, 1024), QSize(640, 480),
                                         QSize(480, 640), QSize(3840, 1080), QSize(1080, 1920)}) {
                for (const QString &position : {QStringLiteral("top_right"), QStringLiteral("center")}) {
                    for (const double width : {0.28, 0.5, 1.0}) {
                        const QByteArray name = QByteArray::number(screen.height()) + "p " +
                                                QByteArray::number(picture.width()) + "x" +
                                                QByteArray::number(picture.height()) + " " +
                                                position.toLatin1() + " " + QByteArray::number(width);
                        QTest::newRow(name.constData()) << screen << picture << position << width;
                    }
                }
            }
        }
    }

    // The card has the picture's shape (to a pixel of rounding), stays inside the overscan-safe
    // area, keeps the area a 16:9 card of that width would have unless it hits the edges, and the
    // name is in a strip of its own.
    void cameraShapes() {
        QFETCH(QSize, screen);
        QFETCH(QSize, picture);
        QFETCH(QString, position);
        QFETCH(double, width);
        ShowSpec spec = cameraSpec();
        spec.position = position;
        spec.width = width;
        for (const Presentation presentation : {Presentation::Passive, Presentation::Interactive}) {
            const Placement p = place(screen, spec, presentation, 0.05, 0, picture);
            const QRect rect = rectOf(screen, p);
            QVERIFY2(safeArea(screen, 0.05).contains(rect), qPrintable(QStringLiteral("%1x%2 at %3,%4")
                                                                           .arg(rect.width())
                                                                           .arg(rect.height())
                                                                           .arg(rect.x())
                                                                           .arg(rect.y())));
            const int strip = cameraTitleHeight(screen, true, presentation);
            const QSize box(p.size.width(), p.size.height() - strip);
            const double want = static_cast<double>(picture.width()) / picture.height();
            const double got = static_cast<double>(box.width()) / box.height();
            QVERIFY2(qAbs(got - want) / want < 0.01, qPrintable(QString::number(got)));
            QVERIFY(box.width() <= picture.width() * kMaxPictureUpscale + 1);
            const int requested = qMin(qRound(width * screen.width()), safeArea(screen, 0.05).width());
            const double area = requested * (requested * 9.0 / 16.0);
            const bool edge = box.width() >= safeArea(screen, 0.05).width() - 1 ||
                              box.height() >= safeArea(screen, 0.05).height() - strip - 1;
            QVERIFY(edge || qAbs(box.width() * box.height() - area) / area < 0.01);
        }
        // Fullscreen is the whole screen; the view puts bars around the picture.
        QCOMPARE(place(screen, spec, Presentation::Fullscreen, 0.05, 0, picture).size, screen);
    }

    void tinyPictureIsNotBlownUp() {
        QCOMPARE(pictureBox(538, QSize(160, 120), QSize(1728, 972)), QSize(320, 240));
        // A thin strip of a picture still gets a card at least a pixel wide and tall.
        QCOMPARE(pictureBox(538, QSize(4000, 1), QSize(1728, 972)), QSize(1728, 1));
    }

    void fixedAspectCameraKeepsItsFrame() {
        ShowSpec spec = cameraSpec();
        spec.aspect = QStringLiteral("16:9");
        QCOMPARE(place(QSize(1920, 1080), spec, Presentation::Passive, 0.05, 0, QSize(1024, 1024)).size,
                 QSize(538, 303));
    }
};

QTEST_GUILESS_MAIN(GeometryTest)
#include "tst_geometry.moc"
