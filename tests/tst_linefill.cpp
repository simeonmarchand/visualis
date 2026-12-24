#include "outputharness.h"
#include "pixelrows.h"
#include "template/overrides.h"

#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

#include <algorithm>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Checks the pixels of a fill behind each line of text (#402), on real output windows.
class LineFillTest : public QObject, private OutputHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(startEngine()); }
    void cleanup()
    {
        closeOutputs();
        QSettings().clear();
    }

    // The fill goes behind each line that has words, and the output shows between and beside the bars (#402).
    void aLineFillLeavesTheRestOfTheBoxClear()
    {
        QQuickWindow *w = showBox("audience", lineFill(), QStringLiteral("Joy\n\nWorld of wonders"));
        QVERIFY(w);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy\n\nWorld of wonders"));
        const QList<QRect> bars = barsIn(w);
        QCOMPARE(bars.size(), 2);   // the empty line has none
        const int line = visibleLyrics(w)->property("contentHeight").toInt() / 3;
        const int words = visibleLyrics(w)->property("contentWidth").toInt();
        QVERIFY2(qAbs(bars[1].width() - (words + 2 * 11)) <= 2, qPrintable(QString::number(bars[1].width())));
        QVERIFY(bars[0].width() < bars[1].width() / 2);
        for (const QRect &bar : bars) {
            QVERIFY(qAbs(bar.center().x() - 960) <= 1);
            QVERIFY2(qAbs(bar.height() - (line + 2 * 11)) <= 2, qPrintable(QString::number(bar.height())));
        }
        QVERIFY(qAbs(bars[1].top() - bars[0].top() - 2 * line) <= 2);
        snapshot(w, "audience-line-fill");

        // Clearing the words also removes the bars.
        m_live->clearText();
        QTRY_COMPARE(barsIn(w).size(), 0);
    }

    // Overlapping bars are one shade. Their opacity is the fill's opacity times the text's (#402).
    void overlappingBarsAreOneShade()
    {
        RegionStyle style = lineFill();
        style.fill.padding = 0.03;   // 32 pixels, so two lines' bars overlap by 64
        style.opacity = 0.5;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy\nJoy"));
        QVERIFY(w);
        QTRY_COMPARE(barsIn(w).size(), 1);
        const QRect bars = barsIn(w).first();
        QVERIFY(bars.height() < 2 * (visibleLyrics(w)->property("contentHeight").toInt() / 2 + 64) - 60);
        const QImage shot = w->grabWindow();
        for (int y = bars.top() + 1; y < bars.bottom(); ++y) {
            const QColor c = shot.pixelColor(QPoint(bars.left() + 10, y) * shot.devicePixelRatio());
            QVERIFY2(qAbs(c.red() - 64) <= 2 && qAbs(c.green() - 34) <= 2 && c.blue() <= 2, qPrintable(c.name()));
        }
    }

    // The bars are where the words are, and never extend past the frame's sides (#402).
    void barsFollowTheTextsAlignment()
    {
        RegionStyle style = lineFill();
        style.hAlign = HAlign::Right;
        style.vAlign = VAlign::Bottom;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy\n\nWorld"));
        QVERIFY(w);
        const auto right = [](const QRect &bar) { return bar.right() + 1; };
        QTRY_COMPARE(barsIn(w).size(), 2);
        QTRY_COMPARE(right(barsIn(w).first()), 1440);
        QCOMPARE(right(barsIn(w).last()), 1440);
        QVERIFY(qAbs(barsIn(w).last().bottom() + 1 - 756) <= 1);

        style.hAlign = HAlign::Left;
        style.vAlign = VAlign::Top;
        showBox("audience", style, QStringLiteral("Joy\n\nWorld"));
        QTRY_COMPARE(barsIn(w).first().topLeft(), QPoint(480, 324));
        QCOMPARE(barsIn(w).last().left(), 480);

        // The bars also stay inside the box when the text wraps to the full width or is too long for the box.
        showBox("audience", style, QStringLiteral("World of wonders ").repeated(20));
        QTRY_VERIFY(visibleLyrics(w)->property("truncated").toBool());
        for (const QRect &bar : barsIn(w))
            QVERIFY(QRect(480, 324, 960, 432).contains(bar));
    }

    // The bars turn and flip with the box (#401, #402).
    void barsTurnAndFlipWithTheBox()
    {
        RegionStyle style = lineFill();
        style.hAlign = HAlign::Left;
        style.vAlign = VAlign::Top;
        style.flipH = true;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy"));
        QVERIFY(w);
        QTRY_COMPARE(barsIn(w).size(), 1);
        QTRY_COMPARE(barsIn(w).first().topRight(), QPoint(1439, 324));

        // After a quarter turn clockwise about (960, 540), the box's top left corner is at the top right.
        style.flipH = false;
        const QSize upright = barsIn(w).first().size();
        QVERIFY(upright.width() < 300 && upright.height() < 150);   // the bar, not the 960 by 432 box
        style.rotation = 90;
        showBox("audience", style, QStringLiteral("Joy"));
        QTRY_VERIFY(barsIn(w).size() == 1 && qAbs(barsIn(w).first().top() - 60) <= 1);
        const QRect turned = barsIn(w).first();
        QVERIFY(qAbs(turned.right() + 1 - 1176) <= 1);
        QVERIFY(qAbs(turned.height() - upright.width()) <= 2 && qAbs(turned.width() - upright.height()) <= 2);
        snapshot(w, "audience-line-fill-turned");
    }

    // The first frame after a cut has the new slide's bars, at the size its text shrank to (#402).
    void theBarsCutWithTheText()
    {
        RegionStyle style = lineFill();
        style.minSize = 0.03;
        Song song = oneSlide(QStringLiteral("Joy"));
        const QString longSlide = QStringLiteral("Let every heart prepare him room ").repeated(5);
        song.groups[0].slides << longSlide << QStringLiteral("World");
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(song, [&](Template &t) { t.regions[0].style = style; }), 0);
        QTRY_COMPARE(barsIn(w).size(), 1);
        for (const QString &slide : {longSlide, QStringLiteral("World")}) {
            m_live->next();
            const QImage first = w->grabWindow();
            QCOMPARE(shownLyrics(w), slide);
            QTest::qWait(100);
            QCOMPARE(w->grabWindow(), first);
            const int words = visibleLyrics(w)->property("contentWidth").toInt();
            int widest = 0;
            for (const QRect &bar : barsIn(w))
                widest = std::max(widest, bar.width());
            QVERIFY2(qAbs(widest - (words + 2 * 11)) <= 2, qPrintable(QStringLiteral("%1, words %2").arg(widest).arg(words)));
        }
    }

    // During a fade the bars are as faint as their words (#402).
    void theBarsFadeWithTheText()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) {
            t.regions[0].style = lineFill();
            t.transitions.content = {TransitionKind::Fade, kLongFadeMs};
        }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        m_live->next();
        QTRY_VERIFY(visibleLyrics(w)->opacity() > 0.2);
        for (const char *name : {"lyricsA", "lyricsB"}) {
            QQuickItem *bars = findItem(w, qPrintable(QString(name) + "FillLines"));
            QVERIFY(bars);
            QVERIFY(qAbs(bars->opacity() - 0.5 * findItem(w, name)->opacity()) < 1e-4);
        }
    }

    // A lower third's bars show on the audience output and on the livestream (#402).
    void aLowerThirdHasBarsOnBothOutputs()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        Template t = builtInLowerThirdTemplate();
        t.id = QUuid::createUuid();
        const QRectF frame = t.regions[0].style.frame;
        t.regions[0].style = lineFill();
        t.regions[0].style.frame = frame;
        t.regions[0].style.maxSize = t.regions[0].style.minSize = 0.04;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Text;
        item.title = item.body = QStringLiteral("Pastor Jane Doe\nWelcome");
        overrides::setTemplate(item.overrides, t.id);
        m_live->show(liveItem(item, std::nullopt, templateSet({t}), {}), 0);
        QTRY_COMPARE(barsIn(audience).size(), 2);
        for (const QRect &bar : barsIn(audience))
            QVERIFY(bar.width() < 0.5 * 1920 * frame.width());
        snapshot(audience, "audience-line-fill-lower-third");
        for (QQuickWindow *w : {audience, livestream}) {
            QObject *layer = findItem(w, w == audience ? "audienceLowerThird" : "livestreamLowerThird");
            QVERIFY(layer);
            QQuickItem *bars = findItem(w, "lowerThirdAFillLines");
            if (!bars || !bars->isVisible())
                bars = findItem(w, "lowerThirdBFillLines");
            QVERIFY2(bars && bars->isVisible(), qPrintable(w->title()));
        }
    }

    // The stage has no lines to put a fill behind, so a file that sets this fill gets a filled box (#402).
    void aStageBoxFillsTheWholeBox()
    {
        QQuickWindow *w = showBox("stage", lineFill(), QStringLiteral("Joy"));
        QVERIFY(w);
        QTRY_COMPARE(text(w, "stageText_current"), QStringLiteral("Joy"));
        QTRY_VERIFY(findItem(w, "stageFill_current") && findItem(w, "stageFill_current")->isVisible());
        QTRY_VERIFY(qAbs(w->grabWindow().pixelColor(490, 334).red() - 128) <= 1);
    }

    // On a GPU, Qt doesn't draw a fill or stroke that is turned on while its parent is hidden, not even
    // through the shadow effect (#402). So the box stays visible while its shadow is on. BoxShape takes it out
    // of the scene another way, and the shadow effect draws it.
    void aFillTurnedOnUnderTheBoxShadowIsShown()
    {
        RegionStyle style = lineFill();
        style.fill.enabled = false;
        style.boxShadow.enabled = true;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy"));
        QVERIFY(w);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy"));
        const QString name = visibleLyrics(w)->objectName();
        QVERIFY(!findItem(w, qPrintable(name + "Fill"))->isVisible());

        style.fill.enabled = true;
        style.fill.lines = false;
        style.boxStroke.enabled = true;
        showBox("audience", style, QStringLiteral("Joy"));
        QTRY_VERIFY(findItem(w, qPrintable(name + "Fill"))->isVisible());
        QVERIFY(findItem(w, qPrintable(name + "Stroke"))->isVisible());
        QVERIFY(findItem(w, qPrintable(name + "BoxShadow"))->isVisible());

        style.fill.lines = true;
        showBox("audience", style, QStringLiteral("Joy"));
        QTRY_VERIFY(findItem(w, qPrintable(name + "FillLines")) && findItem(w, qPrintable(name + "FillLines"))->isVisible());
        QVERIFY(!findItem(w, qPrintable(name + "Fill"))->isVisible());
    }

private:
    // Returns plainBox with a half-transparent orange fill behind each line, in a box from (480, 324) to
    // (1440, 756). The fill's padding is 11 pixels.
    static RegionStyle lineFill()
    {
        RegionStyle s = plainBox();
        s.frame = QRectF(0.25, 0.3, 0.5, 0.4);
        s.maxSize = s.minSize = 0.08;
        s.lineHeight = 1.0;
        s.fill = {true, QStringLiteral("#ff8800"), 0.5, 0.0, 0.01, true};
        return s;
    }
    // Returns the bounds of each bar. Where bars touch, returns the bounds of each part with the same ends.
    static QList<QRect> barsIn(QQuickWindow *w) { return pixelRows(w->grabWindow(), GroupRows::SameWidth, 40); }
};

QTEST_MAIN(LineFillTest)
#include "tst_linefill.moc"
