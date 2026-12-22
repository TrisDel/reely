// The screensaver's segment plan (qml/segments.js), run in a JS engine.
#include <QFile>
#include <QSet>
#include <algorithm>
#include <QJSEngine>
#include <QTest>

class TestSegments : public QObject
{
    Q_OBJECT
    QJSEngine m_js;
    QJSValue m_plan;
    QJSValue m_shuffle;

    QList<int> shuffle(int n, int last)
    {
        const QJSValue res = m_shuffle.call({n, last, m_js.evaluate("Math.random")});
        QList<int> out;
        for (int i = 0; i < res.property("length").toInt(); ++i)
            out << res.property(i).toInt();
        return out;
    }

    // plan() with a fixed "random" value.
    QPair<double, double> plan(double runtime, const QVariantList &chapters, double r)
    {
        const QJSValue rand = m_js.evaluate(QStringLiteral("(function () { return %1 })").arg(r));
        const QJSValue res = m_plan.call({runtime, m_js.toScriptValue(chapters), rand});
        if (res.isError())
            qFatal("%s", qPrintable(res.toString()));
        return {res.property("start").toNumber(), res.property("end").toNumber()};
    }

private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(REEL_QML_DIR "/segments.js"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString src = QString::fromUtf8(f.readAll());
        src.remove(QStringLiteral(".pragma library")); // QML-only directive
        const QJSValue r = m_js.evaluate(src);
        QVERIFY2(!r.isError(), qPrintable(r.toString()));
        m_plan = m_js.globalObject().property("plan");
        QVERIFY(m_plan.isCallable());
        m_shuffle = m_js.globalObject().property("shuffle");
        QVERIFY(m_shuffle.isCallable());
    }

    void shortClipPlaysWhole()
    {
        QCOMPARE(plan(120, {}, 0.7), qMakePair(0.0, 0.0));
        QCOMPARE(plan(270, {}, 0.7), qMakePair(0.0, 0.0));
    }

    void longClipWithoutChapters()
    {
        // One hour: a 3-minute window anywhere, never in the last 30 s.
        for (double r : {0.0, 0.5, 0.999}) {
            const auto [s, e] = plan(3600, {}, r);
            QCOMPARE(e - s, 180.0);
            QVERIFY(s >= 0 && e <= 3600 - 30);
        }
        QCOMPARE(plan(3600, {}, 0.0).first, 0.0);
    }

    void chapterAligned()
    {
        // Scenes of 60 s: start at a scene, include whole scenes up to ~3 min.
        QVariantList ch;
        for (int t = 0; t < 1200; t += 60) ch << t;
        const auto [s, e] = plan(1200, ch, 0.25); // 20 chapters -> index 5
        QCOMPARE(s, 300.0);
        QCOMPARE(e, 480.0);                        // three whole scenes
    }

    void shortScenesAreJoined()
    {
        // 10-second chapters: never a 10-second segment.
        QVariantList ch;
        for (int t = 0; t < 900; t += 10) ch << t;
        const auto [s, e] = plan(900, ch, 0.1);
        QVERIFY(e - s >= 45);
        QVERIFY(e - s <= 180);
    }

    void lastScenePlaysToTheEnd()
    {
        const auto [s, e] = plan(600, {0, 200, 400}, 0.99); // last chapter
        QCOMPARE(s, 400.0);
        QCOMPARE(e, 0.0); // to the end of the file
    }

    void hugeChapterIsCut()
    {
        const auto [s, e] = plan(3600, {0, 3000}, 0.0); // a 50-minute "scene"
        QCOMPARE(s, 0.0);
        QCOMPARE(e, 180.0);
    }

    void shuffleIsAPermutation()
    {
        for (int n : {0, 1, 2, 5, 40}) {
            QList<int> order = shuffle(n, -1);
            std::sort(order.begin(), order.end());
            QList<int> all;
            for (int i = 0; i < n; ++i) all << i;
            QCOMPARE(order, all);
        }
    }

    void shuffleVaries()
    {
        // Five clips: many different orders over 50 starts, every clip first sometimes.
        QSet<QString> orders;
        QSet<int> firsts;
        for (int i = 0; i < 50; ++i) {
            const QList<int> o = shuffle(5, -1);
            QStringList s;
            for (int v : o) s << QString::number(v);
            orders << s.join(',');
            firsts << o.first();
        }
        QVERIFY2(orders.size() > 20, qPrintable(QString::number(orders.size())));
        QCOMPARE(firsts.size(), 5);
    }

    void neverTheSameClipTwiceInARow()
    {
        for (int i = 0; i < 200; ++i) {
            QVERIFY(shuffle(2, 1).first() == 0);
            QVERIFY(shuffle(5, 3).first() != 3);
        }
        QCOMPARE(shuffle(1, 0), QList<int>{0}); // one clip: nothing else to play
    }
};

QTEST_GUILESS_MAIN(TestSegments)
#include "test_segments.moc"
