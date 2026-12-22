#include "library/library.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/songusage.h"
#include "live/songusagereport.h"
#include "live/songusagestore.h"
#include "otherprogram.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QTimeZone>
#include <QtTest>

using namespace visualis;

namespace {

const QDateTime kSunday(QDate(2026, 12, 20), QTime(9, 0));

ShownSong shown(const QString &title, const QUuid &service = {})
{
    // The same title is the same song in every test.
    return {"/library", {.id = QUuid::createUuidV5(QUuid(), title), .service = service, .title = title}};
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
    const ShownSong s = shown(title, service);
    return {QUuid::createUuid(), when, when, usageDay(when), s.library, s.song};
}

// The counter while the computer stays awake and nobody sets its clock.
struct SteadyCounter : SongUsageCounter
{
    using SongUsageCounter::update;
    QList<SongUsage> update(const QList<ShownSong> &shown, const QDateTime &now)
    {
        return SongUsageCounter::update(shown, now, kSunday.msecsTo(now));
    }
};

const QDate kFirst(2026, 1, 1), kLast(2026, 12, 31);

QStringList readableTitles(const LiveState &live)
{
    QStringList result;
    for (const LayerSong &s : readableSongs(live))
        result << s.title;
    return result;
}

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
        SteadyCounter counter;
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday)), {});
        QCOMPARE(counter.msToNext(), 10'000);
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addMSecs(9'999))), {});
        QCOMPARE(counter.msToNext(), 1);

        const QList<SongUsage> used = counter.update({shown("Joy")}, kSunday.addSecs(10));
        QCOMPARE(titles(used), {"Joy"});
        QCOMPARE(used[0].shownAt, kSunday);
        QCOMPARE(used[0].day, QDate(2026, 12, 20));
        QVERIFY(!used[0].id.isNull());

        // The song is still up, and doesn't count again.
        QVERIFY(!counter.msToNext());
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(600))), {});
    }

    void theTimeAddsUpAcrossGapsButNotDuringThem()
    {
        SteadyCounter counter;
        counter.update({shown("Joy")}, kSunday);
        counter.update({}, kSunday.addSecs(6));                 // cleared after 6 s
        QVERIFY(!counter.msToNext());
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(300))), {});
        QCOMPARE(counter.msToNext(), 4'000);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(304))), {"Joy"});
    }

    void anAccidentalClickDoesNotCount()
    {
        SteadyCounter counter;
        counter.update({shown("Wrong song")}, kSunday);
        QCOMPARE(titles(counter.update({shown("Joy")}, kSunday.addSecs(3))), {});
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(60))), {"Joy"});
    }

    void eachServiceCountsOnItsOwn()
    {
        const QUuid early = QUuid::createUuid(), late = QUuid::createUuid();
        SteadyCounter counter;
        counter.update({shown("Joy", early)}, kSunday);
        // The song is up for 6 s in each service, so it doesn't reach 10 s in either.
        QCOMPARE(titles(counter.update({shown("Joy", late)}, kSunday.addSecs(6))), {});
        QCOMPARE(titles(counter.update({shown("Joy", early)}, kSunday.addSecs(12))), {});
        const QList<SongUsage> used = counter.update({}, kSunday.addSecs(16));
        QCOMPARE(titles(used), {"Joy"});
        QCOMPARE(used[0].song.service, early);
    }

    void twoSongsUpAtOnceBothCount()
    {
        SteadyCounter counter;
        counter.update({shown("Lyrics"), shown("Lower third")}, kSunday);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(10))), QStringList({"Lyrics", "Lower third"}));
    }

    // The counter doesn't remember that the song was recorded. The library keeps one entry per day,
    // so recording the song again adds nothing unless the operator removed the entry after a rehearsal.
    void aSongThatComesBackIsReportedAgain()
    {
        SteadyCounter counter;
        counter.update({shown("Joy")}, kSunday);
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(20))), {"Joy"});
        counter.update({shown("Joy")}, kSunday.addSecs(3600));
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(3609))), {});
        counter.update({shown("Joy")}, kSunday.addSecs(3700));
        QCOMPARE(titles(counter.update({}, kSunday.addSecs(3701))), {"Joy"});
    }

    void aUsageDayRunsFromFourToFour_data()
    {
        QTest::addColumn<QDateTime>("local");
        QTest::addColumn<QDate>("day");
        const auto at = [](int month, int day, int hour, int minute, const char *zone = "America/New_York") {
            return QDateTime(QDate(2026, month, day), QTime(hour, minute), QTimeZone(zone));
        };
        QTest::newRow("evening") << at(12, 24, 23, 59) << QDate(2026, 12, 24);
        QTest::newRow("after midnight") << at(12, 25, 0, 30) << QDate(2026, 12, 24);
        QTest::newRow("03:59") << at(12, 25, 3, 59) << QDate(2026, 12, 24);
        QTest::newRow("04:01") << at(12, 25, 4, 1) << QDate(2026, 12, 25);
        // The clock goes from 2:00 to 3:00 on March 8, and from 2:00 back to 1:00 on November 1.
        QTest::newRow("spring 03:59") << at(3, 8, 3, 59) << QDate(2026, 3, 7);
        QTest::newRow("spring 04:01") << at(3, 8, 4, 1) << QDate(2026, 3, 8);
        QTest::newRow("autumn 03:59") << at(11, 1, 3, 59) << QDate(2026, 10, 31);
        QTest::newRow("autumn 04:01") << at(11, 1, 4, 1) << QDate(2026, 11, 1);
    }
    void aUsageDayRunsFromFourToFour()
    {
        QFETCH(QDateTime, local);
        QVERIFY(local.isValid());
        QTEST(usageDay(local), "day");
    }

    // A blank slide or Clear Text comes between verses as midnight passes in a Christmas Eve service.
    void aGapAcrossMidnightIsOneUse()
    {
        const QDateTime lateNight(QDate(2026, 12, 24), QTime(23, 59));
        SteadyCounter counter;
        counter.update({shown("Silent Night")}, lateNight);
        QList<SongUsage> used = counter.update({}, lateNight.addSecs(58));
        counter.update({shown("Silent Night")}, lateNight.addSecs(62));
        used << counter.update({}, lateNight.addSecs(120));
        QCOMPARE(used.size(), 2);
        QVERIFY(addSongUsage(*m_library, used).ok());
        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QCOMPARE(kept.entries.size(), 1);
        QCOMPARE(kept.entries[0].usage.day, QDate(2026, 12, 24));
    }

    void timeOnEachSideOfMidnightAddsUp()
    {
        const QDateTime lateNight(QDate(2026, 12, 24), QTime(23, 59, 50));
        SteadyCounter counter;
        counter.update({shown("Silent Night")}, lateNight);
        counter.update({}, lateNight.addSecs(6));
        counter.update({shown("Silent Night")}, lateNight.addSecs(60));
        QCOMPARE(titles(counter.update({}, lateNight.addSecs(64))), {"Silent Night"});
    }

    void timeOnEachSideOfFourOClockDoesNot()
    {
        const QDateTime early(QDate(2026, 12, 25), QTime(3, 59, 50));
        SteadyCounter counter;
        counter.update({shown("Silent Night")}, early);
        counter.update({}, early.addSecs(6));
        counter.update({shown("Silent Night")}, early.addSecs(70));
        QCOMPARE(titles(counter.update({}, early.addSecs(76))), {});
    }

    void aShowingPastFourBelongsToTheDayItBegan()
    {
        const QDateTime early(QDate(2026, 12, 25), QTime(3, 59, 55));
        SteadyCounter counter;
        counter.update({shown("Silent Night")}, early);
        const QList<SongUsage> used = counter.update({shown("Silent Night")}, early.addSecs(10));
        QCOMPARE(used.size(), 1);
        QCOMPARE(used[0].day, QDate(2026, 12, 24));
        QCOMPARE(titles(counter.update({}, early.addSecs(600))), {});
    }

    void aSongIsReadableWhileItsLyricsAreUp()
    {
        LiveState live;
        QCOMPARE(readableTitles(live), {});
        live.show(fromLibrary(song("Joy")), 0);
        QCOMPARE(readableTitles(live), {});   // the blank intro
        live.next();
        QCOMPARE(readableTitles(live), {"Joy"});
        const LayerSong s = readableSongs(live).first();
        QCOMPARE(s.id, song("Joy").id);
        QCOMPARE(s.authors, QString("Isaac Watts"));
        QCOMPARE(s.ccliNumber, QString("24016"));
        QVERIFY(s.service.isNull());

        live.clearText();
        QCOMPARE(readableTitles(live), {});
        live.goToSlide(1);
        QCOMPARE(readableTitles(live), {"Joy"});
        live.goToBlack();
        QCOMPARE(readableTitles(live), {});
        live.goToBlack();
        QCOMPARE(readableTitles(live), {"Joy"});
    }

    void aServiceSongNamesItsServiceAndOtherItemsAreNotSongs()
    {
        const Song joy = song("Joy");
        const QUuid service = QUuid::createUuid();
        LiveState live;
        live.setService(service, {inService(songItem(joy), joy),
                                    inService({.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Text,
                                               .title = "Welcome", .body = "Good morning"}),
                                    // A reading expands into a Song of its own.
                                    inService({.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Scripture,
                                               .title = "Psalm 98"}, song("Psalm 98"))});
        live.goToItem(0, 1);
        QCOMPARE(readableTitles(live), {"Joy"});
        QCOMPARE(readableSongs(live).first().service, service);
        live.goToItem(1);
        QCOMPARE(live.currentText(), QString("Good morning"));
        QCOMPARE(readableTitles(live), {});
        live.goToItem(2, 1);
        QCOMPARE(live.currentText(), QString("Joy to the world"));
        QCOMPARE(readableTitles(live), {});
    }

    // A media slide has no text, so the song's lyrics stay up over it (plan 5.2).
    void aSongStaysReadableUnderAMediaItem()
    {
        const Song joy = song("Joy");
        const QUuid service = QUuid::createUuid();
        LiveState live;
        live.setService(service, {inService(songItem(joy), joy),
                                    inService({.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Media,
                                               .title = "Clouds", .ref = QUuid::createUuid()})});
        live.goToItem(0, 1);
        live.goToItem(1);
        QCOMPARE(readableTitles(live), {"Joy"});
        live.clearText();
        QCOMPARE(readableTitles(live), {});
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
        LiveState live;
        live.setService(QUuid::createUuid(), {inService(item, joy, templateSet({bar}))});
        live.goToItem(0, 1);
        QVERIFY(!live.lowerThird().regions.isEmpty());
        QCOMPARE(readableTitles(live), readable);
        live.clearLowerThird();
        QCOMPARE(readableTitles(live), {});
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
        QCOMPARE(e.usage.song.id, joy.song.id);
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
        u.song.id = joy.id;
        QVERIFY(addSongUsage(*m_library, {u}).ok());
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries[0].serviceTitle, QString("Sunday Morning"));

        QSqlQuery q(m_library->database());
        QVERIFY(q.exec("DELETE FROM song") && q.exec("DELETE FROM service"));
        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QCOMPARE(kept.entries.size(), 1);
        QCOMPARE(kept.entries[0].usage.song.title, QString("Joy"));
        QCOMPARE(kept.entries[0].serviceTitle, QString());
    }

    // The operator looks up the number and types it into the song. Earlier entries then have it too.
    void aMissingNumberComesFromTheSongInTheLibrary()
    {
        SongStore songs(*m_library);
        Song joy = song("Joy");
        joy.credits.ccliNumber = "24016";
        QVERIFY(songs.saveAlone(joy, Library::Transaction::Lock::NowOrBusy).ok);
        SongUsage without = usage("Joy", kSunday), with = usage("Joy", kSunday.addDays(7));
        without.song.id = with.song.id = joy.id;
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
        const Library::WriteNow add = addSongUsage(*m_library, {usage("Joy", kSunday)});
        const Library::WriteNow remove = removeSongUsage(*m_library, QUuid::createUuid());
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QVERIFY(add.busy() && !add.ok());
        QVERIFY(remove.busy() && !remove.ok());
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
        QCOMPARE(rows[0].uses[1].usage.id, second.usage.id);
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

    void sleepAndASetClockAddNoTime_data()
    {
        QTest::addColumn<int>("clockSeconds");   // how far the clock on the wall moves in 3 s awake
        QTest::newRow("a short sleep") << 9;
        QTest::newRow("a long sleep") << 8 * 3600;
        QTest::newRow("set forward") << 63;
        QTest::newRow("set back") << -3600;
    }
    void sleepAndASetClockAddNoTime()
    {
        QFETCH(int, clockSeconds);
        const QDateTime later = kSunday.addSecs(clockSeconds);
        SongUsageCounter counter;
        counter.update({shown("Joy")}, kSunday, 0);
        QCOMPARE(titles(counter.update({shown("Joy")}, later, 3'000)), {});
        QCOMPARE(counter.msToNext(), 7'000);
        const QList<SongUsage> used = counter.update({}, later.addSecs(7), 10'000);
        QCOMPARE(titles(used), {"Joy"});
        QCOMPARE(used[0].shownAt, kSunday);
    }

    // A time kept as local time would mean another moment after the computer changes time zone.
    void theTimeIsKeptInUtcAndTheDayInLocalTime()
    {
        const QDateTime late(QDate(2026, 12, 24), QTime(23, 0), QTimeZone("America/New_York"));
        SongUsageCounter counter;
        counter.update({shown("Joy")}, late, 0);
        const QList<SongUsage> used = counter.update({}, late.addSecs(10), 10'000);
        QCOMPARE(used.size(), 1);
        QCOMPARE(used[0].shownAt.timeSpec(), Qt::UTC);
        QCOMPARE(used[0].shownAt, late);
        QCOMPARE(used[0].day, QDate(2026, 12, 24));
    }

    // The operator clicks through the songs before the service, and the congregation sings this one
    // later. The entry must show that it was sung, or the operator removes it as a rehearsal's.
    void aQuickCheckDoesNotHideWhenTheSongWasSung()
    {
        const QDateTime check(QDate(2026, 12, 20), QTime(8, 15)), sung(QDate(2026, 12, 20), QTime(10, 20));
        SteadyCounter counter;
        counter.update({shown("Joy")}, check);
        counter.update({}, check.addSecs(5));
        counter.update({shown("Joy")}, sung);
        const QList<SongUsage> used = counter.update({}, sung.addSecs(10));
        QCOMPARE(used.size(), 1);
        QCOMPARE(used[0].shownAt, check);
        QCOMPARE(used[0].lastShownAt, sung);
    }

    void aRehearsalWithALeftoverDoesNotHideWhenTheSongWasSung()
    {
        const QDateTime rehearsal(QDate(2026, 12, 20), QTime(8, 15)), leftover(QDate(2026, 12, 20), QTime(8, 20)),
            sung(QDate(2026, 12, 20), QTime(10, 20));
        SteadyCounter counter;
        counter.update({shown("Joy")}, rehearsal);
        QList<SongUsage> used = counter.update({}, rehearsal.addSecs(20));
        counter.update({shown("Joy")}, leftover);
        used << counter.update({}, leftover.addSecs(5));
        counter.update({shown("Joy")}, sung);
        used << counter.update({}, sung.addSecs(10));
        QVERIFY(addSongUsage(*m_library, used).ok());
        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QCOMPARE(kept.entries.size(), 1);
        QCOMPARE(kept.entries[0].usage.shownAt, rehearsal);
        QCOMPARE(kept.entries[0].usage.lastShownAt, sung);
    }

    // The band rehearses with the projector on, and the congregation sings the song two hours later.
    void anEntryKeepsItsFirstAndLastTimes()
    {
        const QUuid service = QUuid::createUuid();
        const QDateTime rehearsal(QDate(2026, 12, 20), QTime(8, 15)), sung(QDate(2026, 12, 20), QTime(10, 20));
        QVERIFY(addSongUsage(*m_library, {usage("Joy", rehearsal, service)}).ok());
        QCOMPARE(songUsage(*m_library, kFirst, kLast).entries[0].usage.lastShownAt, rehearsal);
        QVERIFY(addSongUsage(*m_library, {usage("Joy", sung, service)}).ok());
        const SongUsageList kept = songUsage(*m_library, kFirst, kLast);
        QCOMPARE(kept.entries.size(), 1);
        QCOMPARE(kept.entries[0].usage.shownAt, rehearsal);
        QCOMPARE(kept.entries[0].usage.lastShownAt, sung);
    }
};

QTEST_GUILESS_MAIN(TestSongUsage)
#include "tst_songusage.moc"
