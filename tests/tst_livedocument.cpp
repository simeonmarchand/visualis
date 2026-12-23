#include "live/livedocument.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "song/slidelist.h"

#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

// A song that plays Verse, Chorus, Verse 2, Chorus. The Chorus has two slides.
Song repeatingSong()
{
    Song song;
    song.id = QUuid::createUuid();
    song.title = "Repeats";
    song.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {"First"}},
                   Group{QUuid::createUuid(), "Chorus", {}, {"Sing", "Louder"}},
                   Group{QUuid::createUuid(), "Verse 2", {}, {"Second"}}};
    song.arrangements = {Arrangement{QUuid::createUuid(), "Usual",
                                     {song.groups[0].id, song.groups[1].id, song.groups[2].id, song.groups[1].id}, {}}};
    return song;
}

QString key(const Song &song, int group, int slide = 0)
{
    return slideKey(song.groups[group].id, slide);
}

// The keys as Edit lists them, in the song's own arrangement.
QStringList listed(const Song &song)
{
    return {key(song, 0), key(song, 1, 0), key(song, 1, 1), key(song, 2), key(song, 1, 0), key(song, 1, 1)};
}

LiveItem serviceItem(const Song &song)
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Song;
    item.ref = song.id;
    return liveItem(item, song, templateSet({}), {});
}

LiveItem textItem()
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Text;
    item.title = "Welcome";
    item.body = "Hello";
    return liveItem(item, std::nullopt, templateSet({}), {});
}

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

} // namespace

// Which slide of the document open in an editor is live (#578).
class LiveDocumentTest : public QObject
{
    Q_OBJECT

private slots:
    void aSongIsLiveFromAServiceOrTheLibrary()
    {
        const Song song = repeatingSong();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlideKeys(listed(song));
        QVERIFY(!document.live());
        QCOMPARE(document.row(), -1);

        QVERIFY(live.show(serviceItem(song), 3));
        QVERIFY(document.live());
        QCOMPARE(document.slideKey(), key(song, 2));
        QCOMPARE(document.row(), 3);

        QVERIFY(live.show(liveSong(song, {}, templateSet({}), {}), 0));
        QVERIFY(document.live());
        QCOMPARE(document.row(), 0);
    }

    void anotherSongIsNotLive()
    {
        const Song song = repeatingSong(), other = repeatingSong();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlideKeys(listed(song));
        QVERIFY(live.show(serviceItem(song)));
        QVERIFY(document.live());
        QVERIFY(live.show(serviceItem(other)));
        QVERIFY(!document.live());
        QCOMPARE(document.slideKey(), QString());
        QCOMPARE(document.row(), -1);
    }

    // With no document open, both ids can be empty.
    void noDocumentIsNeverLive()
    {
        LiveState live;
        LiveDocument document(&live);
        QVERIFY(!document.live());
        QVERIFY(live.show(textItem()));   // its song has no id
        QVERIFY(!document.live());
    }

    // Both plays of the Chorus have the same keys. Only the one that's live is marked, as in Show.
    void aRepeatedGroupMarksThePlayThatIsLive()
    {
        const Song song = repeatingSong();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlideKeys(listed(song));
        QVERIFY(live.show(serviceItem(song), 2));
        QCOMPARE(document.row(), 2);
        QVERIFY(live.goToSlide(5));
        QCOMPARE(document.row(), 5);
        QCOMPARE(document.slideKey(), key(song, 1, 1));
    }

    // The service can play the song in another order than Edit lists it.
    void aServicesOwnOrderFindsTheSlideInEditsOrder()
    {
        Song song = repeatingSong();
        const QStringList inEdit = listed(song);
        song.arrangements[0].sequence = {song.groups[2].id, song.groups[1].id, song.groups[1].id, song.groups[1].id};
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlideKeys(inEdit);
        QVERIFY(live.show(serviceItem(song), 0));
        QCOMPARE(document.row(), 3);   // Verse 2
        QVERIFY(live.goToSlide(5));    // the third Chorus, where Edit lists two
        QCOMPARE(document.row(), 4);
        document.setSlideKeys({key(song, 0)});   // an arrangement in Edit without the Chorus
        QCOMPARE(document.row(), -1);
        QVERIFY(document.live());
    }

    // Edit lists a disabled slide, but it never goes live, so the rows and the live slides don't match one to one.
    void aDisabledSlideBeforeItDoesNotMoveTheMark()
    {
        Song song = repeatingSong();
        song.groups[1].slideOverrides = {QJsonObject{{"enabled", false}}, {}};
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlideKeys(listed(song));
        QVERIFY(live.show(serviceItem(song), 1));
        QCOMPARE(live.currentText(), QStringLiteral("Louder"));
        QCOMPARE(document.row(), 2);
    }

    // PassageEditor names a reading by its service item, and each slide by its group's id alone.
    void anItemIsFoundByItsIdAndItsGroups()
    {
        const LiveItem item = textItem();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(item.id()));
        document.setSlideKeys({idText(QUuid::createUuid()), idText(item.slides[0].slide.groupId)});
        QVERIFY(live.show(item));
        QVERIFY(document.live());
        QCOMPARE(document.row(), 1);
    }

    // A clear or a cover changes LiveMark's word, not which slide is live. Nothing here is redrawn for it.
    void itReportsOnlyAChange()
    {
        const Song song = repeatingSong();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlideKeys(listed(song));
        QSignalSpy changed(&document, &LiveDocument::changed);
        QVERIFY(live.show(serviceItem(song)));
        QCOMPARE(changed.count(), 1);
        live.clearText();
        live.goToBlack();
        QCOMPARE(changed.count(), 1);
        QVERIFY(document.live());
        QVERIFY(live.goToSlide(1));
        QCOMPARE(changed.count(), 2);
    }
};

QTEST_GUILESS_MAIN(LiveDocumentTest)
#include "tst_livedocument.moc"
