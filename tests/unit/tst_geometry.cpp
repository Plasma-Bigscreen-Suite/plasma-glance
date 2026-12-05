#include "geometry.h"

#include <QTest>

using namespace glance;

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
};

QTEST_GUILESS_MAIN(GeometryTest)
#include "tst_geometry.moc"
