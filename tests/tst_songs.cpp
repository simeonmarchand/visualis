#include "library/library.h"
#include "song/song.h"
#include "song/songlimits.h"
#include "song/songstore.h"

#include <QElapsedTimer>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include "otherprogram.h"

using namespace visualis;

namespace {

Group group(const QString &label, const QStringList &slides, const QString &color = {})
{
    return Group{QUuid::createUuid(), label, color, slides};
}

// A song shaped like the church's library: colored groups, multi-line slides, a blank
// instrumental group, and two arrangements that repeat groups.
Song sampleSong()
{
    Song s;
    s.title = QStringLiteral("I Thank God");
    s.credits = {"7169680", "Aaron Moses, Chuck Butler", "Bethel Worship Publishing"};
    s.credits.artist = "Maverick City Music";   // #403
    s.credits.album = "Maverick City Vol. 3";
    s.credits.publisher = "Maverick City Publishing";
    s.credits.year = "2020";
    s.artwork = QUuid::createUuid();
    s.pcoSongId = "31176997";
    s.groups = {
        group("Intro", {""}, "#b3a624"),
        group("Verse 1", {"Wandering into the night\nWanting a place to hide", "This weary soul\nThis bag of bones"}, "#0078cc"),
        group("Chorus", {"You picked me up turned me around\nPlaced my feet on solid ground"}, "#cc004f"),
        group("Puente", {"¡Él me levantó!"}),   // non-ASCII, no color
    };
    const auto &g = s.groups;
    s.arrangements = {
        Arrangement{QUuid::createUuid(), "Maverick City", {g[0].id, g[1].id, g[2].id, g[2].id}, "36584590"},
        Arrangement{QUuid::createUuid(), "Short", {g[1].id, g[2].id}, {}},
    };
    s.defaultArrangement = s.arrangements[1].id;
    s.defaultBackground = BackgroundRef::media(QUuid::createUuid());          // #99
    s.groups[2].defaultBackground = BackgroundRef::solid("#336699");   // a solid color (#399)
    return s;
}

int count(Library &lib, const QString &sql)
{
    QSqlQuery q(lib.database());
    return q.exec(sql) && q.next() ? q.value(0).toInt() : -1;
}

} // namespace

// Fails with the store's own message, so a failed save says why.
#define SAVE_OK(store, song)                                    \
    do {                                                        \
        const SongStore::Result r_ = (store).save(song);        \
        QVERIFY2(r_.ok, qPrintable(r_.error));                  \
    } while (false)

class SongsTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    std::unique_ptr<Library> m_lib;

private slots:
    void init()
    {
        QVERIFY(m_tmp.isValid());
        m_lib = Library::open(m_tmp.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces))).library;
        QVERIFY(m_lib);
    }
    void cleanup() { m_lib.reset(); }

    void roundTripsAWholeSong()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        QVERIFY(!s.id.isNull());
        QVERIFY(s.created.isValid());
        QCOMPARE(s.updated, s.created);

        const std::optional<Song> loaded = store.load(s.id);
        QVERIFY(loaded);
        QCOMPARE(*loaded, s);   // every field, including slide text, colors, and step order
    }

    // #77: imports save many songs per transaction, one disk sync per batch.
    void aBatchCommitsItsSavesTogether()
    {
        SongStore store(*m_lib);
        {
            SongStore::Batch batch(store);
            for (const char *title : {"One", "Two", "Three"}) {
                Song s = sampleSong();
                s.title = title;
                SAVE_OK(store, s);
            }
            QVERIFY(batch.commit().ok);
        }
        QCOMPARE(store.list().size(), 3);

        {
            SongStore::Batch batch(store);
            Song s = sampleSong();
            s.title = "Never committed";
            SAVE_OK(store, s);
        }   // destroyed uncommitted: rolled back
        QCOMPARE(store.list().size(), 3);
    }

    // #124: save() checks what's stored under its own savepoint, and a refusal there closes it.
    void aRefusedSaveLeavesNoTransactionOpen()
    {
        SongStore store(*m_lib);
        Song first = sampleSong();
        SAVE_OK(store, first);
        Song thief = first;   // another song with first's groups
        thief.id = QUuid::createUuid();
        QVERIFY(store.save(thief).error.contains("belongs to another song"));
        Song big = sampleSong();
        big.groups[0].slideOverrides = {{{"later", QString(songlimits::kSlideOverrideBytes, 'x')}}};
        QVERIFY(store.save(big).error.contains("too much style"));
        Song after = sampleSong();
        const SongStore::Result r = store.saveAlone(after, Library::Transaction::Lock::Wait);
        QVERIFY2(r.ok, qPrintable(r.error));   // a transaction left open would refuse this one
    }

    void aSongThatFailsInABatchDoesNotLoseTheOthers()
    {
        QSqlQuery trigger(m_lib->database());
        QVERIFY(trigger.exec("CREATE TEMP TRIGGER refuse BEFORE INSERT ON song_group "
                             "WHEN NEW.label = 'Refused' BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        SongStore store(*m_lib);
        SongStore::Batch batch(store);
        Song before = sampleSong();
        before.title = "Before";
        SAVE_OK(store, before);
        Song bad = sampleSong();
        bad.title = "Bad";
        bad.groups[0].label = "Refused";   // fails after the song row is written
        const Song unchanged = bad;
        const SongStore::Result r = store.save(bad);
        QVERIFY(!r.ok);
        QVERIFY(r.error.contains("refused"));
        QCOMPARE(bad, unchanged);
        Song after = sampleSong();
        after.title = "After";
        SAVE_OK(store, after);
        QVERIFY(batch.commit().ok);

        QStringList titles;
        for (const SongSummary &s : store.list())
            titles << s.title;
        QCOMPARE(titles, (QStringList{"After", "Before"}));   // none of Bad, not even its song row
    }

    // #83: no caller can make the GUI thread save an unbounded song, so save() refuses one
    // over the limits before it gives out ids or writes anything.
    void aSongOverTheLimitsIsRefused()
    {
        SongStore store(*m_lib);
        Song huge = sampleSong();
        huge.groups.clear();
        for (int i = 0; i <= songlimits::kGroups; ++i)
            huge.groups << group(QStringLiteral("Verse %1").arg(i + 1), {"line"});
        for (Arrangement &a : huge.arrangements)
            a.sequence = {huge.groups[0].id};
        const Song unchanged = huge;
        const SongStore::Result r = store.save(huge);
        QVERIFY(!r.ok);
        QCOMPARE(r.error, QStringLiteral("too many groups: 501; the limit is 500"));
        QCOMPARE(huge, unchanged);   // no ids or timestamps given
        QVERIFY(store.list().isEmpty());
        QCOMPARE(count(*m_lib, "SELECT count(*) FROM song_group"), 0);
    }

    // A song exactly at every limit at once still saves: the limits refuse only what's past them.
    void aSongAtEveryLimitSaves()
    {
        using namespace songlimits;
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("At the Limits");
        int slides = 0;
        for (int i = 0; i < kGroups; ++i) {
            // The first group is full; the rest share what's left of kSlides.
            const int n = i == 0 ? kSlidesPerGroup : (kSlides - kSlidesPerGroup) / (kGroups - 1)
                                                         + (i <= (kSlides - kSlidesPerGroup) % (kGroups - 1) ? 1 : 0);
            s.groups << group(QStringLiteral("Verse %1").arg(i + 1), QStringList(n, QStringLiteral("line")));
            slides += n;
        }
        QCOMPARE(slides, kSlides);
        s.groups[1].slides[0] = QString(kCharactersPerSlide, QChar('a'));
        for (int i = 0; i < kArrangements; ++i)
            s.arrangements << Arrangement{QUuid::createUuid(), QStringLiteral("Arrangement %1").arg(i + 1),
                                          {s.groups[i].id}, {}};
        s.arrangements[0].sequence = QList<QUuid>(kSteps, s.groups[0].id);
        QVERIFY(songLimitError(s).isEmpty());
        SAVE_OK(store, s);
        QCOMPARE(*store.load(s.id), s);
    }

    // #103: re-linking a song to Planning Center touches only the link and the credits.
    void updatePcoLinkChangesOnlyTheLinkAndCredits()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        Song relinked = s;
        relinked.pcoSongId = "999";
        relinked.credits.ccliNumber = "111";
        relinked.credits.authors = "New Author";
        relinked.credits.copyright = "New Copyright";
        relinked.credits.artist = "Not Saved";   // Planning Center has no artist (#403)
        relinked.title = "Not Saved";   // everything else is left as stored
        relinked.groups[1].slides = {"not saved"};
        relinked.arrangements.clear();
        QVERIFY(store.updatePcoLink(relinked).ok);

        Song expected = s;
        expected.pcoSongId = "999";
        expected.credits.ccliNumber = "111";
        expected.credits.authors = "New Author";
        expected.credits.copyright = "New Copyright";
        QCOMPARE(*store.load(s.id), expected);   // updated_at too
    }

    void updatePcoLinkRollsBackWithTheCallersTransaction()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        Song relinked = s;
        relinked.pcoSongId = "999";
        {
            SongStore::Batch caller(store);
            QVERIFY(store.updatePcoLink(relinked).ok);
            QCOMPARE(store.load(s.id)->pcoSongId, QStringLiteral("999"));   // visible inside it
        }   // rolled back
        QCOMPARE(store.load(s.id)->pcoSongId, s.pcoSongId);

        SongStore::Batch caller(store);
        QVERIFY(store.updatePcoLink(relinked).ok);
        QVERIFY(caller.commit().ok);
        QCOMPARE(store.load(s.id)->pcoSongId, QStringLiteral("999"));
    }

    void updatePcoLinkRefusesAnUnknownSong()
    {
        SongStore store(*m_lib);
        Song kept = sampleSong();
        SAVE_OK(store, kept);
        Song missing = sampleSong();
        missing.id = QUuid::createUuid();
        missing.title = "Gone";
        SongStore::Batch caller(store);
        const SongStore::Result r = store.updatePcoLink(missing);
        QVERIFY(!r.ok);
        QCOMPARE(r.error, QStringLiteral("\"Gone\" isn't in the library."));
        QVERIFY(!store.updatePcoLink(Song{}).ok);   // no id at all
        // The caller's transaction carries on.
        Song other = sampleSong();
        other.title = "After";
        SAVE_OK(store, other);
        QVERIFY(caller.commit().ok);
        QCOMPARE(store.list().size(), 2);
    }

    // #95: the song editor saves a slide's style from the GUI thread while the service runs.
    void saveSlideOverridesWritesOnlyTheOverrides()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        const QDateTime before = s.updated;
        Song edited = s;
        edited.title = "Not saved by this";
        edited.groups[1].fitSlideOverrides();
        edited.groups[1].slideOverrides[1] = {{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}};
        QTest::qWait(2);
        const SongStore::Result r = store.saveSlideOverrides(edited);
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(edited.updated > before);

        const Song loaded = *store.load(s.id);
        QCOMPARE(loaded.title, s.title);
        QCOMPARE(loaded.groups[1].slideOverrides, edited.groups[1].slideOverrides);
        QCOMPARE(loaded.updated, edited.updated);
    }

    void saveSlideOverridesIsBusyAtOnceWhileAnotherProgramWrites()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        s.groups[0].slideOverrides = {{{"regions", QJsonObject{{"main", QJsonObject{{"weight", 700}}}}}}};
        OtherProgram other(m_lib->folder());
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        const SongStore::Result r = store.saveSlideOverrides(s);
        QVERIFY(!r.ok && r.busy);
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QVERIFY(other.releaseLock());
        QVERIFY(store.saveSlideOverrides(s).ok);
    }

    // #133: saveAlone with NowOrBusy never waits on another program's write lock.
    void saveAloneIsBusyAtOnceWhileAnotherProgramWrites()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        {
            OtherProgram other(m_lib->folder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            const SongStore::Result r = store.saveAlone(s, Library::Transaction::Lock::NowOrBusy);
            QVERIFY(!r.ok && r.busy);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(s.id.isNull());
            QVERIFY(store.list().isEmpty());
            QVERIFY(other.releaseLock());
        }
        QVERIFY(store.saveAlone(s, Library::Transaction::Lock::NowOrBusy).ok);
        QCOMPARE(store.list().size(), 1);
    }

    void saveSlideOverridesRefusesWhatSaveWould()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        Song gone = s;
        gone.id = QUuid::createUuid();
        QVERIFY(!store.saveSlideOverrides(gone).ok);    // not in the library
        Song regrouped = s;
        regrouped.groups << Group{QUuid::createUuid(), "Tag", {}, {"new"}};
        QVERIFY(!store.saveSlideOverrides(regrouped).ok);   // a group the library doesn't have
        Song stale = s;   // the slides changed in the library since this copy was loaded
        Song moved = s;
        moved.groups[1].slides.swapItemsAt(0, 1);
        SAVE_OK(store, moved);
        stale.groups[1].slideOverrides = {{{"regions", QJsonObject{{"main", QJsonObject{{"weight", 700}}}}}}, {}};
        QVERIFY(store.saveSlideOverrides(stale).error.contains("changed in the library"));
        s = moved;
        Song big = s;
        big.groups[0].slideOverrides = {{{"later", QString(songlimits::kSlideOverrideBytes, 'x')}}};
        const SongStore::Result r = store.saveSlideOverrides(big);
        QVERIFY(!r.ok && r.error.contains("too much style"));
        QCOMPARE(*store.load(s.id), s);
    }

    // Show can change the slides of a whole service at once (#567), so every song is saved or none is.
    void savingSeveralSongsOverridesIsAllOrNothing()
    {
        SongStore store(*m_lib);
        QList<Song> songs;
        for (const char *title : {"One", "Two", "Three"}) {
            Song s = sampleSong();
            s.title = title;
            SAVE_OK(store, s);
            songs << s;
        }
        const QList<Song> before = songs;
        const auto stored = [&] {
            QList<Song> now;
            for (const Song &s : before)
                now << *store.load(s.id);
            return now;
        };
        for (Song &s : songs) {
            s.groups[0].fitSlideOverrides();
            s.groups[0].slideOverrides[0] = {{"enabled", false}};
        }

        // The second song's slides changed in the library.
        QList<Song> stale = songs;
        stale[1].groups[0].slides[0] = "Not what's stored";
        const SongStore::Result refused = store.saveSlideOverrides(stale);
        QVERIFY(!refused.ok && !refused.busy);
        QVERIFY2(refused.error.contains("\"Two\" changed in the library"), qPrintable(refused.error));
        QCOMPARE(stored(), before);

        // The third song is over a limit. The error names it.
        QList<Song> big = songs;
        big[2].groups[0].slideOverrides[0] = {{"later", QString(songlimits::kSlideOverrideBytes, 'x')}};
        const SongStore::Result tooBig = store.saveSlideOverrides(big);
        QVERIFY(!tooBig.ok);
        QVERIFY2(tooBig.error.contains("Three") && tooBig.error.contains("too much style"), qPrintable(tooBig.error));
        QCOMPARE(stored(), before);

        {
            OtherProgram other(m_lib->folder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(store.saveSlideOverrides(songs).busy);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        }
        QCOMPARE(stored(), before);

        const SongStore::Result r = store.saveSlideOverrides(songs);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(stored(), songs);
        QCOMPARE(songs[2].groups[0].slideOverrides[0], (QJsonObject{{"enabled", false}}));
    }

    void savingGivesIdsToNewParts()
    {
        SongStore store(*m_lib);
        Song s;
        s.title = "New Song";
        s.groups = {Group{{}, "Verse", {}, {"line"}}};
        s.arrangements = {Arrangement{{}, "Default", {}, {}}};
        SAVE_OK(store, s);
        QVERIFY(!s.groups[0].id.isNull());
        QVERIFY(!s.arrangements[0].id.isNull());
    }

    void updatingKeepsCreatedAndAdvancesUpdated()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        const QDateTime created = s.created;
        QTest::qWait(5);
        s.title = "I Thank God (Live)";
        SAVE_OK(store, s);
        QCOMPARE(s.created, created);
        QVERIFY(s.updated > created);
        QCOMPARE(store.load(s.id)->title, QStringLiteral("I Thank God (Live)"));
    }

    void editingAGroupChangesEveryPlaceItIsUsed()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        s.group(s.groups[2].id)->slides = {"New chorus words"};
        SAVE_OK(store, s);

        const Song loaded = *store.load(s.id);
        const QList<QUuid> order = loaded.playOrder(loaded.arrangements[0].id);
        QCOMPARE(order.count(loaded.groups[2].id), 2);   // the chorus appears twice...
        QCOMPARE(loaded.group(order[2])->slides, QStringList{"New chorus words"});   // ...as one group
        QCOMPARE(loaded.group(order[3])->slides, QStringList{"New chorus words"});
    }

    void removingAGroupRemovesItFromArrangements()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        const QUuid chorus = s.groups[2].id;

        s.removeGroup(chorus);
        QCOMPARE(s.arrangements[0].sequence.size(), 2);   // Intro, Verse 1
        SAVE_OK(store, s);

        const Song loaded = *store.load(s.id);
        QCOMPARE(loaded.groups.size(), 3);
        QVERIFY(!loaded.arrangements[0].sequence.contains(chorus));
        QVERIFY(!loaded.arrangements[1].sequence.contains(chorus));
        QCOMPARE(count(*m_lib, "SELECT count(*) FROM arrangement_step WHERE group_id NOT IN (SELECT id FROM song_group)"), 0);
    }

    void deletingAGroupInTheDatabaseCascades()
    {
        // Even if a group row is deleted directly, foreign keys keep arrangements consistent.
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        QSqlQuery q(m_lib->database());
        q.prepare("DELETE FROM song_group WHERE id = ?");
        q.addBindValue(s.groups[2].id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());
        QCOMPARE(store.load(s.id)->arrangements[0].sequence.size(), 2);
    }

    void removingASongDoesNotWaitForALockHeldElsewhere()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        OtherProgram other(m_lib->folder());
        QVERIFY(other.holdWriteLock());
        QElapsedTimer took;
        took.start();
        QVERIFY(store.remove(s.id).busy);
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QVERIFY(other.releaseLock());
        QVERIFY(store.load(s.id));
        QVERIFY(store.remove(s.id).ok);
    }

    void removingASongRemovesEverythingItOwns()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        Song other = sampleSong();
        SAVE_OK(store, s);
        SAVE_OK(store, other);
        QVERIFY(store.remove(s.id).ok);
        QVERIFY(!store.load(s.id));
        const SongStore::Result again = store.remove(s.id);
        QVERIFY(!again.ok && !again.busy);
        QCOMPARE(count(*m_lib, "SELECT count(*) FROM song_group"), other.groups.size());
        QCOMPARE(count(*m_lib, "SELECT count(*) FROM arrangement"), other.arrangements.size());
        QCOMPARE(count(*m_lib, "SELECT count(*) FROM arrangement_step"), 6);
    }

    void removingTheDefaultArrangementClearsIt()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        SAVE_OK(store, s);
        s.arrangements.removeLast();   // the default
        s.defaultArrangement = QUuid();
        SAVE_OK(store, s);
        QVERIFY(store.load(s.id)->defaultArrangement.isNull());
    }

    void rejectsArrangementsThatUseOtherGroups()
    {
        SongStore store(*m_lib);
        Song s = sampleSong();
        s.arrangements[0].sequence << QUuid::createUuid();   // not one of this song's groups
        const SongStore::Result r = store.save(s);
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("Maverick City"), qPrintable(r.error));
        QVERIFY(s.id.isNull());   // the caller's song is untouched by a failed save
        QCOMPARE(store.list().size(), 0);
    }

    void rejectsGroupsThatBelongToAnotherSong()
    {
        SongStore store(*m_lib);
        Song a = sampleSong();
        SAVE_OK(store, a);
        Song b = sampleSong();
        b.groups[0].id = a.groups[0].id;   // copy-paste gone wrong
        b.arrangements = {};
        b.defaultArrangement = QUuid();
        QVERIFY(!store.save(b).ok);
        QCOMPARE(store.load(a.id)->groups.size(), 4);   // song A is unharmed
    }

    void rejectsInvalidSongs()
    {
        SongStore store(*m_lib);
        Song untitled = sampleSong();
        untitled.title = "   ";
        QVERIFY(!store.save(untitled).ok);

        Song badDefault = sampleSong();
        badDefault.defaultArrangement = QUuid::createUuid();
        QVERIFY(!store.save(badDefault).ok);

        Song duplicateGroup = sampleSong();
        duplicateGroup.groups << duplicateGroup.groups[0];
        QVERIFY(!store.save(duplicateGroup).ok);
    }

    void listsSongsByTitleIgnoringCase()
    {
        SongStore store(*m_lib);
        for (const char *t : {"way maker", "Amazing Grace", "Build My Life", "ancient words"}) {
            Song s;
            s.title = t;
            SAVE_OK(store, s);
        }
        QStringList titles;
        for (const SongSummary &s : store.list())
            titles << s.title;
        QCOMPARE(titles, (QStringList{"Amazing Grace", "ancient words", "Build My Life", "way maker"}));
    }

    // For #266, a group still in its kind's pre-#266 default color moves to the new palette.
    void remapMovesAnOldDefaultColorToTheNewOne()
    {
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("Remap");
        s.groups = {group("Verse 1", {"a"}, "#0078cc"), group("Instrumental", {""}, "#24B34D")};
        SAVE_OK(store, s);

        const SongStore::PaletteRemap r = store.remapOldGroupColors();
        QVERIFY2(r.result.ok, qPrintable(r.result.error));
        QCOMPARE(r.changed, 2);
        const Song loaded = *store.load(s.id);
        QCOMPARE(loaded.groups[0].color, QStringLiteral("#4A90E2"));
        QCOMPARE(loaded.groups[1].color, QStringLiteral("#E2A03F"));
    }

    // Every kind's old default, against the frozen table; the new colors are tst_lyricspaste's.
    void remapCoversEveryKind_data()
    {
        QTest::addColumn<QString>("label");
        QTest::addColumn<QString>("oldColor");
        QTest::addColumn<QString>("newColor");
        QTest::newRow("verse") << "Verse 2" << "#0078cc" << "#4A90E2";
        QTest::newRow("prechorus") << "Pre-Chorus" << "#cc298c" << "#27AE60";
        QTest::newRow("chorus") << "Chorus" << "#cc004f" << "#E05263";
        QTest::newRow("postchorus") << "Post-Chorus" << "#cc5c29" << "#E05263";
        QTest::newRow("bridge") << "Bridge" << "#7500cc" << "#9B51E0";
        QTest::newRow("refrain") << "Refrain" << "#cc298c" << "#27AE60";
        QTest::newRow("tag") << "Tag" << "#cc7a00" << "#27AE60";
        QTest::newRow("vamp") << "Vamp" << "#cc7a00" << "#27AE60";
        QTest::newRow("intro") << "Intro" << "#b3a624" << "#E2A03F";
        QTest::newRow("outro") << "Outro" << "#998f1f" << "#E2A03F";
        QTest::newRow("ending") << "Ending" << "#998f1f" << "#E2A03F";
        QTest::newRow("interlude") << "Interlude" << "#24b34d" << "#E2A03F";
        QTest::newRow("instrumental") << "Instrumental" << "#24b34d" << "#E2A03F";
        QTest::newRow("turnaround") << "Turnaround" << "#24b34d" << "#E2A03F";
        QTest::newRow("breakdown") << "Breakdown" << "#24b34d" << "#E2A03F";
        QTest::newRow("upper case") << "Verse" << "#0078CC" << "#4A90E2";
    }
    void remapCoversEveryKind()
    {
        QFETCH(QString, label);
        QFETCH(QString, oldColor);
        QFETCH(QString, newColor);
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("Remap");
        s.groups = {group(label, {"a"}, oldColor)};
        SAVE_OK(store, s);
        QCOMPARE(store.remapOldGroupColors().changed, 1);
        QCOMPARE(store.load(s.id)->groups[0].color, newColor);
    }

    void remapLeavesHandPickedColorsAndUnknownLabels()
    {
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("Remap");
        s.groups = {group("Chorus", {"a"}, "#123456"),        // picked by hand
                    group("Verse", {"b"}, "#cc004f"),         // the old chorus color, on a verse
                    group("Spoken Word", {"c"}, "#0078cc"),   // not a known kind
                    group("Blank", {""})};                    // a known kind with no default
        SAVE_OK(store, s);

        const SongStore::PaletteRemap r = store.remapOldGroupColors();
        QVERIFY2(r.result.ok, qPrintable(r.result.error));
        QCOMPARE(r.changed, 0);
        QVERIFY(r.ran);   // a first run that changes nothing still counts as having run
        QCOMPARE(*store.load(s.id), s);
    }

    // The remap runs once. A color set back to an old default afterwards counts as hand-picked.
    void remapRunsOnlyOnce()
    {
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("Remap");
        s.groups = {group("Bridge", {"a"}, "#7500cc")};
        SAVE_OK(store, s);
        QCOMPARE(store.remapOldGroupColors().changed, 1);

        s = *store.load(s.id);
        s.groups[0].color = QStringLiteral("#7500cc");
        SAVE_OK(store, s);
        const SongStore::PaletteRemap again = store.remapOldGroupColors();
        QVERIFY2(again.result.ok, qPrintable(again.result.error));
        QCOMPARE(again.changed, 0);
        QVERIFY(!again.ran);
        QCOMPARE(store.load(s.id)->groups[0].color, QStringLiteral("#7500cc"));
    }

    void remapIsBusyAtOnceAndRunsLater()
    {
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("Remap");
        s.groups = {group("Tag", {"a"}, "#cc7a00")};
        SAVE_OK(store, s);
        {
            OtherProgram other(m_lib->folder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            const SongStore::PaletteRemap r = store.remapOldGroupColors();
            QVERIFY(!r.result.ok && r.result.busy);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(other.releaseLock());
        }
        QCOMPARE(store.load(s.id)->groups[0].color, QStringLiteral("#cc7a00"));
        QCOMPARE(store.remapOldGroupColors().changed, 1);
        QCOMPARE(store.load(s.id)->groups[0].color, QStringLiteral("#27AE60"));
    }

    // A failure partway through leaves every color unchanged, and the next run tries the remap again.
    void aFailedRemapChangesNothing()
    {
        SongStore store(*m_lib);
        Song s;
        s.title = QStringLiteral("Remap");
        s.groups = {group("Verse 1", {"a"}, "#0078cc"), group("Verse 2", {"b"}, "#0078cc")};
        SAVE_OK(store, s);
        QSqlQuery trigger(m_lib->database());
        QVERIFY(trigger.exec(QStringLiteral("CREATE TEMP TRIGGER refuse BEFORE UPDATE ON song_group "
                                            "WHEN OLD.label = 'Verse 2' BEGIN SELECT RAISE(ABORT, 'refused'); END")));

        const SongStore::PaletteRemap r = store.remapOldGroupColors();
        QVERIFY(!r.result.ok && !r.result.busy);
        QVERIFY2(r.result.error.contains("left as they were"), qPrintable(r.result.error));
        QCOMPARE(*store.load(s.id), s);

        QVERIFY(trigger.exec("DROP TRIGGER refuse"));
        QCOMPARE(store.remapOldGroupColors().changed, 2);
    }

    void songsSurviveReopeningTheLibrary()
    {
        const QString folder = m_lib->folder();
        Song s = sampleSong();
        SAVE_OK(SongStore(*m_lib), s);
        m_lib.reset();
        m_lib = Library::open(folder).library;
        QVERIFY(m_lib);
        QCOMPARE(*SongStore(*m_lib).load(s.id), s);
    }

    // #403: a song saved before artist, album, publisher, year and artwork existed loads with
    // those fields empty.
    void aVersion10LibraryGainsTheSongDetails()
    {
        const QString folder = m_tmp.filePath("v10");
        const QUuid id = QUuid::createUuid();
        {
            auto v10 = Library::open(folder, std::vector<Migration>(Library::migrations().begin(), Library::migrations().begin() + 10));
            QVERIFY2(v10.library, qPrintable(v10.message));
            QCOMPARE(v10.library->schemaVersion(), 10);
            QSqlQuery q(v10.library->database());
            QVERIFY(q.exec(QStringLiteral("INSERT INTO song (id, title, authors, created_at, updated_at) "
                                          "VALUES ('%1', 'Before', 'John Newton', '', '')")
                               .arg(id.toString(QUuid::WithoutBraces))));
        }
        auto now = Library::open(folder);
        QVERIFY2(now.library, qPrintable(now.message));
        SongStore store(*now.library);
        std::optional<Song> s = store.load(id);
        QVERIFY(s);
        QCOMPARE(s->credits.authors, QStringLiteral("John Newton"));
        QCOMPARE(s->credits.artist, QString());
        QCOMPARE(s->credits.year, QString());
        QVERIFY(s->artwork.isNull());
        s->credits.album = "Hymns";
        SAVE_OK(store, *s);
        QCOMPARE(store.load(id)->credits.album, QStringLiteral("Hymns"));
    }

    void playOrder()
    {
        Song s = sampleSong();
        const auto &g = s.groups;
        // Explicit arrangement, then the default, then the first, then groups in order.
        QCOMPARE(s.playOrder(s.arrangements[0].id), (QList<QUuid>{g[0].id, g[1].id, g[2].id, g[2].id}));
        QCOMPARE(s.playOrder(), (QList<QUuid>{g[1].id, g[2].id}));
        s.defaultArrangement = QUuid();
        QCOMPARE(s.playOrder(), s.arrangements[0].sequence);
        QCOMPARE(s.playOrder(QUuid::createUuid()), s.arrangements[0].sequence);   // unknown id
        s.arrangements.clear();
        QCOMPARE(s.playOrder(), (QList<QUuid>{g[0].id, g[1].id, g[2].id, g[3].id}));
    }
};

QTEST_GUILESS_MAIN(SongsTest)
#include "tst_songs.moc"
