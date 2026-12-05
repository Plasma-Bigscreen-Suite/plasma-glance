#include "mjpeg.h"

#include <QTest>

using namespace glance;

class MjpegTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void boundary_data() {
        QTest::addColumn<QByteArray>("contentType");
        QTest::addColumn<QByteArray>("boundary");
        QTest::newRow("plain") << QByteArray("multipart/x-mixed-replace;boundary=frame")
                               << QByteArray("frame");
        QTest::newRow("spaces") << QByteArray("Multipart/X-Mixed-Replace; charset=x; Boundary=abc ")
                                << QByteArray("abc");
        QTest::newRow("quoted") << QByteArray("multipart/x-mixed-replace; boundary=\"--myb\"")
                                << QByteArray("--myb");
        QTest::newRow("other type") << QByteArray("image/jpeg") << QByteArray();
        QTest::newRow("no boundary") << QByteArray("multipart/x-mixed-replace; x=1") << QByteArray();
        QTest::newRow("too long") << QByteArray("multipart/x-mixed-replace;boundary=" + QByteArray(71, 'b'))
                                  << QByteArray();
    }

    void boundary() {
        QFETCH(QByteArray, contentType);
        QFETCH(QByteArray, boundary);
        QCOMPARE(MjpegParser::boundaryFrom(contentType), boundary);
    }

    void partsWithContentLength() {
        MjpegParser parser("frame");
        const QByteArray stream =
            "preamble\r\n--frame\r\nContent-Type: image/jpeg\r\nContent-Length: 4\r\n\r\nAB\r\n"
            "\r\n--frame\r\nContent-Length:3\r\n\r\nXYZ\r\n--frame\r\n";
        // Byte by byte: every split point is handled.
        for (char c : stream)
            QVERIFY(parser.feed(QByteArray(1, c)));
        QCOMPARE(parser.takeParts(), (QList<QByteArray>{"AB\r\n", "XYZ"}));
        QVERIFY(parser.takeParts().isEmpty());
        QVERIFY(!parser.failed());
    }

    void partsWithoutContentLength() {
        MjpegParser parser("--b");
        QVERIFY(parser.feed(
            "--b\nContent-Type: image/jpeg\n\nfirst\n--b\r\n\r\nsecond\r\n--b\r\n\r\n\r\n--b--\r\n"));
        QCOMPARE(parser.takeParts(), (QList<QByteArray>{"first", "second"}));
        // After the closing delimiter nothing more is read.
        QVERIFY(parser.feed("garbage"));
        QVERIFY(parser.takeParts().isEmpty());
    }

    void waitsForTheRestOfAPart() {
        MjpegParser parser("f");
        QVERIFY(parser.feed("--f\r\nContent-Length: 10\r\n\r\n12345"));
        QVERIFY(parser.takeParts().isEmpty());
        QVERIFY(parser.feed("67890"));
        QCOMPARE(parser.takeParts(), (QList<QByteArray>{"1234567890"}));
        QVERIFY(parser.feed("--f\r\n\r\nopen ended"));
        QVERIFY(parser.takeParts().isEmpty());
    }

    void failures_data() {
        QTest::addColumn<QByteArray>("stream");
        QTest::newRow("bad length") << QByteArray("--f\r\nContent-Length: x\r\n\r\n");
        QTest::newRow("negative length") << QByteArray("--f\r\nContent-Length: -1\r\n\r\n");
        QTest::newRow("length too large") << QByteArray("--f\r\nContent-Length: 65\r\n\r\n");
        QTest::newRow("part too large") << QByteArray("--f\r\n\r\n" + QByteArray(65, 'x'));
        QTest::newRow("delimiter line too long") << QByteArray("--f" + QByteArray(5000, 'x'));
        QTest::newRow("headers too long") << QByteArray("--f\r\n" + QByteArray(5000, 'h'));
        QTest::newRow("many headers") << QByteArray("--f\r\n") + QByteArray("X-A: b\r\n").repeated(700);
    }

    void failures() {
        QFETCH(QByteArray, stream);
        MjpegParser parser("f", 64);
        QVERIFY(!parser.feed(stream));
        QVERIFY(parser.failed());
        QVERIFY(!parser.feed("--f\r\n\r\nok\r\n--f"));
    }

    void dropsGarbageBeforeTheFirstDelimiter() {
        MjpegParser parser("frame", 64);
        for (int i = 0; i < 100; ++i)
            QVERIFY(parser.feed(QByteArray(100, 'g')));
        QVERIFY(parser.feed("--fra"));
        QVERIFY(parser.feed("me\r\nContent-Length: 2\r\n\r\nok"));
        QCOMPARE(parser.takeParts(), (QList<QByteArray>{"ok"}));
    }
};

QTEST_GUILESS_MAIN(MjpegTest)
#include "tst_mjpeg.moc"
