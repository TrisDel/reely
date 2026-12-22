// The QR code item's encoder: the phone address the TV shows on the Games
// set-up page comes out as a well-formed code.
#include <QTest>

#include "ui/QrCode.h"

class TestQr : public QObject
{
    Q_OBJECT
private slots:
    void encodesTheGamesAddress()
    {
        int size = 0;
        const std::vector<bool> m = QrCode::encode(QStringLiteral("http://192.168.178.24:8080/#games"), &size);
        QCOMPARE(size, 29);                       // version 3 at medium error correction
        QCOMPARE(int(m.size()), size * size);
        // The three finder patterns: a dark ring with a dark 3x3 core.
        for (auto [ox, oy] : {std::pair{0, 0}, std::pair{size - 7, 0}, std::pair{0, size - 7}}) {
            for (int i = 0; i < 7; ++i) {
                QVERIFY(m[size_t(oy * size + ox + i)]);                // top edge
                QVERIFY(m[size_t((oy + 6) * size + ox + i)]);          // bottom edge
            }
            QVERIFY(!m[size_t((oy + 1) * size + ox + 1)]);             // the light ring
            QVERIFY(m[size_t((oy + 3) * size + ox + 3)]);              // the core
        }
    }

    void nothingToShow()
    {
        int size = -1;
        QVERIFY(QrCode::encode(QString(), &size).empty());
        QCOMPARE(size, 0);
        QVERIFY(QrCode::encode(QString(5000, QLatin1Char('x')), &size).empty());   // too long
        QCOMPARE(size, 0);
    }
};

QTEST_GUILESS_MAIN(TestQr)
#include "test_qr.moc"
