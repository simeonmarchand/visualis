#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/songusage.h"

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

private slots:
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
                                               .title = "Welcome", .body = "Good morning"})});
        a.live.goToItem(0, 1);
        QCOMPARE(a.titles(), {"Joy"});
        QCOMPARE(a.songs.readable(a.live).first().service, service);
        a.live.goToItem(1);
        QCOMPARE(a.live.currentText(), QString("Good morning"));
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
