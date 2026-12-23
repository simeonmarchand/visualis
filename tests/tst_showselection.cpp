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
const QVariantList kReading{otherSlide(), otherSlide()};

} // namespace

// Tests what ⌘A and ⌘-click select in Show mode (#567).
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
        QVERIFY(s.clicked("one", "v/0", Qt::ControlModifier));
        QVERIFY(s.contains("one", "v/0"));
        QVERIFY(s.clicked("", "", Qt::ControlModifier));
        QCOMPARE(s.count(), 1);
        QVERIFY(!s.clicked("one", "v/0", Qt::NoModifier));
        QCOMPARE(s.count(), 0);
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
