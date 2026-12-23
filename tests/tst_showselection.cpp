#include "library/showselection.h"

#include <QSignalSpy>
#include <QtTest>

namespace {

QVariantMap slide(const QString &song, const QString &key)
{
    return {{"songId", song}, {"slideKey", key}, {"text", "words"}};
}

// A slide of a reading or a deck has no ids.
QVariantMap otherSlide() { return slide("", ""); }

const QVariantList kSong1{slide("one", "v/0"), slide("one", "c/0"), slide("one", "v/1"), slide("one", "c/0")};
const QVariantList kSong2{slide("two", "v/0")};
const QVariantList kLongSong{slide("long", "v/0"), slide("long", "v/1"), slide("long", "v/2"), slide("long", "v/3")};
const QVariantList kReading{otherSlide(), otherSlide()};

} // namespace

// Tests what ⌘A, ⌘-click (#567) and Shift-click (#579) select in Show mode.
class ShowSelectionTest : public QObject
{
    Q_OBJECT

private slots:
    void theFirstPressSelectsTheItemAndTheNextTheService()
    {
        ShowSelection s;
        s.selectAll(kSong1, kSong1 + kReading + kSong2);
        QCOMPARE(s.count(), 3);   // the repeated chorus counts once
        QCOMPARE(s.songIds(), QStringList{"one"});
        QCOMPARE(s.keysOf("one"), (QStringList{"v/0", "c/0", "v/1"}));
        QCOMPARE(s.skipped(), 0);
        QVERIFY(!s.contains("two", "v/0"));

        s.selectAll(kSong1, kSong1 + kReading + kSong2);
        QCOMPARE(s.count(), 4);
        QCOMPARE(s.songCount(), 2);
        QCOMPARE(s.keysOf("two"), QStringList{"v/0"});
        QCOMPARE(s.skipped(), 2);
        QCOMPARE(s.keysBySong(), (QVariantMap{{"one", QStringList{"v/0", "c/0", "v/1"}}, {"two", QStringList{"v/0"}}}));
    }

    void withEverythingSelectedAnotherPressChangesNothing()
    {
        ShowSelection s;
        s.selectAll(kSong2, kSong1 + kSong2);
        s.selectAll(kSong2, kSong1 + kSong2);
        QSignalSpy changed(&s, &ShowSelection::changed);
        s.selectAll(kSong2, kSong1 + kSong2);
        QCOMPARE(s.count(), 4);
        QCOMPARE(changed.count(), 0);
    }

    // The current item can change while slides are selected, for example when Next goes to another song.
    void aPressOnAnotherItemSelectsThatItem()
    {
        ShowSelection s;
        s.selectAll(kSong1, kSong1 + kSong2);
        s.selectAll(kSong2, kSong1 + kSong2);
        QCOMPARE(s.songIds(), QStringList{"two"});
    }

    void anItemWithNoSongSlidesSelectsTheService()
    {
        ShowSelection s;
        s.selectAll(kReading, kReading + kSong2);
        QCOMPARE(s.keysOf("two"), QStringList{"v/0"});
        QCOMPARE(s.skipped(), 2);

        ShowSelection none;
        none.selectAll(kReading, kReading);
        QCOMPARE(none.count(), 0);
        QCOMPARE(none.skipped(), 0);   // nothing is selected, so there is nothing to explain
    }

    void theSameSongInTwoItemsIsSelectedOnce()
    {
        ShowSelection s;
        s.selectAll(kReading, kSong2 + kReading + kSong2);
        QCOMPARE(s.count(), 1);
        QCOMPARE(s.songCount(), 1);
    }

    void aSlideTogglesInAndOut()
    {
        ShowSelection s;
        s.selectAll(kSong1, kSong1);
        const int before = s.revision();
        s.toggle("one", "c/0");
        QVERIFY(!s.contains("one", "c/0"));
        QVERIFY(s.revision() != before);
        s.toggle("one", "c/0");
        QVERIFY(s.contains("one", "c/0"));
        s.toggle("two", "v/0");
        QCOMPARE(s.songCount(), 2);
        s.toggle("", "");   // a reading's slide
        QCOMPARE(s.count(), 4);
    }

    // Only a ⌘-click keeps the slide from going live, even if the slide can't be selected.
    void aCommandClickTogglesAndAPlainClickEndsTheSelection()
    {
        ShowSelection s;
        QVERIFY(s.clicked("one", "v/0", 0, 0, Qt::ControlModifier));
        QVERIFY(s.contains("one", "v/0"));
        QVERIFY(s.clicked("", "", 1, 0, Qt::ControlModifier));
        QCOMPARE(s.count(), 1);
        QVERIFY(!s.clicked("one", "v/0", 0, 0, Qt::NoModifier));
        QCOMPARE(s.count(), 0);
    }

    // The owner has the list, so a Shift-click asks the owner for the range and changes nothing itself.
    void aShiftClickAsksForARangeAndNeverGoesLive()
    {
        ShowSelection s;
        QSignalSpy asked(&s, &ShowSelection::rangeRequested);
        QVERIFY(s.clicked("one", "v/1", 0, 2, Qt::ShiftModifier));
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked.first(), (QVariantList{0, 2}));
        QVERIFY(s.clicked("", "", 1, 0, Qt::ShiftModifier));   // a reading's slide
        QCOMPARE(asked.count(), 2);
        QCOMPARE(s.count(), 0);
    }

    void aRangeGoesFromTheLastClickAndItsEndMoves()
    {
        const QVariantList service{QVariant(kLongSong), QVariant(kReading), QVariant(kSong2)};
        ShowSelection s;
        s.clicked("long", "v/1", 0, 1, Qt::NoModifier);
        s.selectTo(service, 0, 3);
        QCOMPARE(s.keysOf("long"), (QStringList{"v/1", "v/2", "v/3"}));
        s.selectTo(service, 0, 0);   // back past the click, in the order they're listed
        QCOMPARE(s.keysOf("long"), (QStringList{"v/0", "v/1"}));
        // The range covers several songs and leaves out the reading's slides.
        s.selectTo(service, 2, 0);
        QCOMPARE(s.songIds(), (QStringList{"long", "two"}));
        QCOMPARE(s.count(), 4);
        QCOMPARE(s.skipped(), 2);
    }

    void aRangeCanStartAtACommandClickOrAReadingsSlide()
    {
        const QVariantList service{QVariant(kLongSong), QVariant(kReading), QVariant(kSong2)};
        ShowSelection s;
        s.clicked("long", "v/0", 0, 0, Qt::NoModifier);
        s.clicked("long", "v/2", 0, 2, Qt::ControlModifier);
        s.selectTo(service, 0, 3);
        QCOMPARE(s.keysOf("long"), (QStringList{"v/2", "v/3"}));
        s.clicked("", "", 1, 1, Qt::NoModifier);
        s.selectTo(service, 2, 0);
        QCOMPARE(s.songIds(), QStringList{"two"});
        QCOMPARE(s.skipped(), 1);
        s.selectTo(service, 1, 0);   // only the reading's slides
        QCOMPARE(s.count(), 0);
    }

    // With no click before it, a Shift-click selects its own slide, and the next range starts there.
    void aRangeWithNoClickBeforeItIsOneSlide()
    {
        const QVariantList service{QVariant(kLongSong), QVariant(kSong2)};
        ShowSelection s;
        s.selectTo(service, 0, 2);
        QCOMPARE(s.keysOf("long"), QStringList{"v/2"});
        s.selectTo(service, 0, 1);
        QCOMPARE(s.keysOf("long"), (QStringList{"v/1", "v/2"}));
        s.reset();
        QCOMPARE(s.count(), 0);
        s.selectTo(service, 0, 3);
        QCOMPARE(s.keysOf("long"), QStringList{"v/3"});
    }

    // Song one lists its chorus twice. The range starts at the chorus that was clicked.
    void aRangeStartsAtTheClickedCopyOfARepeatedSlide()
    {
        ShowSelection s;
        s.clicked("one", "c/0", 0, 3, Qt::NoModifier);
        s.selectTo({QVariant(kSong1)}, 0, 2);
        QCOMPARE(s.keysOf("one"), (QStringList{"v/1", "c/0"}));
    }

    // The service changed after the click.
    void aRangeFindsAClickedSlideThatMoved()
    {
        ShowSelection s;
        s.clicked("two", "v/0", 0, 0, Qt::NoModifier);
        s.selectTo({QVariant(kLongSong), QVariant(kSong2)}, 0, 3);
        QCOMPARE(s.songIds(), (QStringList{"long", "two"}));
        QCOMPARE(s.count(), 2);
        s.clicked("gone", "v/0", 0, 0, Qt::NoModifier);
        s.selectTo({QVariant(kLongSong)}, 0, 3);
        QCOMPARE(s.keysOf("long"), QStringList{"v/3"});
        s.selectTo({QVariant(kLongSong)}, 5, 0);   // a place that isn't listed
        QCOMPARE(s.keysOf("long"), QStringList{"v/3"});
    }

    void takingTheLastSlideOutEndsTheSelection()
    {
        ShowSelection s;
        s.selectAll(kReading, kReading + kSong2);
        s.toggle("two", "v/0");
        QCOMPARE(s.count(), 0);
        QCOMPARE(s.skipped(), 0);
    }

    void slidesThatAreGoneAreDropped()
    {
        ShowSelection s;
        s.selectAll(kSong1, kSong1 + kReading + kSong2);
        s.selectAll(kSong1, kSong1 + kReading + kSong2);
        s.keepOnly(kSong2 + QVariantList{slide("one", "v/1")});
        QCOMPARE(s.keysOf("one"), QStringList{"v/1"});
        QCOMPARE(s.count(), 2);
    }

    void onlyAChangeSignals()
    {
        ShowSelection s;
        QSignalSpy changed(&s, &ShowSelection::changed);
        s.clear();
        s.keepOnly({});
        s.toggle("one", "");
        QCOMPARE(changed.count(), 0);
        s.selectAll(kSong1, kSong1);
        QCOMPARE(changed.count(), 1);
        s.keepOnly(kSong1);
        QCOMPARE(changed.count(), 1);
        s.clear();
        QCOMPARE(changed.count(), 2);
        QCOMPARE(s.count(), 0);
    }
};

QTEST_MAIN(ShowSelectionTest)
#include "tst_showselection.moc"
