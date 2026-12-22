#include "ui/slidepick.h"

#include <QtTest>

// Tests the Delete key's picks that name a song slide (#558).
class SlidePickTest : public QObject
{
    Q_OBJECT

private slots:
    void aPickNamesItsSlide()
    {
        QCOMPARE(SlidePicks::inEdit("group/2"), QStringLiteral("slide:group/2"));   // forget("slide") drops it
        QCOMPARE(SlidePicks::inShow("song", "group/2"), QStringLiteral("showSlide:song|group/2"));
        QCOMPARE(SlidePicks::read(SlidePicks::inEdit("group/2")), (SlidePick{true, "", "group/2"}));
        QCOMPARE(SlidePicks::read(SlidePicks::inShow("song", "group/2")), (SlidePick{false, "song", "group/2"}));
    }

    void aSlideWithNoKeyCantBePicked()
    {
        QCOMPARE(SlidePicks::inEdit(""), QString());
        QCOMPARE(SlidePicks::inShow("song", ""), QString());
        QCOMPARE(SlidePicks::inShow("", "group/2"), QString());
    }

    void otherPicksNameNoSlide()
    {
        for (const char *pick : {"", "item:1", "template:1", "slideshow:1", "showSlide:song"})
            QVERIFY2(SlidePicks::read(pick) == SlidePick(), pick);
    }
};

QTEST_MAIN(SlidePickTest)
#include "tst_slidepick.moc"
