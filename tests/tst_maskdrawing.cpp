#include "outputharness.h"
#include "output/performancestats.h"

#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests what the outputs draw with a mask (#436), on real output windows rendered offscreen. tst_outputmask
// covers the setting.
class MaskDrawingTest : public QObject, private OutputHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(startEngine());
        checkTestMedia();
    }

    void cleanup()
    {
        closeOutputs();
        QSettings().clear();
    }

    // A mask (#436) is black outside its shape and changes nothing inside it, up to the output's edges.
    // Here it cuts off 192 px on the left, 384 on the right, 108 at the top and 216 at the bottom. The
    // visible part is 1344 x 756 at (192, 108).
    void aMaskIsBlackOutsideItsShape_data()
    {
        using Points = QList<QPoint>;
        QTest::addColumn<int>("shape");
        QTest::addColumn<Points>("black");
        QTest::addColumn<Points>("white");
        QTest::newRow("rectangle") << int(OutputMasks::Rectangle)
            << Points{{191, 486}, {1536, 486}, {864, 107}, {864, 864}, {191, 107}, {1536, 864}}
            << Points{{192, 486}, {1535, 486}, {864, 108}, {864, 863}, {192, 108}, {1535, 108}, {192, 863}, {1535, 863}};
        // The corners' radius is a quarter of 756, 189 px, so each curve passes 55 px in from its corner.
        QTest::newRow("rounded") << int(OutputMasks::RoundedRectangle)
            << Points{{191, 486}, {1536, 486}, {864, 107}, {864, 864}, {192, 108}, {1535, 863}, {244, 160}, {1483, 811}}
            << Points{{192, 486}, {1535, 486}, {864, 108}, {864, 863}, {250, 166}, {1477, 805}, {1477, 166}, {250, 805}};
        // The curve passes (389, 219) and (1339, 753), halfway around each quarter.
        QTest::newRow("ellipse") << int(OutputMasks::Ellipse)
            << Points{{191, 486}, {1536, 486}, {864, 107}, {864, 864}, {192, 108}, {1535, 863}, {385, 215}, {1343, 757}}
            << Points{{195, 486}, {1532, 486}, {864, 110}, {864, 861}, {393, 223}, {1335, 749}, {864, 486}};
    }
    void aMaskIsBlackOutsideItsShape()
    {
        QFETCH(int, shape);
        QFETCH(QList<QPoint>, black);
        QFETCH(QList<QPoint>, white);
        for (const char *role : {"audience", "stage"}) {
            QQuickWindow *w = output(role);
            testPattern()->choose(TestPattern::White, "");
            masks()->setShape(role, OutputMasks::Shape(shape));
            masks()->setSize(role, OutputMasks::Left, 10);
            masks()->setSize(role, OutputMasks::Right, 20);
            masks()->setSize(role, OutputMasks::Top, 10);
            masks()->setSize(role, OutputMasks::Bottom, 20);
            masks()->setSize(role, OutputMasks::Corner, 25);
            const QImage shot = w->grabWindow();
            QCOMPARE(shot.size(), QSize(1920, 1080));
            for (const QPoint &p : black)
                QVERIFY2(shot.pixelColor(p) == QColor(Qt::black), qPrintable(at(role, p, shot)));
            for (const QPoint &p : white)
                QVERIFY2(shot.pixelColor(p) == QColor(Qt::white), qPrintable(at(role, p, shot)));
            QVERIFY(isAll(shot.copy(0, 0, 1920, 1), Qt::black));
            QVERIFY(isAll(shot.copy(0, 1079, 1920, 1), Qt::black));
            QVERIFY(isAll(shot.copy(0, 0, 1, 1080), Qt::black));
            QVERIFY(isAll(shot.copy(1919, 0, 1, 1080), Qt::black));
            snapshot(w, QStringLiteral("mask-%1-%2").arg(role, QLatin1String(QTest::currentDataTag())));
        }
    }

    // Some of the picture is visible at every setting.
    void theLargestAndTheSmallestMask()
    {
        QQuickWindow *w = output("audience");
        testPattern()->choose(TestPattern::White, "");
        masks()->setShape("audience", OutputMasks::Rectangle);
        QVERIFY(isAll(w->grabWindow(), Qt::white));   // nothing is cut off yet
        for (const auto side : {OutputMasks::Left, OutputMasks::Right, OutputMasks::Top, OutputMasks::Bottom})
            masks()->setSize("audience", side, 100);
        QVERIFY(isAll(w->grabWindow().copy(864, 486, 192, 108), Qt::white));
        for (const auto shape : {OutputMasks::RoundedRectangle, OutputMasks::Ellipse}) {
            masks()->setShape("audience", shape);
            QVERIFY(isAll(w->grabWindow().copy(930, 510, 60, 60), Qt::white));
        }
    }

    // The mask covers the slide's background, black, the logo and a test pattern. The performance statistics
    // are readable over it. An output that's off is black all over, as it is without a mask.
    void aMaskCoversEverythingButTheStatistics()
    {
        QQuickWindow *w = output("audience");
        const QRect maskedPart(0, 0, 864, 1080);
        const auto rest = [&] { return w->grabWindow().copy(864, 0, 1056, 1080); };
        const auto masked = [&] { return w->grabWindow().copy(maskedPart); };
        masks()->setShape("audience", OutputMasks::Rectangle);
        masks()->setSize("audience", OutputMasks::Left, 45);

        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isAll(rest(), Qt::red), 5000);
        QVERIFY(isAll(masked(), Qt::black));
        m_live->setLogo(addStill(Qt::blue));
        QVERIFY(m_live->goToLogo());
        QTRY_VERIFY(isMostly(rest(), Qt::blue));
        QVERIFY(isAll(masked(), Qt::black));
        testPattern()->choose(TestPattern::White, "audience");
        QVERIFY(isAll(rest(), Qt::white));
        QVERIFY(isAll(masked(), Qt::black));

        auto *statistics = m_engine->singletonInstance<PerformanceStats *>("Visualis.Ui", "PerformanceStats");
        statistics->setOn(true);
        QVERIFY(!isAll(masked(), Qt::black));
        statistics->setOn(false);
        outputs()->setTurnedOff("audience", true);
        QVERIFY(isAll(w->grabWindow(), Qt::black));
        outputs()->setTurnedOff("audience", false);
    }

    // The mask belongs to the room, so nothing the operator does with the live state removes it.
    void aMaskStaysOnClearAllAndWhenASlideGoesLive()
    {
        QQuickWindow *w = output("audience");
        masks()->setShape("audience", OutputMasks::Ellipse);
        m_live->show(plainLyrics(), 1);
        QVERIFY(m_live->goToBlack());
        m_live->clearAll();
        QCOMPARE(masks()->maskedRoles(), QStringList{"audience"});
        QVERIFY(findItem(w, "outputMask"));
    }

    // An output without a mask draws the same as before masks existed, and has no item for one.
    void anOutputWithoutAMaskDrawsNothingExtra()
    {
        QQuickWindow *w = output("audience");
        m_live->show(plainLyrics(), 1);
        const QImage before = w->grabWindow();
        QVERIFY(!findItem(w, "outputMask"));
        masks()->setShape("stage", OutputMasks::Ellipse);
        QVERIFY(!findItem(w, "outputMask"));
        masks()->setShape("audience", OutputMasks::Ellipse);
        QVERIFY(findItem(w, "outputMask"));
        masks()->setShape("audience", OutputMasks::Off);
        QTRY_VERIFY(!findItem(w, "outputMask"));
        QCOMPARE(w->grabWindow(), before);
    }

    // Changing the mask redraws the output. After that, a still output draws no more frames.
    void aMaskAsksForNoFramesWhileNothingChanges()
    {
        QQuickWindow *w = output("audience");
        masks()->setShape("audience", OutputMasks::RoundedRectangle);
        QSignalSpy frames(w, &QQuickWindow::frameSwapped);
        masks()->setSize("audience", OutputMasks::Left, 10);
        QTRY_VERIFY(!frames.isEmpty());
        QTRY_VERIFY([&] {
            frames.clear();
            QTest::qWait(300);
            return frames.isEmpty();
        }());
    }

    // The rail's picture is 16:9 whatever the output's shape is. It represents the output, so it cuts off the
    // same part. Each point here is where the mask's edge passes on the output, scaled to 1600 x 900.
    void aPictureOfAnotherShapeCutsOffTheSamePart_data()
    {
        QTest::addColumn<double>("outputAspect");
        QTest::addColumn<int>("shape");
        QTest::addColumn<double>("sides");   // left and right
        QTest::addColumn<QPoint>("black");
        QTest::addColumn<QPoint>("white");
        // On 1200 x 900 a 25 % corner is 225 px, so here it's 300 wide and 225 high.
        QTest::newRow("4:3, rounded") << 4.0 / 3 << int(OutputMasks::RoundedRectangle) << 0.0 << QPoint(84, 62) << QPoint(92, 70);
        // On 3600 x 900 a 25 % corner is also 225 px, which is 100 wide here.
        QTest::newRow("4:1, rounded") << 4.0 << int(OutputMasks::RoundedRectangle) << 0.0 << QPoint(26, 62) << QPoint(33, 70);
        // The visible part of 1200 x 900 is 480 wide, so its corner is 120 px. Here that is 160 wide,
        // starting at 480.
        QTest::newRow("4:3, a tall part") << 4.0 / 3 << int(OutputMasks::RoundedRectangle) << 30.0 << QPoint(523, 32) << QPoint(531, 39);
        QTest::newRow("4:3, ellipse") << 4.0 / 3 << int(OutputMasks::Ellipse) << 0.0 << QPoint(230, 128) << QPoint(239, 136);
        QTest::newRow("4:1, ellipse") << 4.0 << int(OutputMasks::Ellipse) << 0.0 << QPoint(230, 128) << QPoint(239, 136);
        QTest::newRow("4:3, sides") << 4.0 / 3 << int(OutputMasks::Rectangle) << 30.0 << QPoint(479, 5) << QPoint(480, 5);
        QTest::newRow("4:1, sides") << 4.0 << int(OutputMasks::Rectangle) << 30.0 << QPoint(479, 5) << QPoint(480, 5);
    }
    void aPictureOfAnotherShapeCutsOffTheSamePart()
    {
        QFETCH(double, outputAspect);
        QFETCH(int, shape);
        QFETCH(double, sides);
        QFETCH(QPoint, black);
        QFETCH(QPoint, white);
        masks()->setShape("audience", OutputMasks::Shape(shape));
        masks()->setSize("audience", OutputMasks::Left, sides);
        masks()->setSize("audience", OutputMasks::Right, sides);
        masks()->setSize("audience", OutputMasks::Corner, 25);
        QQuickWindow w;
        w.setColor(Qt::white);
        w.resize(1600, 900);
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputMask");
        const std::unique_ptr<QObject> mask(component.createWithInitialProperties(
            {{"role", "audience"}, {"width", 1600}, {"height", 900}, {"outputAspect", outputAspect}}));
        QVERIFY2(mask, qPrintable(component.errorString()));
        qobject_cast<QQuickItem *>(mask.get())->setParentItem(w.contentItem());
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const QImage shot = w.grabWindow();
        QCOMPARE(shot.pixelColor(black), QColor(Qt::black));
        QCOMPARE(shot.pixelColor(white), QColor(Qt::white));
    }

private:
    static QString at(const char *role, const QPoint &p, const QImage &shot)
    {
        return QStringLiteral("%1 at %2,%3 is %4").arg(role).arg(p.x()).arg(p.y()).arg(shot.pixelColor(p).name());
    }
};

QTEST_MAIN(MaskDrawingTest)
#include "tst_maskdrawing.moc"
