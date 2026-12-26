#include "live/cuttext.h"
#include "live/liveitem.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTimer>
#include <QtTest>

using namespace visualis;

namespace {

ContentRegion region(const QString &text)
{
    ContentRegion r;
    r.text = text;
    return r;
}

Content slide(const QString &text)
{
    Content content;
    content.regions.insert("main", region(text));
    return content;
}

// This stand-in takes 0.1 ms and reports all text as cut.
bool slowMeasure(const ContentRegion &, QSize)
{
    QElapsedTimer t;
    t.start();
    while (t.nsecsElapsed() < 100'000) { }
    return true;
}

} // namespace

// These tests check which answers CutText queues, stores and forgets. A stand-in replaces the measuring and
// reports text that contains "long" as cut, and text that contains "tight" as cut on an output narrower than 16:9.
// tst_regionlayout checks the real measuring against the audience output.
class CutTextTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_measured.clear();
        m_cut = std::make_unique<CutText>([this](const ContentRegion &r, QSize size) {
            m_measured << r.text;
            m_size = size;
            return r.text.contains("long") || (r.text.contains("tight") && size.width() < 1900);
        });
    }

    void aCutSlideIsUnknownThenCut()
    {
        QSignalSpy changed(m_cut.get(), &CutText::revisionChanged);
        QSignalSpy answers(m_cut.get(), &CutText::answersChanged);
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Unknown);
        QVERIFY(m_cut->cutRegions(slide("long")).isEmpty());
        QVERIFY(m_cut->busy());
        QCOMPARE(changed.count(), 0);   // a binding that asks never triggers itself
        QCOMPARE(m_measured.size(), 0);

        QTRY_COMPARE(answers.count(), 1);
        QVERIFY(!m_cut->busy());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_cut->revision(), 1);
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Cut);
        QCOMPARE(m_cut->cutRegions(slide("long")), QStringList{"main"});
    }

    // Otherwise every tile would look up its slide again for each slide that fits.
    void textThatFitsChangesNothing()
    {
        QSignalSpy changed(m_cut.get(), &CutText::revisionChanged);
        QSignalSpy answers(m_cut.get(), &CutText::answersChanged);
        m_cut->answerFor(slide("short"));
        QTRY_COMPARE(answers.count(), 1);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_cut->answerFor(slide("short")), CutText::Answer::Fits);
        QCOMPARE(m_cut->messageFor(slide("short")), QString());
    }

    void theSameTextIsMeasuredOnce()
    {
        for (int i = 0; i < 3; ++i)
            m_cut->answerFor(slide("short"));
        QTRY_VERIFY(!m_cut->busy());
        m_cut->answerFor(slide("short"));
        QVERIFY(!m_cut->busy());
        QCOMPARE(m_measured, QStringList{"short"});
    }

    // QRectF's == ignores a difference this small, so the two slides have the same key.
    void aFrameThatDiffersOnlyByRoundingIsNotMeasuredAgain()
    {
        Content content = slide("short");
        content.regions["main"].style.frame = QRectF(0.1, 0.1, 0.3, 0.3);
        m_cut->answerFor(content);
        QTRY_VERIFY(!m_cut->busy());
        content.regions["main"].style.frame = QRectF(0.1, 0.1, 0.1 + 0.2, 0.1 + 0.2);
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Fits);
        QCOMPARE(m_measured.size(), 1);
    }

    void aChangedStyleOrMarkupIsMeasuredAgain()
    {
        Content content = slide("short");
        m_cut->answerFor(content);
        QTRY_VERIFY(!m_cut->busy());
        content.regions["main"].style.maxSize = 0.2;
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Unknown);
        content.regions["main"].styled = true;
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Unknown);
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_measured.size(), 3);
        QCOMPARE(m_cut->answerFor(slide("short")), CutText::Answer::Fits);   // still known
        QCOMPARE(m_measured.size(), 3);
    }

    // Moving a box in front of another doesn't change the room that its text has.
    void aChangedOrderIsNotMeasuredAgain()
    {
        Content content = slide("short");
        m_cut->answerFor(content);
        QTRY_VERIFY(!m_cut->busy());
        content.regions["main"].order = 4;
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Fits);
    }

    void blankTextIsNeverMeasured()
    {
        QCOMPARE(m_cut->answerFor(slide("")), CutText::Answer::Fits);
        QCOMPARE(m_cut->answerFor(slide(" \n ")), CutText::Answer::Fits);
        QCOMPARE(m_cut->answerFor(Content()), CutText::Answer::Fits);
        QVERIFY(!m_cut->busy());
    }

    // The audience output doesn't draw a lower third that goes only to the livestream (#387), and a
    // livestream of another shape could fit it.
    void textOnlyOnTheLivestreamIsNeverCut()
    {
        Content content = slide("long");
        content.route = LowerThirdRoute::Livestream;
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Fits);
        QVERIFY(!m_cut->busy());

        content.route = LowerThirdRoute::Both;
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Unknown);
        QTRY_COMPARE(m_cut->answerFor(content), CutText::Answer::Cut);
        content.route = LowerThirdRoute::Livestream;   // the same text, now measured
        QCOMPARE(m_cut->answerFor(content), CutText::Answer::Fits);
        QCOMPARE(m_cut->messageFor(content), QString());
    }

    void anotherOutputSizeIsMeasuredAgain()
    {
        m_cut->answerFor(slide("long"));
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_size, QSize(1920, 1080));

        QSignalSpy changed(m_cut.get(), &CutText::revisionChanged);
        QSignalSpy answers(m_cut.get(), &CutText::answersChanged);
        m_cut->setOutputSize(QSize(1920, 1080));   // the same
        m_cut->setOutputSize(QSize());
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Cut);

        m_cut->setOutputSize(QSize(1440, 1080));
        QCOMPARE(changed.count(), 1);   // the views ask again
        QCOMPARE(answers.count(), 1);   // and so does the pre-service check
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Unknown);
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_size, QSize(1440, 1080));
    }

    // An answer belongs to the size it was measured at, even if the output changes while a slide waits to be
    // measured. The answers for a size are kept in case the output returns to that size.
    void anAnswerBelongsToItsSize()
    {
        QCOMPARE(m_cut->answerFor(slide("tight")), CutText::Answer::Unknown);   // waiting, at 16:9
        m_cut->setOutputSize(QSize(1440, 1080));
        QCOMPARE(m_cut->answerFor(slide("tight")), CutText::Answer::Unknown);
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_cut->answerFor(slide("tight")), CutText::Answer::Cut);
        m_cut->setOutputSize(QSize(1920, 1080));
        QTRY_COMPARE(m_cut->answerFor(slide("tight")), CutText::Answer::Fits);
        m_cut->setOutputSize(QSize(1440, 1080));
        QCOMPARE(m_cut->answerFor(slide("tight")), CutText::Answer::Cut);
    }

    // A slide whose template has its own shape (#603) keeps its mark when the output's shape changes.
    void aShapedSlideKeepsItsAnswerOnAnotherOutput()
    {
        Content four = slide("tight");
        four.shape = {4, 3};
        m_cut->answerFor(four);
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_cut->answerFor(four), CutText::Answer::Cut);
        m_cut->setOutputSize(QSize(2520, 1080));
        QCOMPARE(m_cut->answerFor(four), CutText::Answer::Cut);
        QVERIFY(!m_cut->busy());
    }

    // A template with its own shape (#603) is measured at that shape, whatever shape the output has. The same words
    // in another shape are measured separately.
    void aTemplatesShapeIsMeasuredAtThatShape()
    {
        Content four = slide("long");
        four.shape = {4, 3};
        m_cut->answerFor(slide("long"));
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_size, QSize(1920, 1080));
        QCOMPARE(m_cut->answerFor(four), CutText::Answer::Unknown);
        QVERIFY(m_cut->cutRegions(four).isEmpty());
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_size, QSize(1440, 1080));
        QCOMPARE(m_cut->answerFor(four), CutText::Answer::Cut);
        QCOMPARE(m_cut->cutRegions(four), QStringList{"main"});
        QCOMPARE(m_measured, (QStringList{"long", "long"}));   // each once
        // Two names for the same shape are measured once.
        four.shape = {8, 6};
        QCOMPARE(m_cut->answerFor(four), CutText::Answer::Cut);
    }

    // The window keeps handling events while CutText measures a long service. CutText notifies the views
    // and the check once, at the end.
    void manySlidesAreMeasuredInSlices()
    {
        CutText slow(slowMeasure);
        for (int i = 0; i < 2000; ++i)
            slow.answerFor(slide(QString::number(i)));
        int turns = 0;
        QTimer other;
        connect(&other, &QTimer::timeout, this, [&] { ++turns; });
        other.start(0);
        QSignalSpy changed(&slow, &CutText::revisionChanged);
        QSignalSpy answers(&slow, &CutText::answersChanged);
        QTRY_VERIFY_WITH_TIMEOUT(!slow.busy(), 30000);
        QVERIFY2(turns >= 10, qPrintable(QString::number(turns)));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(answers.count(), 1);
        QCOMPARE(slow.answerFor(slide("1999")), CutText::Answer::Cut);
    }

    // Typing in Edit or Reflow keeps asking for new drafts. The answers asked for earlier still come in.
    void typingDoesntHoldUpTheAnswers()
    {
        CutText slow(slowMeasure);
        for (int i = 0; i < 200; ++i)   // several slices
            slow.answerFor(slide(QString::number(i)));
        int drafts = 0;
        QTimer typing;
        connect(&typing, &QTimer::timeout, this, [&] {
            for (int i = 0; i < 100; ++i)   // more than a slice measures
                slow.answerFor(slide(QStringLiteral("draft %1").arg(++drafts)));
        });
        typing.start(0);
        QSignalSpy answers(&slow, &CutText::answersChanged);
        QVERIFY(answers.wait());
        QVERIFY(slow.busy());   // with the drafts typed meanwhile
        QCOMPARE(slow.answerFor(slide("199")), CutText::Answer::Cut);
    }

    // When CutText has more answers than it keeps, it forgets them all and starts over. It still answers
    // every request.
    void itForgetsWhenFull()
    {
        const int many = CutText::kKept + 10;
        for (int i = 0; i < many; ++i)
            m_cut->answerFor(slide(QString::number(i)));
        QTRY_VERIFY_WITH_TIMEOUT(!m_cut->busy(), 30000);
        QCOMPARE(m_cut->answerFor(slide("0")), CutText::Answer::Fits);
        QCOMPARE(m_cut->answerFor(slide("new")), CutText::Answer::Unknown);
        QCOMPARE(m_cut->answerFor(slide("0")), CutText::Answer::Unknown);
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_cut->answerFor(slide("new")), CutText::Answer::Fits);
    }

    void theMessageNamesWhatIsCut_data()
    {
        QTest::addColumn<QStringList>("cut");
        QTest::addColumn<QString>("message");
        QTest::newRow("text") << QStringList{"main"} << "The end of the text is cut off on the screen.";
        QTest::newRow("reference") << QStringList{"reference"} << "The end of the reference is cut off on the screen.";
        QTest::newRow("credit") << QStringList{"credit"} << "The end of the credit line is cut off on the screen.";
        QTest::newRow("a box of the template's own") << QStringList{"box_7"} << "The end of a text box is cut off on the screen.";
        QTest::newRow("two") << QStringList{"main", "reference"}
                             << "The ends of the text and the reference are cut off on the screen.";
        QTest::newRow("side by side") << QStringList{"main", "main_2", "attribution_2"}
                                      << "The ends of the text and the attribution are cut off on the screen.";
        QTest::newRow("three") << QStringList{"main", "box_1", "box_2", "attribution"}
                               << "The ends of the text, the attribution and a text box are cut off on the screen.";
    }

    void theMessageNamesWhatIsCut()
    {
        QFETCH(QStringList, cut);
        QFETCH(QString, message);
        Content content;
        content.regions.insert("fits", region("short"));
        for (const QString &id : cut)
            content.regions.insert(id, region("long " + id));
        m_cut->answerFor(content);
        QTRY_VERIFY(!m_cut->busy());
        cut.sort();
        QCOMPARE(m_cut->cutRegions(content), cut);
        QCOMPARE(m_cut->messageFor(content), message);
    }

private:
    std::unique_ptr<CutText> m_cut;
    QStringList m_measured;
    QSize m_size;
};

QTEST_MAIN(CutTextTest)
#include "tst_cuttext.moc"
