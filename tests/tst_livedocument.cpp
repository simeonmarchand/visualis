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

// The slides as Edit lists them: in the song's own arrangement, including its disabled slides.
QVariantList listed(const Song &song)
{
    QVariantList out;
    for (const LiveSlide &s : liveSong(song, {}, templateSet({}), {}, /*includeDisabled=*/true).slides)
        out << QVariantMap{{"key", slideKey(s.slide.groupId, s.slide.indexInGroup)}, {"text", s.slide.text}};
    return out;
}

LiveItem serviceItem(const Song &song, const QUuid &id = QUuid::createUuid())
{
    ServiceItem item;
    item.id = id;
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
        document.setSlides(listed(song));
        QVERIFY(!document.live());
        QCOMPARE(document.row(), -1);

        QVERIFY(live.show(serviceItem(song), 3));
        QVERIFY(document.live());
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
        document.setSlides(listed(song));
        QVERIFY(live.show(serviceItem(song)));
        QVERIFY(document.live());
        QVERIFY(live.show(serviceItem(other)));
        QVERIFY(!document.live());
        QCOMPARE(document.row(), -1);
    }

    // Whether saving an edit to the song changes the screen (#581). It does only while an item that is still in
    // the running service plays the song. A song that went live from the library doesn't change (#44).
    void anEditReachesTheScreenOnlyThroughTheService()
    {
        const Song song = repeatingSong(), other = repeatingSong();
        const QString id = idText(song.id);
        LiveState live;
        QVERIFY(!LiveDocument::editsReachLive(live, id));
        QVERIFY(!LiveDocument::editsReachLive(live, {}));

        QVERIFY(live.show(liveSong(song, {}, templateSet({}), {})));
        QVERIFY(!LiveDocument::editsReachLive(live, id));

        const QUuid service = QUuid::createUuid();
        const LiveItem item = serviceItem(song);
        QVERIFY(live.goToServiceItem(service, {item, serviceItem(other)}, {}, 0, 0));
        QVERIFY(LiveDocument::editsReachLive(live, id));
        QVERIFY(!LiveDocument::editsReachLive(live, idText(other.id)));   // next in the service, not live
        live.clearText();
        QVERIFY(LiveDocument::editsReachLive(live, id));   // un-clearing shows the edit

        // The item is held back because the stored song has no slides. An edit that adds one goes on screen.
        Song empty = song;
        empty.groups.clear();
        live.setService(service, {serviceItem(empty, item.id()), serviceItem(other)});
        QVERIFY(!live.heldBack().isEmpty());
        QVERIFY(LiveDocument::editsReachLive(live, id));

        // The item was removed from the service, so nothing renders it again.
        live.setService(service, {serviceItem(other)});
        QVERIFY(!LiveDocument::editsReachLive(live, id));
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

    // Both plays of the Chorus have the same keys. Only the live one is marked, as in Show.
    void aRepeatedGroupMarksThePlayThatIsLive()
    {
        const Song song = repeatingSong();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlides(listed(song));
        QVERIFY(live.show(serviceItem(song), 2));
        QCOMPARE(document.row(), 2);
        QVERIFY(live.goToSlide(5));
        QCOMPARE(document.row(), 5);
    }

    // The service can play the song in a different order than Edit lists it.
    void aServicesOwnOrderFindsTheSlideInEditsOrder()
    {
        Song song = repeatingSong();
        const QVariantList inEdit = listed(song);
        song.arrangements[0].sequence = {song.groups[2].id, song.groups[1].id, song.groups[1].id, song.groups[1].id};
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlides(inEdit);
        QVERIFY(live.show(serviceItem(song), 0));
        QCOMPARE(document.row(), 3);   // Verse 2
        QVERIFY(live.goToSlide(5));    // the third Chorus, where Edit lists two
        QCOMPARE(document.row(), 4);
        document.setSlides(inEdit.first(1));   // an arrangement in Edit without the Chorus
        QCOMPARE(document.row(), -1);
        QVERIFY(document.live());
    }

    // Edit lists a disabled slide, but it never goes live, so row numbers and live slide numbers can differ.
    void aDisabledSlideBeforeItDoesNotMoveTheMark()
    {
        Song song = repeatingSong();
        song.groups[1].slideOverrides = {QJsonObject{{"enabled", false}}, {}};
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlides(listed(song));
        QVERIFY(live.show(serviceItem(song), 1));
        QCOMPARE(live.currentText(), QStringLiteral("Louder"));
        QCOMPARE(document.row(), 2);
    }

    // Edits to a song while it is live, in a group of slides "A", "B" and so on. A song live from the
    // library stays as it went live (#44), so a slide is marked only if its text is what the audience sees.
    // A service's live copy takes the edit, and the mark stays on the slide that the copy then shows.
    void anEditMarksOnlyTheTextTheAudienceSees_data()
    {
        QTest::addColumn<QStringList>("before");
        QTest::addColumn<int>("live");
        QTest::addColumn<QStringList>("after");
        QTest::addColumn<int>("fromLibrary");
        QTest::addColumn<int>("fromService");

        QTest::newRow("nothing near it") << QStringList{"A", "B"} << 0 << QStringList{"A", "B2"} << 0 << 0;
        QTest::newRow("a slide before it is split") << QStringList{"A", "B"} << 1 << QStringList{"A1", "A2", "B"} << -1 << 1;
        QTest::newRow("a slide before it is removed") << QStringList{"A", "B", "C"} << 1 << QStringList{"B", "C"} << -1 << 1;
        QTest::newRow("it moves") << QStringList{"A", "B"} << 1 << QStringList{"B", "A"} << -1 << 1;
        QTest::newRow("its own text") << QStringList{"A", "B"} << 1 << QStringList{"A", "B2"} << -1 << 1;
        QTest::newRow("it's the last and is removed") << QStringList{"A", "B"} << 1 << QStringList{"A"} << -1 << 0;
        QTest::newRow("text on two slides, the first removed")
            << QStringList{"B", "B", "C"} << 1 << QStringList{"B", "C"} << -1 << 1;
        // Both slides have the text that the audience sees, so either one can be marked.
        QTest::newRow("text on two slides, one added before")
            << QStringList{"B", "B"} << 1 << QStringList{"A", "B", "B"} << 1 << 1;
    }
    void anEditMarksOnlyTheTextTheAudienceSees()
    {
        QFETCH(QStringList, before);
        QFETCH(int, live);
        QFETCH(QStringList, after);
        QFETCH(int, fromLibrary);
        QFETCH(int, fromService);
        Song song;
        song.id = QUuid::createUuid();
        song.groups = {Group{QUuid::createUuid(), "Verse 1", {}, before}};
        Song edited = song;
        edited.groups[0].slides = after;

        LiveState library;
        LiveDocument document(&library);
        document.setDocumentId(idText(song.id));
        document.setSlides(listed(song));
        QVERIFY(library.show(liveSong(song, {}, templateSet({}), {}), live));
        QCOMPARE(document.row(), live);
        document.setSlides(listed(edited));
        QCOMPARE(document.row(), fromLibrary);
        QVERIFY(document.live());   // the bar stays

        LiveState service;
        LiveDocument inService(&service);
        inService.setDocumentId(idText(song.id));
        inService.setSlides(listed(song));
        const LiveItem item = serviceItem(song);
        QVERIFY(service.show(item, live));
        QCOMPARE(inService.row(), live);
        inService.setSlides(listed(edited));
        QVERIFY(service.update(serviceItem(edited, item.id())));
        QCOMPARE(inService.row(), fromService);
        QCOMPARE(inService.slides().at(inService.row()).toMap().value("text").toString(), service.currentText());
    }

    // PassageEditor identifies a reading by its service item, and each slide by its group's id alone.
    void anItemIsFoundByItsIdAndItsGroups()
    {
        const LiveItem item = textItem();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(item.id()));
        document.setSlides({QVariantMap{{"key", idText(QUuid::createUuid())}, {"text", "Hello"}},
                            QVariantMap{{"key", idText(item.slides[0].slide.groupId)}, {"text", "Hello"}}});
        QVERIFY(live.show(item));
        QVERIFY(document.live());
        QCOMPARE(document.row(), 1);
    }

    // A clear or a cover changes LiveMark's word, not which slide is live. LiveDocument causes no redraw for it.
    void itReportsOnlyAChange()
    {
        const Song song = repeatingSong();
        LiveState live;
        LiveDocument document(&live);
        document.setDocumentId(idText(song.id));
        document.setSlides(listed(song));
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
