#include "scripture/layouttextmeasure.h"
#include "scripture/passage.h"

#include <QtTest>

using namespace visualis;

namespace {

// A 1000x500 output, so sizes read easily: 0.1 is a 50 px font.
const QSize kOutput(1000, 500);

RegionStyle fullFrame()
{
    RegionStyle style;
    style.frame = QRectF(0, 0, 1, 1);
    style.maxSize = 0.1;
    style.minSize = 0.02;
    return style;
}

QString words(int count)
{
    QStringList list;
    for (int i = 0; i < count; ++i)
        list << QStringLiteral("grace");
    return list.join(QLatin1Char(' '));
}

} // namespace

class LayoutTextMeasureTest : public QObject
{
    Q_OBJECT

private slots:
    void shortTextFitsAtMaxSize()
    {
        const LayoutTextMeasure measure(fullFrame(), kOutput);
        QVERIFY(measure.fits(QStringLiteral("Amazing grace"), 0.1));
        QVERIFY(measure.fits(QString(), 0.1));
    }

    void longTextFitsOnlyWhenSmaller()
    {
        const LayoutTextMeasure measure(fullFrame(), kOutput);
        QVERIFY(!measure.fits(words(100), 0.1));
        QVERIFY(measure.fits(words(100), 0.02));
    }

    void aSmallerFrameHoldsLess()
    {
        const QString text = words(30);
        QVERIFY(LayoutTextMeasure(fullFrame(), kOutput).fits(text, 0.05));

        RegionStyle narrow = fullFrame();
        narrow.frame = QRectF(0.45, 0, 0.1, 1);
        QVERIFY(!LayoutTextMeasure(narrow, kOutput).fits(text, 0.05));

        RegionStyle shallow = fullFrame();
        shallow.frame = QRectF(0, 0.45, 1, 0.1);
        QVERIFY(!LayoutTextMeasure(shallow, kOutput).fits(text, 0.05));
    }

    void lineHeightAndPaddingTakeRoom()
    {
        // Six or seven lines of about 60 px in a 500 px frame: room to spare, until lines are
        // spaced three times apart or the box fill pads the text in.
        const QString text = words(40);
        QVERIFY(LayoutTextMeasure(fullFrame(), kOutput).fits(text, 0.1));

        RegionStyle spaced = fullFrame();
        spaced.lineHeight = 3.0;
        QVERIFY(!LayoutTextMeasure(spaced, kOutput).fits(text, 0.1));

        RegionStyle padded = fullFrame();
        padded.fill.enabled = true;
        padded.fill.padding = 0.2;
        QVERIFY(!LayoutTextMeasure(padded, kOutput).fits(text, 0.1));

        // A stroke with no fill also pads the text, so the text doesn't overlap the stroke (#400).
        RegionStyle stroked = fullFrame();
        stroked.fill.padding = 0.2;
        stroked.boxStroke.enabled = true;
        QVERIFY(!LayoutTextMeasure(stroked, kOutput).fits(text, 0.1));
        stroked.boxStroke.enabled = false;
        QVERIFY(LayoutTextMeasure(stroked, kOutput).fits(text, 0.1));
    }

    void aWordWiderThanTheFrameDoesntFit()
    {
        RegionStyle narrow = fullFrame();
        narrow.frame = QRectF(0, 0, 0.1, 1);
        const LayoutTextMeasure measure(narrow, kOutput);
        QVERIFY(!measure.fits(QStringLiteral("Supercalifragilisticexpialidocious"), 0.1));
    }

    // A reading shows no markers, so its breaks don't depend on its template's list key (#600).
    void aListKeyDoesntChangeWhatFits()
    {
        RegionStyle style = fullFrame();
        style.frame = QRectF(0.1, 0.1, 0.6, 0.6);
        RegionStyle listed = style;
        listed.list = TextList::Number;
        int fitting = 0;
        for (int n = 1; n <= 80; ++n) {
            const bool fits = LayoutTextMeasure(style, kOutput).fits(words(n), 0.08);
            QCOMPARE(LayoutTextMeasure(listed, kOutput).fits(words(n), 0.08), fits);
            fitting += fits;
        }
        QVERIFY(fitting > 5 && fitting < 80);
    }

    void splitSlidesFitTheFrame()
    {
        const LayoutTextMeasure measure(fullFrame(), kOutput);
        QList<Verse> verses;
        for (int n = 1; n <= 20; ++n)
            verses << Verse{QStringLiteral("PSA"), 119, n, n, false, words(12), words(12), false};
        SplitOptions options;
        options.maxSize = 0.1;
        options.minSize = 0.02;

        const QList<PassageSlide> slides = splitPassage(Passage{QStringLiteral("KJV"), {}, verses}, measure, options);
        QVERIFY(slides.size() > 1);
        for (const PassageSlide &slide : slides)
            QVERIFY2(measure.fits(slide.text, 0.1), qPrintable(slide.text));
    }
};

QTEST_MAIN(LayoutTextMeasureTest)
#include "tst_layouttextmeasure.moc"
