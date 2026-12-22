#include "library/library.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/songusage.h"
#include "live/songusagereport.h"
#include "live/songusagestore.h"
#include "otherprogram.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QtTest>

using namespace visualis;

namespace {

const QDateTime kSunday(QDate(2026, 12, 20), QTime(9, 0));

ShownSong shown(const QString &title, const QUuid &service = {})
{
    // The same title is the same song in every test.
    return {.library = "/library", .service = service, .song = QUuid::createUuidV5(QUuid(), title), .title = title};
}

// A blank intro, then a verse.
Song song(const QString &title)
{
    Song s;
    s.id = QUuid::createUuidV5(QUuid(), title);
    s.title = title;
    s.credits.authors = "Isaac Watts";
    s.credits.ccliNumber = "24016";
    s.groups = {Group{QUuid::createUuid(), "Intro", "", {""}}, Group{QUuid::createUuid(), "Verse 1", "", {"Joy to the world"}}};
    return s;
}

LiveItem fromLibrary(const Song &s) { return liveSong(s, {}, templateSet({}), {}); }

LiveItem inService(const ServiceItem &item, const std::optional<Song> &s = {}, const TemplateSet &templates = templateSet({}))
{
    return liveItem(item, s, templates, {});
}

ServiceItem songItem(const Song &s)
{
    return {.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = s.title, .ref = s.id};
}

SongUsage usage(const QString &title, const QDateTime &when, const QUuid &service = {})
{
    return {QUuid::createUuid(), when, when.date(), shown(title, service)};
}

const QDate kFirst(2026, 1, 1), kLast(2026, 12, 31);

// Follows a LiveState, as the app's recorder does.
struct Audience
{
    LiveState live;
    AudienceSongs songs;
    QString library = "/library";

    Audience()
    {
        QObject::connect(&live, &LiveState::changed, &live, [this] { songs.follow(live, library); });
    }
    QStringList titles() const
    {
        QStringList result;
        for (const ShownSong &s : songs.readable(live))
            result << s.title;
        return result;
    }
};

QStringList titles(const QList<SongUsage> &used)
{
    QStringList result;
    for (const SongUsage &u : used)
        result << u.song.title;
    return result;
}

} // namespace

class TestSongUsage : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<Library> m_library;

private slots:
    void init()
    {
        static int n = 0;
        m_library = Library::open(m_dir.filePath(QString::number(++n))).library;
        QVERIFY(m_library);
    }
    void cleanup() { m_library.reset(); }

    void aSongCountsOnceItHasShownForTenSeconds()
    {
        SongUsageCounter counter;
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday)), {});
        QCOMPARE(counter.msToNext(), 10'000);
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addMSecs(9'999))), {});
        QCOMPARE(counter.msToNext(), 1);

        const QList<SongUsage> used = counter.update({shown("Joy")}, kSunday.addSecs(10));
        QCOMPARE(titles(used), {"Joy"});
        QCOMPARE(used[0].shownAt, kSunday);
        QCOMPARE(used[0].day, QDate(2026, 12, 20));
        QVERIFY(!used[0].id.isNull());

        // It's still up, and doesn't count again.
        QVERIFY(!counter.msToNext());
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(600))), {});
    }

    void theTimeAddsUpAcrossGapsButNotDuringThem()
    {
        SongUsageCounter counter;
        counter.update({shown("Joy")}, kSunday);
        counter.update({}, kSunday.addSecs(6));                 // cleared after 6 s
        QVERIFY(!counter.msToNext());
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(300))), {});
        QCOMPARE(counter.msToNext(), 4'000);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(304))), {"Joy"});
    }

    void anAccidentalClickDoesNotCount()
    {
        SongUsageCounter counter;
        counter.update({shown("Wrong song")}, kSunday);
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(3))), {});
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(60))), {"Joy"});
    }

    void eachServiceCountsOnItsOwn()
    {
        const QUuid early = QUuid::createUuid(), late = QUuid::createUuid();
        SongUsageCounter counter;
        counter.update({shown("Joy", early)}, kSunday);
        // 6 s in each service isn't 10 s in either.
        QCOMPARE(titles(counter.update({shown("Joy", late)}, kSunday.addSecs(6))), {});
        QCOMPARE(titles(counter.update({shown("Joy", early)}, kSunday.addSecs(12))), {});
        const QList<SongUsage> used = counter.update({}, kSunday.addSecs(16));
        QCOMPARE(titles(used), {"Joy"});
        QCOMPARE(used[0].song.service, early);
    }

    void twoSongsUpAtOnceBothCount()
    {
        SongUsageCounter counter;
        counter.update({shown("Lyrics"), shown("Lower third")}, kSunday);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(10))), QStringList({"Lyrics", "Lower third"}));
    }

    // Nothing here remembers that the song was recorded. The library keeps one entry per day, so
    // recording it again adds nothing, unless the operator removed the entry after a rehearsal.
    void aSongThatComesBackIsReportedAgain()
    {
        SongUsageCounter counter;
        counter.update({shown("Joy")}, kSunday);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(20))), {"Joy"});
        counter.update({shown("Joy")}, kSunday.addSecs(3600));
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(3609))), {});
        counter.update({shown("Joy")}, kSunday.addSecs(3700));
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(3701))), {"Joy"});
    }

    void aShowingPastMidnightBelongsToTheDayItBegan()
    {
        const QDateTime lateNight(QDate(2026, 12, 24), QTime(23, 59, 55));
        SongUsageCounter counter;
        counter.update({shown("Silent Night")}, lateNight);
        const QList<SongUsage> used = counter.update({shown("Silent Night")}, lateNight.addSecs(10));
        QCOMPARE(used.size(), 1);
        QCOMPARE(used[0].day, QDate(2026, 12, 24));
        QCOMPARE(titles(counter.update({}, lateNight.addSecs(600))), {});
    }

    void timeFromYesterdayDoesNotAddUpWithToday()
    {
        const QDateTime lateNight(QDate(2026, 12, 24), QTime(23, 59, 50));
        SongUsageCounter counter;
        counter.update({shown("Silent Night")}, lateNight);
        counter.update({}, lateNight.addSecs(6));
        counter.update({shown("Silent Night")}, lateNight.addSecs(60));
        QCOMPARE(titles(counter.update({}, lateNight.addSecs(66))), {});
    }

    void aSongIsReadableWhileItsLyricsAreUp()
    {
        Audience a;
        QCOMPARE(a.titles(), {});
        a.live.show(fromLibrary(song("Joy")), 0);
        QCOMPARE(a.titles(), {});   // the blank intro
        a.live.next();
        QCOMPARE(a.titles(), {"Joy"});
        const ShownSong s = a.songs.readable(a.live).first();
        QCOMPARE(s.song, song("Joy").id);
        QCOMPARE(s.authors, QString("Isaac Watts"));
        QCOMPARE(s.ccliNumber, QString("24016"));
        QCOMPARE(s.library, QString("/library"));
        QVERIFY(s.service.isNull());

        a.live.clearText();
        QCOMPARE(a.titles(), {});
        a.live.goToSlide(1);
        QCOMPARE(a.titles(), {"Joy"});
        a.live.goToBlack();
        QCOMPARE(a.titles(), {});
        a.live.goToBlack();
        QCOMPARE(a.titles(), {"Joy"});
    }

    void aServiceSongNamesItsServiceAndOtherItemsAreNotSongs()
    {
        const Song joy = song("Joy");
        const QUuid service = QUuid::createUuid();
        Audience a;
        a.live.setService(service, {inService(songItem(joy), joy),
                                    inService({.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Text,
                                               .title = "Welcome", .body = "Good morning"}),
                                    // A reading expands into a Song of its own.
                                    inService({.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Scripture,
                                               .title = "Psalm 98"}, song("Psalm 98"))});
        a.live.goToItem(0, 1);
        QCOMPARE(a.titles(), {"Joy"});
        QCOMPARE(a.songs.readable(a.live).first().service, service);
        a.live.goToItem(1);
        QCOMPARE(a.live.currentText(), QString("Good morning"));
        QCOMPARE(a.titles(), {});
        a.live.goToItem(2, 1);
        QCOMPARE(a.live.currentText(), QString("Joy to the world"));
        QCOMPARE(a.titles(), {});
    }

    // A media slide carries no text, so the song's lyrics stay up over it (plan 5.2).
    void aSongStaysReadableUnderAMediaItem()
    {
        const Song joy = song("Joy");
        const QUuid service = QUuid::createUuid();
        Audience a;
        a.live.setService(service, {inService(songItem(joy), joy),
                                    inService({.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Media,
                                               .title = "Clouds", .ref = QUuid::createUuid()})});
        a.live.goToItem(0, 1);
        a.live.goToItem(1);
        QCOMPARE(a.titles(), {"Joy"});
        a.live.clearText();
        QCOMPARE(a.titles(), {});
    }

    void aSongInALowerThirdCountsUnlessItGoesOnlyToTheLivestream_data()
    {
        QTest::addColumn<LowerThirdRoute>("route");
        QTest::addColumn<QStringList>("readable");
        QTest::newRow("both") << LowerThirdRoute::Both << QStringList{"Joy"};
        QTest::newRow("main") << LowerThirdRoute::Main << QStringList{"Joy"};
        QTest::newRow("livestream") << LowerThirdRoute::Livestream << QStringList{};
    }
    void aSongInALowerThirdCountsUnlessItGoesOnlyToTheLivestream()
    {
        QFETCH(LowerThirdRoute, route);
        QFETCH(QStringList, readable);
        Template bar = builtInLowerThirdTemplate();
        bar.id = QUuid::createUuid();
        bar.lowerThirdRoute = route;
        const Song joy = song("Joy");
        ServiceItem item = songItem(joy);
        item.overrides = QJsonObject{{"template", bar.id.toString(QUuid::WithoutBraces)}};
        Audience a;
        a.live.setService(QUuid::createUuid(), {inService(item, joy, templateSet({bar}))});
        a.live.goToItem(0, 1);
        QVERIFY(!a.live.lowerThird().regions.isEmpty());
        QCOMPARE(a.titles(), readable);
        a.live.clearLowerThird();
        QCOMPARE(a.titles(), {});
    }

    // Opening another library leaves the song up, and it still belongs to the first one.
    void aSongKeepsTheLibraryItCameFrom()
    {
        Audience a;
        a.live.show(fromLibrary(song("Joy")), 1);
        a.library = "/other";
        a.live.goToBlack();
        a.live.goToBlack();
        QCOMPARE(a.songs.readable(a.live).first().library, QString("/library"));
        a.live.show(fromLibrary(song("Noel")), 1);
        QCOMPARE(a.songs.readable(a.live).first().library, QString("/other"));
    }

    void theLibraryKeepsWhatWasShown()
    {
        SongUsage joy = usage("Joy", kSunday);
        joy.song.authors = "Isaac Watts";
        joy.song.ccliNumber = "24016";
        QVERIFY(addSongUsage(*m_library, {joy, usage("Noel", kSunday.addSecs(300))}).ok());

        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QVERIFY2(kept.error.isEmpty(), qPrintable(kept.error));
        QCOMPARE(kept.entries.size(), 2);
        const SongUsageEntry &e = kept.entries[0];
        QCOMPARE(e.usage.id, joy.id);
        QCOMPARE(e.usage.shownAt, kSunday);
        QCOMPARE(e.usage.day, kSunday.date());
        QCOMPARE(e.usage.song.song, joy.song.song);
        QCOMPARE(e.usage.song.title, QString("Joy"));
        QCOMPARE(e.usage.song.authors, QString("Isaac Watts"));
        QCOMPARE(e.usage.song.ccliNumber, QString("24016"));
        QCOMPARE(kept.entries[1].usage.song.title, QString("Noel"));
    }

    void aSongIsKeptOncePerServiceAndDay()
    {
        const QUuid early = QUuid::createUuid(), late = QUuid::createUuid();
        const auto add = [&](const SongUsage &u) { return addSongUsage(*m_library, {u}).ok(); };
        QVERIFY(add(usage("Joy", kSunday, early)));
        QVERIFY(add(usage("Joy", kSunday.addSecs(600), early)));   // again, the same day
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries.size(), 1);
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries[0].usage.shownAt, kSunday);
        QVERIFY(add(usage("Joy", kSunday.addSecs(7200), late)));
        QVERIFY(add(usage("Joy", kSunday.addDays(7), early)));
        QVERIFY(add(usage("Joy", kSunday)));   // outside a service
        QVERIFY(add(usage("Joy", kSunday)));
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries.size(), 4);
    }

    void aRangeIncludesBothItsDays()
    {
        for (int day : {0, 1, 2, 3})
            QVERIFY(addSongUsage(*m_library, {usage(QString::number(day), kSunday.addDays(day))}).ok());
        QList<SongUsage> found;
        for (const SongUsageEntry &e : songUsage(*m_library, kSunday.date().addDays(1), kSunday.date().addDays(2)).entries)
            found << e.usage;
        QCOMPARE(titles(found), QStringList({"1", "2"}));
    }

    void aRemovedEntryIsGoneAndCanBeRecordedAgain()
    {
        const SongUsage rehearsal = usage("Joy", kSunday);
        QVERIFY(addSongUsage(*m_library, {rehearsal, usage("Noel", kSunday)}).ok());
        QVERIFY(removeSongUsage(*m_library, rehearsal.id).ok());
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries.size(), 1);
        QVERIFY(addSongUsage(*m_library, {usage("Joy", kSunday.addSecs(3600))}).ok());
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries.size(), 2);
    }

    void aDeletedSongAndServiceStayInTheList()
    {
        SongStore songs(*m_library);
        Song joy = song("Joy");
        QVERIFY(songs.saveAlone(joy, Library::Transaction::Lock::NowOrBusy).ok);
        ServiceStore services(*m_library);
        Service sunday;
        sunday.title = "Sunday Morning";
        QVERIFY(services.save(sunday).ok);
        SongUsage u = usage("Joy", kSunday, sunday.id);
        u.song.song = joy.id;
        QVERIFY(addSongUsage(*m_library, {u}).ok());
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries[0].serviceTitle, QString("Sunday Morning"));

        QSqlQuery q(m_library->database());
        QVERIFY(q.exec("DELETE FROM song") && q.exec("DELETE FROM service"));
        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QCOMPARE(kept.entries.size(), 1);
        QCOMPARE(kept.entries[0].usage.song.title, QString("Joy"));
        QCOMPARE(kept.entries[0].serviceTitle, QString());
    }

    // The operator looks the number up and types it into the song. Earlier entries then have it too.
    void aMissingNumberComesFromTheSongInTheLibrary()
    {
        SongStore songs(*m_library);
        Song joy = song("Joy");
        joy.credits.ccliNumber = "24016";
        QVERIFY(songs.saveAlone(joy, Library::Transaction::Lock::NowOrBusy).ok);
        SongUsage without = usage("Joy", kSunday), with = usage("Joy", kSunday.addDays(7));
        without.song.song = with.song.song = joy.id;
        with.song.ccliNumber = "999";
        QVERIFY(addSongUsage(*m_library, {without, with}).ok());
        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QCOMPARE(kept.entries[0].usage.song.ccliNumber, QString("24016"));
        QCOMPARE(kept.entries[1].usage.song.ccliNumber, QString("999"));   // as it was
    }

    void aBusyLibraryIsReportedWithoutWaiting()
    {
        OtherProgram other(m_library->folder());
        QVERIFY(other.holdWriteLock());
        QElapsedTimer took;
        took.start();
        const SongUsageWrite add = addSongUsage(*m_library, {usage("Joy", kSunday)});
        const SongUsageWrite remove = removeSongUsage(*m_library, QUuid::createUuid());
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QVERIFY(add.busy && !add.ok());
        QVERIFY(remove.busy && !remove.ok());
    }

    void anEntrySinceATimeIsFound()
    {
        const QUuid service = QUuid::createUuid();
        QVERIFY(addSongUsage(*m_library, {usage("Joy", kSunday, service)}).ok());
        QVERIFY(songUsedSince(*m_library, shown("Joy", service), kSunday.addSecs(-60)));
        QVERIFY(!songUsedSince(*m_library, shown("Joy", service), kSunday.addSecs(60)));
        QVERIFY(!songUsedSince(*m_library, shown("Joy"), kSunday.addSecs(-60)));
        QVERIFY(!songUsedSince(*m_library, shown("Noel", service), kSunday.addSecs(-60)));
    }

    void theReportHasOneRowPerSongByTitle()
    {
        SongUsageEntry noel{usage("Noel", kSunday), {}};
        SongUsageEntry first{usage("joy", kSunday), "Early"}, second{usage("joy", kSunday.addSecs(7200)), "Late"},
            renamed{usage("joy", kSunday.addDays(7)), {}};
        first.usage.song.ccliNumber = "24016";
        renamed.usage.song.title = "Joy to the World";
        renamed.usage.song.authors = "Isaac Watts";
        const QList<SongUsageRow> rows = songUsageRows({first, noel, second, renamed});
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].title, QString("Joy to the World"));   // its newest title
        QCOMPARE(rows[0].authors, QString("Isaac Watts"));
        QCOMPARE(rows[0].ccliNumber, QString("24016"));          // the newest entry that has one
        QCOMPARE(rows[0].uses.size(), 3);
        QCOMPARE(rows[0].uses[1].id, second.usage.id);
        QCOMPARE(rows[0].uses[1].serviceTitle, QString("Late"));
        QCOMPARE(rows[1].title, QString("Noel"));
        QCOMPARE(rows[1].ccliNumber, QString());
        QCOMPARE(usageDates(rows[0], [](const QDate &d) { return d.toString(Qt::ISODate); }),
                 QStringList({"2026-12-20 (2)", "2026-12-27"}));
    }

    void theCsvListsEachSong()
    {
        SongUsageEntry joy{usage("Joy to the World", kSunday), {}};
        joy.usage.song.authors = "Isaac Watts, G. F. Handel";
        joy.usage.song.ccliNumber = "24016";
        const SongUsageEntry noel{usage("The First \"Noël\"", kSunday), {}}, again{usage("The First \"Noël\"", kSunday.addDays(7)), {}};
        QCOMPARE(QString::fromUtf8(songUsageCsv(songUsageRows({joy, noel, again}))),
                 QString::fromUtf8("\xEF\xBB\xBF" "Title,Authors,CCLI song number,Times used,Dates\r\n"
                                   "Joy to the World,\"Isaac Watts, G. F. Handel\",24016,1,2026-12-20\r\n"
                                   "\"The First \"\"Noël\"\"\",,No CCLI number,2,2026-12-20; 2026-12-27\r\n"));
    }

    void aCsvFieldIsNeverAFormula_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("field");
        QTest::newRow("equals") << "=1+1" << "'=1+1";
        QTest::newRow("plus") << "+Plus" << "'+Plus";
        QTest::newRow("minus") << "-Minus" << "'-Minus";
        QTest::newRow("at") << "@Home" << "'@Home";
        QTest::newRow("tab") << "\t=1" << "'\t=1";
        QTest::newRow("return") << "\r=1" << "\"'\r=1\"";
        QTest::newRow("quoted") << "=HYPERLINK(\"x\",\"y\")" << "\"'=HYPERLINK(\"\"x\"\",\"\"y\"\")\"";
        QTest::newRow("inside") << "A = B" << "A = B";
        QTest::newRow("two lines") << "One\nTwo" << "\"One\nTwo\"";
    }
    void aCsvFieldIsNeverAFormula()
    {
        QFETCH(QString, title);
        QFETCH(QString, field);
        const QString csv = QString::fromUtf8(songUsageCsv(songUsageRows({{usage(title, kSunday), {}}})));
        QCOMPARE(csv.section("\r\n", 1), field + ",,No CCLI number,1,2026-12-20\r\n");
    }

    void aClockSetBackAddsNoTime()
    {
        SongUsageCounter counter;
        counter.update({shown("Joy")}, kSunday);
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(-3600))), {});
        QCOMPARE(counter.msToNext(), 10'000);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(-3590))), {"Joy"});
    }
};

QTEST_GUILESS_MAIN(TestSongUsage)
#include "tst_songusage.moc"
