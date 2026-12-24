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

} // namespace

// CutText's bookkeeping, with a stand-in for the measuring: text that contains "long" is cut.
// tst_layouttextmeasure checks the real measuring against the audience output.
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
            return r.text.contains("long");
        });
    }

    void aCutSlideIsUnknownThenCut()
    {
        QSignalSpy changed(m_cut.get(), &CutText::changed);
        QSignalSpy finished(m_cut.get(), &CutText::finished);
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Unknown);
        QVERIFY(m_cut->cutRegions(slide("long")).isEmpty());
        QVERIFY(m_cut->busy());
        QCOMPARE(changed.count(), 0);   // a binding that asks never triggers itself
        QCOMPARE(m_measured.size(), 0);

        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(!m_cut->busy());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_cut->revision(), 1);
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Cut);
        QCOMPARE(m_cut->cutRegions(slide("long")), QStringList{"main"});
    }

    // Otherwise every tile would look its slide up again for each slide that fits.
    void textThatFitsChangesNothing()
    {
        QSignalSpy changed(m_cut.get(), &CutText::changed);
        QSignalSpy finished(m_cut.get(), &CutText::finished);
        m_cut->answerFor(slide("short"));
        QTRY_COMPARE(finished.count(), 1);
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

    // Moving a box in front of another doesn't change its text's room.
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

    void aChangedAspectForgetsTheAnswers()
    {
        m_cut->answerFor(slide("long"));
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_size, QSize(1920, 1080));

        QSignalSpy changed(m_cut.get(), &CutText::changed);
        m_cut->setAudienceAspect(16.0 / 9.0);   // the same shape
        m_cut->setAudienceAspect(0);            // not a shape
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Cut);

        m_cut->setAudienceAspect(4.0 / 3.0);
        QCOMPARE(changed.count(), 1);   // the views ask again
        QCOMPARE(m_cut->answerFor(slide("long")), CutText::Answer::Unknown);
        QTRY_VERIFY(!m_cut->busy());
        QCOMPARE(m_size, QSize(1440, 1080));
    }

    // The window keeps handling events while a long service is measured.
    void manySlidesAreMeasuredInSlices()
    {
        CutText slow([](const ContentRegion &, QSize) {
            QElapsedTimer t;
            t.start();
            while (t.nsecsElapsed() < 100'000) { }
            return true;
        });
        for (int i = 0; i < 2000; ++i)
            slow.answerFor(slide(QString::number(i)));
        int turns = 0;
        QTimer other;
        connect(&other, &QTimer::timeout, this, [&] { ++turns; });
        other.start(0);
        QSignalSpy changed(&slow, &CutText::changed);
        QTRY_VERIFY_WITH_TIMEOUT(!slow.busy(), 30000);
        QVERIFY2(turns >= 10, qPrintable(QString::number(turns)));
        QVERIFY2(changed.count() >= 10 && changed.count() < 1000, qPrintable(QString::number(changed.count())));   // once a slice
        QCOMPARE(slow.answerFor(slide("1999")), CutText::Answer::Cut);
    }

    // Once it has more answers than it keeps, it starts over, and still answers everything asked.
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
