#include "otherprogram.h"
#include "testbibles.h"
#include "unreadabletable.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "live/recovery.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "scripture/biblelibrary.h"
#include "scripture/itempassage.h"
#include "scripture/bundledsource.h"
#include "scripture/scriptureexpander.h"
#include "scripture/passageeditor.h"
#include "scripture/passagepastepreview.h"
#include "scripture/translationstore.h"
#include "scripture/usfx.h"
#include "template/overrides.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

// A 16:9 audience output, which ServiceList uses until something sets another shape.
const QSize kWide(1920, 1080);

// The row for `abbrev` in a list of translations, in the form BibleLibrary and PassageEditor return.
QVariantMap rowOf(const QVariantList &rows, const QString &abbrev)
{
    for (const QVariant &t : rows)
        if (t.toMap().value("abbrev").toString() == abbrev)
            return t.toMap();
    return {};
}

QVariantMap entry(const BibleLibrary &bibles, const QString &abbrev)
{
    return rowOf(bibles.translations(), abbrev);
}

} // namespace

class BibleLibraryTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_libraries = 0;

    // A bibles.sqlite holding the tiny synthetic fixture as each of `abbrevs`.
    QString buildBibles(const QStringList &abbrevs)
    {
        QList<std::pair<QString, QString>> translations;
        for (const QString &abbrev : abbrevs)
            translations << std::pair{abbrev, QStringLiteral("tiny_usfx.xml")};
        return buildBiblesFrom(translations);
    }

    // A bibles.sqlite holding each {abbreviation, fixture in fixtures/scripture}.
    QString buildBiblesFrom(const QList<std::pair<QString, QString>> &translations)
    {
        QList<std::pair<QString, UsfxImport>> bibles;
        for (const auto &[abbrev, fixture] : translations) {
            QFile f(QStringLiteral(FIXTURES_DIR "/scripture/") + fixture);
            if (!f.open(QIODevice::ReadOnly))
                return {};
            bibles.append({abbrev, importUsfx(f)});
        }
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        return writeTestBibles(path, bibles).isEmpty() ? path : QString();
    }

    QString newLibrary() { return m_dir.filePath(QStringLiteral("library-%1").arg(++m_libraries)); }

    // A translation the app can't look up, so the user pastes its text.
    static bool savePastedNlt(SongLibrary &songs)
    {
        BibleTranslation nlt;
        nlt.abbrev = QStringLiteral("NLT");
        nlt.name = QStringLiteral("Pasted Test Bible");
        nlt.source = QStringLiteral("pasted");
        nlt.licenseBasis = QStringLiteral("quotation_limits");
        nlt.attributionShort = QStringLiteral("NLT");
        return TranslationStore(*songs.library()).save(nlt).ok;
    }

    // Saves a service holding one scripture item for `reference` and opens it in `services`.
    // A body-less reading, as a service file can hold, is titled with its reference alone.
    static void openReading(SongLibrary &songs, ServiceList &services, const QString &reference,
                            const QJsonObject &overrides = {}, bool bodyless = false)
    {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.title = bodyless ? reference : QStringLiteral("Scripture Reading: %1").arg(reference);
        item.body = bodyless ? QString() : reference;
        item.overrides = overrides;
        Service service;
        service.title = QStringLiteral("Sunday");
        service.date = QDate(2026, 12, 6);
        service.items = {item};
        QVERIFY(ServiceStore(*songs.library()).save(service).ok);
        QVERIFY(services.openService(service.id.toString(QUuid::WithoutBraces)));
    }

    static QString attributionOf(const QVariantList &slides)
    {
        return slides.value(0).toMap().value("content").value<Content>().regions.value("attribution").text;
    }

    static QString itemWarnings(const ServiceList &services)
    {
        return services.items().value(0).toMap().value("warnings").toString();
    }

private slots:
    // #205: a scripture item in a service shows its passage in the church's default
    // translation, split into slides, each with its reference and attribution.
    void aReadingInAServiceShowsItsPassage()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36-38"));

        QVERIFY2(itemWarnings(services).isEmpty(), qPrintable(itemWarnings(services)));
        QCOMPARE(services.items().value(0).toMap().value("hasSlides").toBool(), true);
        const QVariantList slides = services.slidesFor(0);
        QCOMPARE(slides.size(), 1);   // three short verses fit on one
        const QVariantMap slide = slides[0].toMap();
        QCOMPARE(slide.value("groupLabel").toString(), QStringLiteral("Acts 8:36–38"));
        QCOMPARE(slide.value("text").toString(), QStringLiteral("36 A verse. 37 38 Then words of red said he."));
        const Content content = slide.value("content").value<Content>();
        QCOMPARE(content.regions.value("reference").text, QStringLiteral("Acts 8:36–38"));
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QVERIFY(content.regions.value("main").text.contains("<i>of</i>"));   // KJV italics

        // Going live shows it; the song it made is what the journal keeps.
        QVERIFY(services.goLive(0));
        QCOMPARE(live.content(), content);
        QCOMPARE(live.song().groups.value(0).regionText.value("reference"), QStringLiteral("Acts 8:36–38"));

        // Another default translation leaves the live reading as it is on screen, so the slide
        // under the reader doesn't change. It shows once something else has gone live.
        const LiveItem shown = live.item();
        QVERIFY(bibles.setDefaultTranslation("BSB"));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content(), content);
        QVERIFY(!bibles.setDefaultTranslation("NIV"));   // refused: nothing on screen moves either
        QCOMPARE(live.item(), shown);

        // Round 2: saving an unrelated song renders what's live again, but the reading keeps
        // its translation and split; only the template's look would change.
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(songs.saveSong(song).ok);
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("KJV"));
        QCOMPARE(live.item().song, shown.song);

        live.show(liveSong(song, {}, templateSet({}), {}), 0);
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("BSB"));
        QVERIFY(services.goLive(0));
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("BSB"));
    }

    // Round 2: a reading kept through a Bibles change in a service that isn't open any more
    // is let go too once the service moves on, so going back to it shows the new translation.
    // Round 3: a reading kept for any other reason (its service opened again) still follows
    // its template's scripture options, which are applied when it's expanded.
    void aReadingKeptByReopeningFollowsItsTemplate()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        Template ours = builtInScriptureTemplate();
        ours.id = QUuid();
        ours.name = QStringLiteral("Ours");
        QVERIFY(songs.templateLibrary()->save(ours).ok);
        openReading(songs, services, QStringLiteral("Acts 8:36"), {{"template", ours.id.toString(QUuid::WithoutBraces)}});
        const QString running = services.openId();
        QVERIFY(services.goLive(0));
        QVERIFY(live.content().regions.value("main").text.contains("<font size=\"1\">36</font>"));

        QVERIFY(services.createService(QStringLiteral("Next week")));
        QVERIFY(services.openService(running));   // keeps the live reading
        ours.extra["scripture"] = QJsonObject{{"verseNumbers", false}};
        QVERIFY(songs.templateLibrary()->save(ours).ok);
        QCOMPARE(live.content().regions.value("main").text, QStringLiteral("A verse."));
    }

    // Round 3: a reading frozen by a Bibles change keeps its expansion's warnings (here, the
    // fallback) through a later refresh.
    void aFrozenReadingKeepsItsWarnings()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        BibleTranslation pasted;
        pasted.abbrev = QStringLiteral("NIV");
        pasted.name = QStringLiteral("Pasted");
        pasted.source = QStringLiteral("pasted");
        pasted.licenseBasis = QStringLiteral("quotation_limits");
        pasted.attributionShort = QStringLiteral("NIV");
        QVERIFY(TranslationStore(*songs.library()).save(pasted).ok);
        QVERIFY(bibles.setDefaultTranslation("NIV"));   // shows in BSB, with a warning
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        QVERIFY(services.goLive(0));
        QVERIFY2(itemWarnings(services).contains("BSB"), qPrintable(itemWarnings(services)));

        QVERIFY(bibles.setDefaultTranslation("KJV"));   // the live reading is frozen in BSB
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(songs.saveSong(song).ok);
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("BSB"));
        QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));
    }

    // #226 review: a reading taken in again by an edit is frozen again by the next Bibles
    // change, so the verses under the reader don't move.
    void anEditedReadingIsFrozenAgainByTheNextBiblesChange()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        Template ours = builtInScriptureTemplate();
        ours.id = QUuid();
        ours.name = QStringLiteral("Ours");
        QVERIFY(songs.templateLibrary()->save(ours).ok);
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        QVERIFY(services.goLive(0));
        QVERIFY(bibles.setDefaultTranslation("BSB"));   // frozen in KJV
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("KJV"));

        const QString itemId = services.items().value(0).toMap().value("id").toString();
        QVERIFY(services.setItemTemplate(services.openId(), itemId, ours.id.toString(QUuid::WithoutBraces)));
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("BSB"));   // the edit takes it in

        QVERIFY(bibles.setDefaultTranslation("WEB"));
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("BSB"));
    }

    // #226 review round 2: Next past a reading frozen through a Bibles change takes in its
    // stored copy before the next item's frame, so only that reading is rendered again, not
    // the whole service (20 items, 10 long songs here). Each round changes the songs in the
    // library without telling the app, so a song that shows its new words was rendered again.
    // It counts those songs and doesn't time Next, because on a loaded Mac a Next that takes
    // under 2 ms of CPU can wait 100 ms for a core (#617). It can't see a render whose result
    // is thrown away. tst_outputs'
    // nextPastAKeptItemReachesTheOutputQuickly measures the frame for a kept song, and
    // tst_cclilicense's leavingAKeptSongDoesntWaitOnALock covers a locked library.
    void nextPastAFrozenReadingRendersOnlyThatReading()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QList<Song> stored;
        Service service;
        service.title = QStringLiteral("Sunday");
        for (int i = 0; i < 20; ++i) {
            ServiceItem item;
            item.id = QUuid::createUuid();
            if (i == 0) {
                item.kind = ServiceItem::Kind::Scripture;
                item.title = QStringLiteral("Scripture Reading");
                item.body = QStringLiteral("Acts 8:36-38");
            } else if (i % 2 == 1) {
                Song song;
                song.title = QStringLiteral("Song %1").arg(i);
                for (int g = 0; g < 11; ++g)
                    song.groups << Group{QUuid::createUuid(), QStringLiteral("Verse %1").arg(g + 1), {},
                                         {QStringLiteral("Joy to the world"), QStringLiteral("The Lord is come")}};
                QVERIFY(songs.saveSong(song).ok);
                stored << song;
                item.kind = ServiceItem::Kind::Song;
                item.ref = song.id;
                item.title = song.title;
            } else {
                item.kind = ServiceItem::Kind::Text;
                item.title = QStringLiteral("Welcome");
                item.body = QStringLiteral("Good morning");
            }
            service.items << item;
        }
        QVERIFY(ServiceStore(*songs.library()).save(service).ok);
        QVERIFY(services.openService(service.id.toString(QUuid::WithoutBraces)));

        const auto songsWith = [](const QString &words, const QList<LiveItem> &items) -> qsizetype {
            return std::count_if(items.begin(), items.end(), [&words](const LiveItem &item) {
                return !item.song.groups.isEmpty() && item.song.groups.first().slides.contains(words);
            });
        };
        const QStringList translations = {"BSB", "WEB", "KJV"};
        QString words = QStringLiteral("Joy to the world");
        for (int round = 0; round < 3; ++round) {
            QVERIFY(services.goLive(0, -1));
            QVERIFY(bibles.setDefaultTranslation(translations[round]));   // freezes the reading
            // From the second round on, this shows that the Bibles change rendered every song.
            QCOMPARE(songsWith(words, live.serviceItems()), stored.size());
            QCOMPARE(songsWith(words, services.liveItems()), stored.size());
            words = QStringLiteral("Changed %1").arg(round);
            for (Song &song : stored) {
                song.groups.first().slides.first() = words;
                QVERIFY(SongStore(*songs.library()).saveAlone(song, Library::Transaction::Lock::NowOrBusy).ok);
            }
            const QString shown = live.content().regions.value("attribution").text;
            QVERIFY(live.next());   // past the frozen reading
            QCOMPARE(songsWith(words, live.serviceItems()), 0);
            QCOMPARE(songsWith(words, services.liveItems()), 0);
            QVERIFY(live.previous());   // back to it, in the new translation
            QCOMPARE(live.content().regions.value("attribution").text, translations[round]);
            QVERIFY(shown != translations[round]);
        }
    }

    // Setting its planned length (#562) isn't an edit to what a kept reading shows, so the verses on
    // screen stay. Only the stage's length changes, also after a later refresh.
    void aPlannedLengthLeavesAFrozenReadingAlone()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        QVERIFY(services.goLive(0));
        QVERIFY(bibles.setDefaultTranslation("BSB"));   // frozen in KJV
        const auto translation = [&] { return live.content().regions.value("attribution").text; };
        QCOMPARE(translation(), QStringLiteral("KJV"));

        const QString itemId = services.items().value(0).toMap().value("id").toString();
        QVERIFY(services.setItemPlannedLength(services.openId(), itemId, 240));
        QCOMPARE(translation(), QStringLiteral("KJV"));
        QCOMPARE(live.itemTiming().plannedSeconds, 240);
        // The same for its slide timer (#377).
        QVERIFY(services.setItemAdvance(services.openId(), itemId, 10, "startOver"));
        QCOMPARE(translation(), QStringLiteral("KJV"));
        QCOMPARE(overrides::slideAdvance(live.item().source->overrides),
                 (SlideAdvance{10, SlideAdvance::Then::StartOver}));
        // The same is true for one slide's own time (#602).
        const QString key = services.slidesFor(0).value(0).toMap().value("itemSlideKey").toString();
        QVERIFY2(services.setSlideTime(services.openId(), itemId, {key}, 20), qPrintable(services.report()));
        QCOMPARE(translation(), QStringLiteral("KJV"));
        QCOMPARE(slideKey(live.currentSlide()->groupId, live.currentSlide()->indexInGroup), key);
        QCOMPARE(overrides::ownSlideSeconds(live.item().source->overrides, key), 20);

        Template ours = builtInScriptureTemplate();
        ours.id = QUuid();
        ours.name = QStringLiteral("Ours");
        QVERIFY(songs.templateLibrary()->save(ours).ok);   // renders the live reading again
        QCOMPARE(translation(), QStringLiteral("KJV"));
        QCOMPARE(live.itemTiming().plannedSeconds, 240);

        // Another program re-imported the plan. A reset takes Planning Center's length as stored now.
        ServiceStore store(*songs.library());
        Service reimported = *store.load(QUuid::fromString(services.openId()));
        reimported.items[0].importSnapshot = {{"lengthSeconds", 360}};
        QVERIFY(store.save(reimported).ok);
        QVERIFY(services.setItemPlannedLength(services.openId(), itemId, 0));
        QCOMPARE(live.itemTiming().plannedSeconds, 360);
        QCOMPARE(translation(), QStringLiteral("KJV"));
    }

    void aKeptReadingInAServiceNotOpenIsLetGo()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        const QString running = services.openId();
        QVERIFY(services.addText(running, QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(services.goLive(0));
        QVERIFY(bibles.setDefaultTranslation("BSB"));
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("KJV"));

        QVERIFY(services.createService(QStringLiteral("Next week")));   // the running one isn't open now
        QVERIFY(services.openId() != running);
        QVERIFY(live.next());   // on to "Welcome"
        QCOMPARE(live.currentText(), QStringLiteral("Good morning"));
        QVERIFY(live.previous());   // back to the reading
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("BSB"));
    }

    // #205 review: an expansion is kept between refreshes, but a template edit splits again.
    void editingTheReadingsTemplateSplitsItAgain()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        Template narrow = builtInScriptureTemplate();
        narrow.id = QUuid();
        narrow.name = QStringLiteral("Narrow");
        QVERIFY(songs.templateLibrary()->save(narrow).ok);
        openReading(songs, services, QStringLiteral("Acts 8:36-38"),
                    {{"template", narrow.id.toString(QUuid::WithoutBraces)}});
        QCOMPARE(services.slidesFor(0).size(), 1);

        narrow.regions[0].style.frame = QRectF(0.06, 0.08, 0.2, 0.1);   // one verse a slide at most
        QVERIFY(songs.templateLibrary()->save(narrow).ok);
        QVERIFY(services.slidesFor(0).size() > 1);
    }

    // #509: when the audience output changes shape, ServiceList splits the service's readings again
    // for the new shape. A live reading stays as it is on screen until something else goes live, as
    // with a change of translation, so the slide under the reader doesn't change.
    void aNewAudienceShapeSplitsTheReadingsAgain()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBiblesFrom({{"KJV", "romans_standard_usfx.xml"}}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        Template big = builtInScriptureTemplate();
        big.id = QUuid();
        big.name = QStringLiteral("Big");
        big.region("main")->style.maxSize = big.region("main")->style.minSize = 0.16;
        QVERIFY(songs.templateLibrary()->save(big).ok);
        openReading(songs, services, QStringLiteral("Romans 16:24-27"), {{"template", big.id.toString(QUuid::WithoutBraces)}});
        const qsizetype wide = services.slidesFor(0).size();

        services.setAudienceAspect(4.0 / 3.0);
        const qsizetype narrow = services.slidesFor(0).size();
        QVERIFY2(narrow > wide, qPrintable(QStringLiteral("4:3 %1, 16:9 %2").arg(narrow).arg(wide)));
        // ServiceList ignores a shape that isn't a positive number.
        for (const qreal bad : {0.0, -1.0, std::numeric_limits<qreal>::quiet_NaN(), std::numeric_limits<qreal>::infinity()}) {
            services.setAudienceAspect(bad);
            QCOMPARE(services.slidesFor(0).size(), narrow);
        }

        QVERIFY(services.goLive(0));
        const LiveItem shown = live.item();
        services.setAudienceAspect(16.0 / 9.0);
        QCOMPARE(live.item(), shown);
        QCOMPARE(services.slidesFor(0).size(), narrow);

        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        live.show(liveSong(song, {}, templateSet({}), {}), 0);
        QCOMPARE(services.slidesFor(0).size(), wide);
    }

    // #205 review: after a crash on a reading, the app comes back to it with the bundled
    // Bibles gone; the service keeps it as it was on screen rather than drop it.
    void aReadingComesBackAfterACrashWithoutTheBibles()
    {
        const QString folder = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        LiveItem shown;
        {
            SongLibrary songs;
            LiveState live;
            BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
            ServiceList services(&songs, &live);
            services.followBibles(&bibles);
            QVERIFY(songs.openLibrary(folder));
            Recovery recovery;
            recovery.start(journal, &live);
            openReading(songs, services, QStringLiteral("Acts 8:36-38"));
            QVERIFY(services.goLive(0));
            shown = live.item();
        }   // no finish(): the process died

        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, m_dir.filePath("nowhere/bibles.sqlite"));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content().regions.value("reference").text, QStringLiteral("Acts 8:36–38"));
        QCOMPARE(services.slidesFor(0).size(), 1);   // the grid shows what's live
    }

    // #226 review: a reading recovered after a crash still says what its expansion warned
    // about (here, the fallback), as it did before the crash.
    void aRecoveredReadingKeepsItsWarnings()
    {
        const QString folder = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        const QString biblesPath = buildBibles({"KJV", "BSB"});
        {
            SongLibrary songs;
            LiveState live;
            BibleLibrary bibles(&songs, biblesPath);
            ServiceList services(&songs, &live);
            services.followBibles(&bibles);
            QVERIFY(songs.openLibrary(folder));
            BibleTranslation pasted;
            pasted.abbrev = QStringLiteral("NIV");
            pasted.name = QStringLiteral("Pasted");
            pasted.source = QStringLiteral("pasted");
            pasted.licenseBasis = QStringLiteral("quotation_limits");
            pasted.attributionShort = QStringLiteral("NIV");
            QVERIFY(TranslationStore(*songs.library()).save(pasted).ok);
            QVERIFY(bibles.setDefaultTranslation("NIV"));   // shows in BSB, with a warning
            Recovery recovery;
            recovery.start(journal, &live);
            openReading(songs, services, QStringLiteral("Acts 8:36"));
            QVERIFY(services.goLive(0));
            QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));
        }   // no finish(): the process died

        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, biblesPath);
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("BSB"));
        QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));

        // Round 2: and through the rebuilds that keep it as on screen: another service and
        // back, and an edit of the service.
        const QString running = services.openId();
        QVERIFY(services.createService(QStringLiteral("Next week")));
        QVERIFY(services.openService(running));
        QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));
        QVERIFY(services.addText(running, QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));
    }

    // #509 review: a reading live on a 4:3 projector at a crash comes back with its warnings.
    // main() gives ServiceList the audience's shape before the library opens, so resumeLive
    // splits the reading as it was on screen and doesn't take it for one split since.
    void aReadingRecoveredOnA4By3ProjectorKeepsItsWarnings()
    {
        const QString folder = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        const QString biblesPath = buildBibles({"KJV", "BSB"});
        constexpr qreal kNarrow = 4.0 / 3.0;
        qsizetype shownSlides = 0;
        {
            SongLibrary songs;
            LiveState live;
            BibleLibrary bibles(&songs, biblesPath);
            ServiceList services(&songs, &live);
            services.followBibles(&bibles);
            services.setAudienceAspect(kNarrow);
            QVERIFY(songs.openLibrary(folder));
            BibleTranslation pasted;
            pasted.abbrev = QStringLiteral("NIV");
            pasted.name = QStringLiteral("Pasted");
            pasted.source = QStringLiteral("pasted");
            pasted.licenseBasis = QStringLiteral("quotation_limits");
            pasted.attributionShort = QStringLiteral("NIV");
            QVERIFY(TranslationStore(*songs.library()).save(pasted).ok);
            QVERIFY(bibles.setDefaultTranslation("NIV"));   // shows in BSB, with a warning
            Template big = builtInScriptureTemplate();
            big.id = QUuid();
            big.name = QStringLiteral("Big");
            big.region("main")->style.maxSize = big.region("main")->style.minSize = 0.2;   // 2 slides at 16:9, 3 at 4:3
            QVERIFY(songs.templateLibrary()->save(big).ok);
            Recovery recovery;
            recovery.start(journal, &live);
            openReading(songs, services, QStringLiteral("Acts 8:36-38"), {{"template", big.id.toString(QUuid::WithoutBraces)}});
            QVERIFY(services.goLive(0));
            QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));
            shownSlides = services.slidesFor(0).size();
            QCOMPARE(shownSlides, 3);   // 2 at 16:9, so a 16:9 split on recovery wouldn't match
        }   // no finish(): the process died

        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, biblesPath);
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        services.setAudienceAspect(kNarrow);   // as main() does, before the library opens
        QVERIFY(songs.openLibrary(folder));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();
        QCOMPARE(services.slidesFor(0).size(), shownSlides);
        QVERIFY2(itemWarnings(services).contains("shows in BSB"), qPrintable(itemWarnings(services)));
    }

    // #226 review round 2: a reading frozen through a Bibles change when the app crashed
    // comes back frozen, so a later song or template save doesn't swap in the new translation.
    void aReadingFrozenAtACrashComesBackFrozen()
    {
        const QString folder = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        const QString biblesPath = buildBibles({"KJV", "BSB"});
        {
            SongLibrary songs;
            LiveState live;
            BibleLibrary bibles(&songs, biblesPath);
            ServiceList services(&songs, &live);
            services.followBibles(&bibles);
            QVERIFY(songs.openLibrary(folder));
            Recovery recovery;
            recovery.start(journal, &live);
            openReading(songs, services, QStringLiteral("Acts 8:36"));
            QVERIFY(services.goLive(0));
            QVERIFY(bibles.setDefaultTranslation("BSB"));   // frozen in KJV
            QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("KJV"));
        }   // no finish(): the process died

        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, biblesPath);
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("KJV"));

        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(songs.saveSong(song).ok);   // renders what's live again
        QCOMPARE(live.content().regions.value("attribution").text, QStringLiteral("KJV"));
    }

    // #206: a reading added from a reference as typed, titled with its display form.
    void addScriptureAddsAReading()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addHeader(services.openId(), QStringLiteral("Word")));
        QVERIFY(services.addHeader(services.openId(), QStringLiteral("Response")));
        services.select(0);

        QVERIFY(services.addScripture(services.openId(), QStringLiteral("acts 8:36-38")));
        QCOMPARE(services.selectedIndex(), 1);   // after the selection, and selected
        const QVariantMap added = services.items().value(1).toMap();
        QCOMPARE(added.value("kind").toString(), QStringLiteral("scripture"));
        QCOMPARE(added.value("title").toString(), QStringLiteral("Acts 8:36–38"));
        QCOMPARE(added.value("hasSlides").toBool(), true);
        QCOMPARE(attributionOf(services.slidesFor(1)), QStringLiteral("KJV"));
        const Service stored = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        QCOMPARE(stored.items[1].body, QStringLiteral("acts 8:36-38"));   // as written
        QCOMPARE(stored.items[1].passage, QJsonObject());   // the church's default translation

        // Where it's asked for, as a drop is.
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Psalm 2:1"), 0));
        QCOMPARE(services.items().value(0).toMap().value("title").toString(), QStringLiteral("Psalm 2:1"));

        // A reference that can't be read adds nothing, and says why.
        QVERIFY(!services.addScripture(services.openId(), QStringLiteral("Ju 3")));
        QVERIFY2(services.report().contains("Judges or Jude"), qPrintable(services.report()));
        QVERIFY(!services.addScripture(services.openId(), QStringLiteral("  ")));
        QCOMPARE(services.items().size(), 4);
        // Nor into a service that isn't open any more.
        QVERIFY(!services.addScripture(QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("Acts 8:36")));
        QCOMPARE(services.items().size(), 4);
    }

    // #637: a reading in a picked translation stores that translation, as Edit's picker does. A reading in the
    // church's default stores none, so it changes with the default.
    void addScriptureTakesAPickedTranslation()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36"), -1, QStringLiteral("BSB")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36"), -1, QStringLiteral("kjv")));

        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("BSB"));
        QCOMPARE(attributionOf(services.slidesFor(1)), QStringLiteral("KJV"));
        const Service stored = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        QCOMPARE(itempassage::translations(stored.items[0].passage), QStringList{"BSB"});
        QCOMPARE(stored.items[1].passage, QJsonObject());
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
    }

    // #637: whether a translation can show a passage now, in the words the operator sees. All callers use this check.
    void saysWhyATranslationCantShowAPassage_data()
    {
        QTest::addColumn<QString>("translation");
        QTest::addColumn<QString>("reference");
        QTest::addColumn<QString>("why");   // in the answer; empty: it can
        QTest::newRow("it can") << "BSB" << "Acts 8:36" << "";
        QTest::newRow("in any case") << "bsb" << "Acts 8:36" << "";
        QTest::newRow("no such chapter") << "BSB" << "Acts 10:1" << "Acts has 9 chapters in BSB, not 10.";
        QTest::newRow("no such book") << "BSB" << "John 3:16" << "BSB doesn't have John.";
        QTest::newRow("a verse it leaves out") << "BSB" << "Acts 8:37" << "BSB leaves out Acts 8:37.";
        QTest::newRow("one verse of several left out") << "BSB" << "Acts 8:36-38" << "";
        QTest::newRow("only pasted text") << "NIV" << "Acts 8:36" << "NIV shows only text";
        QTest::newRow("turned off") << "OFF" << "Acts 8:36" << "OFF is turned off";
        QTest::newRow("unknown") << "XYZ" << "Acts 8:36" << "XYZ isn't in this library.";
    }

    void saysWhyATranslationCantShowAPassage()
    {
        QFETCH(QString, translation);
        QFETCH(QString, reference);
        QFETCH(QString, why);
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(newLibrary()));
        for (const char *abbrev : {"NIV", "OFF"}) {
            BibleTranslation t;
            t.abbrev = t.name = t.attributionShort = QString::fromLatin1(abbrev);
            t.source = QStringLiteral("pasted");
            t.licenseBasis = QStringLiteral("quotation_limits");
            t.enabled = t.abbrev == QLatin1String("NIV");
            QVERIFY(TranslationStore(*songs.library()).save(t).ok);
        }
        bibles.installedChanged(QStringLiteral("NIV"));   // reads the registry again

        const QString answer = bibles.whyNotShown(translation, readReference(reference).ranges);
        QCOMPARE(answer.isEmpty(), why.isEmpty());
        QVERIFY2(answer.contains(why), qPrintable(answer));
        QCOMPARE(bibles.whyNotShown(translation, reference), answer);   // as QML asks
    }

    // #206: editing a reading's reference splits it again; a title that was the old reference
    // follows it, one the operator or Planning Center wrote stays.
    void aReadingsReferenceCanBeEdited()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36")));
        const QString id = services.items().value(0).toMap().value("id").toString();

        QVERIFY(services.setReadingReference(services.openId(), id, QStringLiteral("Acts 9:1-3")));
        QCOMPARE(services.items().value(0).toMap().value("title").toString(), QStringLiteral("Acts 9:1–3"));
        QVERIFY(services.slidesFor(0).value(0).toMap().value("text").toString().contains("Two verses merged"));

        // Refused, with the reason, and nothing changes.
        QVERIFY(!services.setReadingReference(services.openId(), id, QStringLiteral("Ju 3")));
        QVERIFY2(services.report().startsWith("The reference wasn't changed:") && services.report().contains("Judges or Jude"),
                 qPrintable(services.report()));
        const Service stored = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        QCOMPARE(stored.items[0].body, QStringLiteral("Acts 9:1-3"));

        // A title of the operator's own stays.
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        const QString imported = services.items().value(0).toMap().value("id").toString();
        QVERIFY(services.setReadingReference(services.openId(), imported, QStringLiteral("Acts 8:38")));
        QCOMPARE(services.items().value(0).toMap().value("title").toString(), QStringLiteral("Scripture Reading: Acts 8:36"));
        QVERIFY(services.slidesFor(0).value(0).toMap().value("text").toString().startsWith("38 "));

        // #237: a reading with no body shows its title as its reference, so that title follows too.
        openReading(songs, services, QStringLiteral("Acts 8:36"), {}, /*bodyless*/ true);
        const QString bodyless = services.items().value(0).toMap().value("id").toString();
        QVERIFY(services.setReadingReference(services.openId(), bodyless, QStringLiteral("Acts 8:38")));
        QCOMPARE(services.items().value(0).toMap().value("title").toString(), QStringLiteral("Acts 8:38"));

        // Only a reading has a reference.
        QVERIFY(services.addHeader(services.openId(), QStringLiteral("Word")));
        const QString header = services.items().value(1).toMap().value("id").toString();
        QVERIFY(!services.setReadingReference(services.openId(), header, QStringLiteral("Acts 8:36")));
    }

    // #206: a reading in a translation of its own keeps it when the church's default changes.
    void aReadingsTranslationCanBeChanged()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36")));
        const QString id = services.items().value(0).toMap().value("id").toString();

        QVERIFY(services.setReadingTranslations(services.openId(), id, {QStringLiteral("WEB")}));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("WEB"));
        QVERIFY(bibles.setDefaultTranslation("BSB"));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("WEB"));

        // None of its own: the church's default again.
        QVERIFY(services.setReadingTranslations(services.openId(), id, {}));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("BSB"));
        const Service stored = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        QCOMPARE(stored.items[0].passage, QJsonObject());

        // The layout is kept for #209; one it doesn't know is refused.
        QVERIFY(services.setReadingLayout(services.openId(), id, QStringLiteral("side_by_side")));
        QCOMPARE(ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage,
                 (QJsonObject{{"layout", "side_by_side"}}));
        QVERIFY(!services.setReadingLayout(services.openId(), id, QStringLiteral("diagonal")));
    }

    // #417: a reading's reference can take its look from a second template, and the choice saves at once.
    void aReadingsReferenceTemplateCanBeChosen()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        Template look = builtInScriptureTemplate();
        look.id = QUuid::createUuid();
        look.name = QStringLiteral("Lower left");
        look.region(QStringLiteral("reference"))->style.fontFamily = QStringLiteral("Menlo");
        QVERIFY(songs.templateLibrary()->save(look).ok);
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36")));
        const QString id = services.items().value(0).toMap().value("id").toString();
        const QString lookId = look.id.toString(QUuid::WithoutBraces);
        auto referenceFont = [&] {
            return services.slidesFor(0).value(0).toMap().value("content").value<Content>().regions["reference"].style.fontFamily;
        };
        auto stored = [&] { return ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage; };

        QVERIFY(services.setReadingReferenceTemplate(services.openId(), id, lookId));
        QCOMPARE(stored(), (QJsonObject{{"referenceTemplate", lookId}}));
        QCOMPARE(services.items().value(0).toMap().value("referenceTemplateId").toString(), lookId);
        QCOMPARE(referenceFont(), QStringLiteral("Menlo"));

        // "" restores the verse template's reference.
        QVERIFY(services.setReadingReferenceTemplate(services.openId(), id, QString()));
        QCOMPARE(stored(), QJsonObject());
        QCOMPARE(services.items().value(0).toMap().value("referenceTemplateId").toString(), QString());
        QCOMPARE(referenceFont(), builtInScriptureTemplate().region("reference")->style.fontFamily);

        // Rejects an invalid id and an item that isn't a reading, and gives the reason.
        QVERIFY(!services.setReadingReferenceTemplate(services.openId(), id, QStringLiteral("lower left")));
        QVERIFY2(services.report().startsWith("Nothing was changed"), qPrintable(services.report()));
        QVERIFY(services.addHeader(services.openId(), QStringLiteral("Word")));
        const QString header = services.items().value(1).toMap().value("id").toString();
        QVERIFY(!services.setReadingReferenceTemplate(services.openId(), header, lookId));
        QCOMPARE(stored(), QJsonObject());
    }

    // #417: Edit lists and selects the reference a reference template draws, even when the
    // verse template has no reference region of its own.
    void thePassageEditorSelectsAReferenceTemplatesRegion()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        Template versesOnly = builtInScriptureTemplate();
        versesOnly.id = QUuid::createUuid();
        versesOnly.name = QStringLiteral("Verses only");
        versesOnly.regions.removeIf([](const TextRegion &r) { return r.id == "reference"; });
        Template look = builtInScriptureTemplate();
        look.id = QUuid::createUuid();
        look.name = QStringLiteral("Lower left");
        QVERIFY(songs.templateLibrary()->save(versesOnly).ok);
        QVERIFY(songs.templateLibrary()->save(look).ok);
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36")));
        const QString id = services.items().value(0).toMap().value("id").toString();
        QVERIFY(services.setItemTemplate(services.openId(), id, versesOnly.id.toString(QUuid::WithoutBraces)));
        QVERIFY(services.setReadingReferenceTemplate(services.openId(), id, look.id.toString(QUuid::WithoutBraces)));

        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(id);
        QVERIFY(editor.loaded());
        QStringList ids;
        for (const QVariant &r : editor.regions())
            ids << r.toMap().value("id").toString();
        QVERIFY2(ids.contains("reference"), qPrintable(ids.join(", ")));
        editor.selectRegion(QStringLiteral("reference"));
        QCOMPARE(editor.regionId(), QStringLiteral("reference"));
    }

    // #206: Reflow mode moves a reading's slide breaks; they survive the next split.
    void aReadingsSlideBreaksCanBeMoved()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();
        QCOMPARE(services.slidesFor(0).size(), 1);

        QVERIFY(services.setReadingBreak(services.openId(), id, QStringLiteral("ACT.8.38"), true));
        QCOMPARE(services.slidesFor(0).size(), 2);
        QCOMPARE(services.slidesFor(0).value(1).toMap().value("groupLabel").toString(), QStringLiteral("Acts 8:38"));

        QVERIFY(services.setReadingBreak(services.openId(), id, QStringLiteral("ACT.8.38"), false));
        QCOMPARE(services.slidesFor(0).size(), 1);
        QCOMPARE(ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage,
                 (QJsonObject{{"breaks", QJsonObject{{"ACT.8.38", "not_before"}}}}));

        QVERIFY(services.resetReadingBreaks(services.openId(), id));
        QCOMPARE(ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage, QJsonObject());
    }

    // Review #233: moved breaks name verses of the old passage, so a reference that reads as
    // other verses clears them, as re-import does; one written another way keeps them.
    void aNewReferenceClearsTheMovedBreaks()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();
        QVERIFY(services.setReadingBreak(services.openId(), id, QStringLiteral("ACT.8.38"), true));
        const auto storedPassage = [&] {
            return ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage;
        };

        QVERIFY(services.setReadingReference(services.openId(), id, QStringLiteral("acts 8:36-38")));
        QVERIFY(storedPassage().contains("breaks"));

        QVERIFY(services.setReadingReference(services.openId(), id, QStringLiteral("Acts 9:1-3")));
        QVERIFY(!storedPassage().contains("breaks"));
    }

    // Review #233: with another program holding the library, a reading's edits are refused at
    // once and say why; nothing waits on the lock.
    void aBusyLibraryRefusesAReadingsEdits()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        const QString folder = newLibrary();
        QVERIFY(songs.openLibrary(folder));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();

        {
            OtherProgram other(folder);
            QVERIFY(other.holdWriteLock());
            QElapsedTimer timer;
            timer.start();
            QVERIFY(!services.setReadingBreak(services.openId(), id, QStringLiteral("ACT.8.38"), true));
            QVERIFY2(services.report().contains("in use by another program"), qPrintable(services.report()));
            QVERIFY(!services.setReadingReference(services.openId(), id, QStringLiteral("Acts 8:37")));
            QVERIFY2(services.report().contains("reference wasn't changed: the library is in use by another program"),
                     qPrintable(services.report()));
            QVERIFY(!services.chooseReadingTranslation(services.openId(), id, QStringLiteral("WEB"), true));
            QVERIFY2(services.report().contains("in use by another program"), qPrintable(services.report()));
            QVERIFY(!services.setReadingPastedText(services.openId(), id, QStringLiteral("NLT"), QStringLiteral("36 A verse.")));
            QVERIFY2(services.report().contains("pasted NLT text wasn't saved"), qPrintable(services.report()));
            QVERIFY2(timer.elapsed() < 1000, qPrintable(QStringLiteral("%1 ms").arg(timer.elapsed())));
            QVERIFY(other.releaseLock());
        }
        const ServiceItem kept = ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0];
        QCOMPARE(kept.passage, QJsonObject());
        QCOMPARE(kept.body, QStringLiteral("Acts 8:36-38"));

        QVERIFY(services.setReadingBreak(services.openId(), id, QStringLiteral("ACT.8.38"), true));
        QVERIFY(services.chooseReadingTranslation(services.openId(), id, QStringLiteral("WEB"), true));
    }

    // Review #233 round 3: a break past kMaxBreaks is refused and says so, not saved silently.
    void aBreakPastTheCapIsRefusedAndSaysSo()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();

        // As a later build allowing more might have saved it (the library loads it as stored).
        Service full = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        QJsonObject breaks;
        for (int i = 0; i < itempassage::kMaxBreaks; ++i)
            breaks.insert(QStringLiteral("PSA.119.%1").arg(i), "before");
        full.items[0].passage = QJsonObject{{"breaks", breaks}};
        QVERIFY(ServiceStore(*songs.library()).save(full).ok);

        QVERIFY(!services.setReadingBreak(services.openId(), id, QStringLiteral("ACT.8.38"), true));
        QVERIFY2(services.report().contains("at most"), qPrintable(services.report()));
        const QJsonObject stored = ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage;
        QVERIFY(!stored.value("breaks").toObject().contains("ACT.8.38"));
    }

    // #207: pasted text over itempassage's caps is refused and says so, not saved silently.
    void pastedTextPastTheCapIsRefusedAndSaysSo()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();

        QVERIFY(!services.setReadingPastedText(services.openId(), id, QStringLiteral("NLT"),
                                               QString(itempassage::kMaxPastedLength + 1, u'a')));
        QVERIFY2(services.report().contains("The pasted NLT is") && services.report().contains("at most")
                     && services.report().endsWith("It wasn't saved."),
                 qPrintable(services.report()));
        QCOMPARE(ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage, QJsonObject());
    }

    // #207: text pasted for a translation the app can't look up is kept on the reading and
    // shown; once the reference no longer matches it, the fallback shows and says why.
    void aReadingShowsTextPastedForItsTranslation()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(savePastedNlt(songs));
        }
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(services.items().value(0).toMap().value("id").toString());
        const auto row = [&](const QString &abbrev) { return rowOf(editor.translations(), abbrev); };
        QVERIFY(row("NLT").value("pastable").toBool());
        QVERIFY(!row("KJV").value("pastable").toBool());

        QVERIFY(editor.chooseTranslation(QStringLiteral("NLT"), true));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("BSB"));   // nothing pasted yet

        const QString text = QStringLiteral("36 Pasted thirty-six.\n37 Pasted thirty-seven.\n38 Pasted thirty-eight.\n"
                                            "Acts 8:36-38 NLT");
        QVERIFY(editor.setPastedText(QStringLiteral("NLT"), text));
        QCOMPARE(editor.pastedText(QStringLiteral("nlt")), text);
        QCOMPARE(row("KJV").value("status").toString(), QStringLiteral("Bundled"));
        QCOMPARE(row("NLT").value("status").toString(), QStringLiteral("Pasted"));
        QVERIFY(row("NLT").value("pasted").toBool());
        QVERIFY(row("NLT").value("shown").toBool());
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("NLT"));
        const Content content = services.slidesFor(0).value(0).toMap().value("content").value<Content>();
        QVERIFY2(content.regions.value("main").text.contains("Pasted thirty-six"), qPrintable(content.regions.value("main").text));
        QVERIFY2(editor.warnings().isEmpty(), qPrintable(editor.warnings().join('\n')));
        // Kept with the service.
        const QJsonObject stored = ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage;
        QCOMPARE(itempassage::pastedText(stored, QStringLiteral("NLT")), text);

        // #210: a reference for other verses makes the text stale: the fallback, never a guess,
        // and the row says what it was pasted for and what shows instead.
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-39")));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("BSB"));
        QVERIFY2(editor.warnings().join('\n').contains("The pasted NLT text is for Acts 8:36–38, not Acts 8:36–39."),
                 qPrintable(editor.warnings().join('\n')));
        QVERIFY(!row("NLT").value("shown").toBool());
        QCOMPARE(row("NLT").value("status").toString(), QStringLiteral("Pasted for Acts 8:36–38, not Acts 8:36–39; showing BSB"));
        // The paste dialog opens empty: saved again unchanged, it would show as these verses.
        QVERIFY(row("NLT").value("pastedForOther").toBool());
        QVERIFY(editor.pastedText(QStringLiteral("NLT")).isEmpty());
        // Back at the verses it was pasted for, it's right again.
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-38")));
        QCOMPARE(row("NLT").value("status").toString(), QStringLiteral("Pasted"));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("NLT"));

        // Text that doesn't match its own reference: the fallback too, and why.
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-39")));
        QVERIFY(editor.setPastedText(QStringLiteral("NLT"), text));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("BSB"));
        QVERIFY2(editor.warnings().join('\n').contains("The pasted NLT text doesn't match Acts 8:36–39"),
                 qPrintable(editor.warnings().join('\n')));

        // Pasted again for the reference as it is now.
        QVERIFY(editor.setPastedText(QStringLiteral("NLT"), QStringLiteral("36 Pasted thirty-six.\n37 Pasted thirty-seven.\n"
                                                                           "38 Pasted thirty-eight.\n39 Pasted thirty-nine.")));
        QCOMPARE(row("NLT").value("status").toString(), QStringLiteral("Pasted"));

        // Taken out: nothing pasted again.
        QVERIFY(editor.setPastedText(QStringLiteral("NLT"), QString()));
        QVERIFY(editor.pastedText(QStringLiteral("NLT")).isEmpty());
        QVERIFY(!row("NLT").value("pasted").toBool());
        QCOMPARE(row("NLT").value("status").toString(), QStringLiteral("Showing the fallback, BSB"));
    }

    // #444: after an overlapping reference merges, the paste dialog gets the reference the stored
    // text was pasted for, to parse its repeated verses against. Saving that text unchanged keeps
    // it showing.
    void pastedTextForAMergedReferenceOpensWithWhatItWasPastedFor()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(savePastedNlt(songs));
        }
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-37; 8:37-38")));
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(services.items().value(0).toMap().value("id").toString());
        QVERIFY(editor.chooseTranslation(QStringLiteral("NLT"), true));
        QVERIFY(editor.pastedFor(QStringLiteral("NLT")).isEmpty());   // nothing pasted

        const QString text = QStringLiteral("36 Pasted thirty-six.\n37 Pasted thirty-seven.\n37 Pasted thirty-seven.\n"
                                            "38 Pasted thirty-eight.");
        QVERIFY(editor.setPastedText(QStringLiteral("NLT"), text));
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-38")));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("NLT"));
        QCOMPARE(editor.pastedText(QStringLiteral("NLT")), text);
        QCOMPARE(editor.pastedFor(QStringLiteral("nlt")), QStringLiteral("Acts 8:36-37; 8:37-38"));

        QVERIFY(editor.setPastedText(QStringLiteral("NLT"), text));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("NLT"));
        QCOMPARE(editor.pastedFor(QStringLiteral("NLT")), QStringLiteral("Acts 8:36-37; 8:37-38"));

        // For other verses, the dialog opens empty, with no reference to parse the text against.
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-39")));
        QVERIFY(editor.pastedText(QStringLiteral("NLT")).isEmpty());
        QVERIFY(editor.pastedFor(QStringLiteral("NLT")).isEmpty());

        // Text from before #210 records no reference, so the dialog parses it against the
        // reading's reference until the reference changes, as the slides do.
        ServiceItem older;
        older.id = QUuid::createUuid();
        older.kind = ServiceItem::Kind::Scripture;
        older.body = QStringLiteral("Acts 8:36-37; 8:37-38");
        older.passage = QJsonObject{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", text}}}}}};
        Service service;
        service.title = QStringLiteral("Older");
        service.items = {older};
        QVERIFY(ServiceStore(*songs.library()).save(service).ok);
        QVERIFY(services.openService(service.id.toString(QUuid::WithoutBraces)));
        editor.setItemId(older.id.toString(QUuid::WithoutBraces));
        QCOMPARE(editor.pastedText(QStringLiteral("NLT")), text);
        QVERIFY(editor.pastedFor(QStringLiteral("NLT")).isEmpty());

        // Covers #447. Once that reference merges, the text keeps the reference it had. The slides
        // and the dialog both still match its repeated verses.
        QVERIFY(editor.chooseTranslation(QStringLiteral("NLT"), true));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("NLT"));
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-38")));
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("NLT"));
        QCOMPARE(editor.pastedFor(QStringLiteral("NLT")), QStringLiteral("Acts 8:36-37; 8:37-38"));
        PassagePastePreview preview;
        preview.setReference(QStringLiteral("Acts 8:36-38"));
        preview.setStoredText(editor.pastedText(QStringLiteral("NLT")));
        preview.setStoredFor(editor.pastedFor(QStringLiteral("NLT")));
        preview.setText(editor.pastedText(QStringLiteral("NLT")));
        QVERIFY2(preview.ok(), qPrintable(preview.mismatches().join('\n')));
    }

    // Review #235: pasted text shows in a column of side by side too, where verses are paired
    // by number and the source may be asked for whole chapters.
    void pastedTextShowsSideBySide()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(savePastedNlt(songs));
        }
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(services.items().value(0).toMap().value("id").toString());

        QVERIFY(editor.setLayout(QStringLiteral("side_by_side")));
        QVERIFY(editor.chooseTranslation(QStringLiteral("KJV"), true));
        QVERIFY(editor.chooseTranslation(QStringLiteral("NLT"), true));
        QVERIFY(editor.setPastedText(QStringLiteral("NLT"),
                                     QStringLiteral("36 Pasted thirty-six.\n37 Pasted thirty-seven.\n38 Pasted thirty-eight.")));

        const Content content = services.slidesFor(0).value(0).toMap().value("content").value<Content>();
        const QStringList credits{content.regions.value("attribution").text, content.regions.value("attribution_2").text};
        QVERIFY2(credits.contains("NLT") && credits.contains("KJV"), qPrintable(credits.join(", ")));
        const QString columns = content.regions.value("main").text + '\n' + content.regions.value("main_2").text;
        QVERIFY2(columns.contains("Pasted thirty-six"), qPrintable(columns));
        QVERIFY2(editor.warnings().isEmpty(), qPrintable(editor.warnings().join('\n')));
    }

    // Review #233: an edit applies to the reading as stored, so a change another program saved
    // in the meantime stays.
    void aReadingsEditKeepsAnotherProgramsChange()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();

        // Saved behind ServiceList's back, as another program would.
        Service elsewhere = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        elsewhere.items[0].passage = QJsonObject{{"layout", "alternating"}};
        QVERIFY(ServiceStore(*songs.library()).save(elsewhere).ok);

        QVERIFY(services.chooseReadingTranslation(services.openId(), id, QStringLiteral("WEB"), true));
        const QJsonObject stored = ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage;
        QCOMPARE(stored.value("layout").toString(), QStringLiteral("alternating"));
        QVERIFY(stored.value("translations").toArray().contains(QJsonValue("WEB")));
    }

    // Review #233: while no view shows it, the passage editor doesn't expand the reading again
    // at each change to the service; it catches up on turning on.
    void anInactivePassageEditorWaitsToReload()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        const QString id = services.items().value(0).toMap().value("id").toString();
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(id);
        QSignalSpy changed(&editor, &PassageEditor::changed);

        editor.setActive(false);
        QVERIFY(services.setReadingLayout(services.openId(), id, QStringLiteral("alternating")));
        QVERIFY(services.addHeader(services.openId(), QStringLiteral("Word")));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(editor.layout(), QStringLiteral("single"));

        editor.setActive(true);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(editor.layout(), QStringLiteral("alternating"));

        // Nothing missed, nothing to do.
        editor.setActive(false);
        editor.setActive(true);
        QCOMPARE(changed.count(), 1);
    }

    // #206: the passage editor shows a reading's slides read-only, and edits its passage.
    void thePassageEditorEditsAReading()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36-38")));
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(services.items().value(0).toMap().value("id").toString());

        QVERIFY(editor.loaded());
        QVERIFY(!editor.slidesEditable());
        QCOMPARE(editor.title(), QStringLiteral("Acts 8:36–38"));
        QCOMPARE(editor.reference(), QStringLiteral("Acts 8:36-38"));
        QCOMPARE(editor.previewSlides().size(), 1);
        QCOMPARE(editor.regions().size(), 3);   // main, reference, attribution
        QCOMPARE(editor.layout(), QStringLiteral("single"));
        const auto chosen = [&] {
            QStringList out;
            for (const QVariant &t : editor.translations())
                if (t.toMap().value("chosen").toBool())
                    out << t.toMap().value("abbrev").toString();
            return out;
        };
        QCOMPARE(chosen(), QStringList{"KJV"});   // the church's default
        QVERIFY(!editor.ownTranslations());

        // Its slides are the Bible's: edits to them are refused.
        const QString key = editor.activeSlideKey();
        QVERIFY(!key.isEmpty());
        QVERIFY(!editor.setSlideText(key, QStringLiteral("Something else")));
        QVERIFY(editor.addSlide({}, -1).isEmpty());
        QVERIFY(!editor.removeSlide(key));
        editor.selectSlide(key, false);
        QCOMPARE(editor.selectedKeys(), QStringList{key});

        // The reference: read as typed, saved when it reads.
        QCOMPARE(bibles.checkReference(QStringLiteral("Ju 3")).value("ok").toBool(), false);
        QVERIFY(bibles.checkReference(QStringLiteral("Ju 3")).value("error").toString().contains("Judges or Jude"));
        QCOMPARE(bibles.checkReference(QStringLiteral("acts 9:1-3")).value("reference").toString(), QStringLiteral("Acts 9:1–3"));
        QSignalSpy reset(&editor, &SlideSession::fieldsReset);
        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-40")));
        QCOMPARE(editor.reference(), QStringLiteral("Acts 8:36-40"));
        QCOMPARE(reset.count(), 1);
        QVERIFY(!editor.setReference(QStringLiteral("Ju 3")));
        QCOMPARE(editor.reference(), QStringLiteral("Acts 8:36-40"));

        // In the single layout, choosing a translation replaces the one shown.
        QVERIFY(editor.chooseTranslation(QStringLiteral("WEB"), true));
        QCOMPARE(chosen(), QStringList{"WEB"});
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("WEB"));
        QVERIFY(editor.chooseTranslation(QStringLiteral("BSB"), true));
        QCOMPARE(chosen(), QStringList{"BSB"});
        QVERIFY(editor.ownTranslations());
        // In another layout (#209) it adds one, or takes it out.
        QVERIFY(editor.setLayout(QStringLiteral("alternating")));
        QVERIFY(editor.chooseTranslation(QStringLiteral("KJV"), true));
        QCOMPARE(chosen(), (QStringList{"BSB", "KJV"}));   // in the Bibles page's order
        QCOMPARE(ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()))->items[0].passage
                     .value("translations").toArray().size(), 2);
        QVERIFY(editor.chooseTranslation(QStringLiteral("BSB"), false));
        QCOMPARE(chosen(), QStringList{"KJV"});

        // Reflow: each verse once, and whether it starts a slide.
        const QVariantList verses = editor.verses();
        QCOMPARE(verses.size(), 5);
        QCOMPARE(verses[0].toMap().value("id").toString(), QStringLiteral("ACT.8.36"));
        QVERIFY(verses[0].toMap().value("startsSlide").toBool());
        QVERIFY(!editor.breaksMoved());
        QVERIFY(editor.setSlideStart(QStringLiteral("ACT.8.38"), true));
        QVERIFY(editor.breaksMoved());
        QCOMPARE(editor.previewSlides().size(), 2);
        QVERIFY(editor.verses()[2].toMap().value("moved").toBool());
        QVERIFY(editor.resetBreaks());
        QVERIFY(!editor.breaksMoved());

        // Gone from the service: nothing to edit.
        QVERIFY(services.removeItem(services.openId(), editor.itemId()));
        QVERIFY(!editor.loaded());
        QVERIFY(editor.previewSlides().isEmpty());
    }

    // #209, review round 5. In the single layout, only the first translation picked is ticked,
    // because it is the only one shown. Ticking another translation shows that one instead.
    void theSingleLayoutTicksOnlyItsFirstTranslation()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(services.createService(QStringLiteral("Sunday")));
        QVERIFY(services.addScripture(services.openId(), QStringLiteral("Acts 8:36")));
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(services.items().value(0).toMap().value("id").toString());
        const auto row = [&](const QString &abbrev) { return rowOf(editor.translations(), abbrev); };
        QVERIFY(editor.setLayout(QStringLiteral("alternating")));
        QVERIFY(editor.chooseTranslation(QStringLiteral("WEB"), true));
        QVERIFY(row("KJV").value("chosen").toBool() && row("WEB").value("chosen").toBool());
        QCOMPARE(services.slidesFor(0).size(), 2);   // KJV's verse, then WEB's
        QCOMPARE(attributionOf(services.slidesFor(0).mid(1)), QStringLiteral("WEB"));

        QVERIFY(editor.setLayout(QStringLiteral("single")));
        QVERIFY(row("KJV").value("chosen").toBool());
        QVERIFY(!row("WEB").value("chosen").toBool());
        QCOMPARE(services.slidesFor(0).size(), 1);

        QVERIFY(editor.chooseTranslation(QStringLiteral("WEB"), true));
        QVERIFY(row("WEB").value("chosen").toBool());
        QVERIFY(!row("KJV").value("chosen").toBool());
        QCOMPARE(attributionOf(services.slidesFor(0)), QStringLiteral("WEB"));
    }

    // #253: a body-less reading (from a service file) shows its title as its reference, so the
    // editor offers that reference to edit, not an empty field.
    void thePassageEditorEditsABodylessReadingsReference()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36"), {}, /*bodyless*/ true);
        const QString id = services.items().value(0).toMap().value("id").toString();
        PassageEditor editor(&songs, &services, &bibles);
        editor.setItemId(id);
        QCOMPARE(editor.reference(), QStringLiteral("Acts 8:36"));

        // Applying the reference it already shows changes nothing.
        QVERIFY(editor.setReference(QStringLiteral(" Acts 8:36 ")));
        QVERIFY(services.reading(QUuid::fromString(id))->item().body.isEmpty());

        QVERIFY(editor.setReference(QStringLiteral("Acts 8:36-38")));
        QCOMPARE(editor.reference(), QStringLiteral("Acts 8:36-38"));
        QCOMPARE(editor.title(), QStringLiteral("Acts 8:36–38"));

        // A new title on a body-less reading is a new reference: the field shows it.
        openReading(songs, services, QStringLiteral("John 3:16"), {}, /*bodyless*/ true);
        QSignalSpy reset(&editor, &SlideSession::fieldsReset);
        Service stored = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        editor.setItemId(stored.items.value(0).id.toString(QUuid::WithoutBraces));
        QCOMPARE(editor.reference(), QStringLiteral("John 3:16"));
        reset.clear();
        stored.items[0].title = QStringLiteral("John 3:17");
        QVERIFY(ServiceStore(*songs.library()).save(stored).ok);
        QVERIFY(services.openService(services.openId()));
        QCOMPARE(editor.reference(), QStringLiteral("John 3:17"));
        QCOMPARE(reset.count(), 1);

        // A reading with a body keeps its reference through a new title: no reset, which would
        // mark a typed reference "changed elsewhere". The title says it changed on its own, so
        // the reading's name in Reflow and the slide strip follows it (#256).
        openReading(songs, services, QStringLiteral("John 3:18"));
        stored = *ServiceStore(*songs.library()).load(QUuid::fromString(services.openId()));
        editor.setItemId(stored.items.value(0).id.toString(QUuid::WithoutBraces));
        QSignalSpy retitled(&editor, &SlideSession::titleChanged);
        reset.clear();
        stored.items[0].title = QStringLiteral("Gospel Reading");
        QVERIFY(ServiceStore(*songs.library()).save(stored).ok);
        QVERIFY(services.openService(services.openId()));
        QCOMPARE(editor.title(), QStringLiteral("Gospel Reading"));
        QCOMPARE(retitled.count(), 1);
        QCOMPARE(editor.reference(), QStringLiteral("John 3:18"));
        QCOMPARE(reset.count(), 0);

        // A reload that leaves the title as it was doesn't say it changed.
        retitled.clear();
        QSignalSpy reloaded(&editor, &SlideSession::changed);
        QVERIFY(services.openService(services.openId()));
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(retitled.count(), 0);
        QCOMPARE(reset.count(), 0);
    }

    // A default translation the bundle hasn't got falls back to the fallback, and says so.
    void aDefaultThatCantShowFallsBack()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        BibleTranslation pasted;
        pasted.abbrev = QStringLiteral("NIV");
        pasted.name = QStringLiteral("Pasted");
        pasted.source = QStringLiteral("pasted");
        pasted.licenseBasis = QStringLiteral("quotation_limits");
        pasted.attributionShort = QStringLiteral("NIV");
        QVERIFY(TranslationStore(*songs.library()).save(pasted).ok);
        QVERIFY(bibles.setDefaultTranslation("NIV"));
        openReading(songs, services, QStringLiteral("Acts 8:36"));

        const Content content = services.slidesFor(0).value(0).toMap().value("content").value<Content>();
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("BSB"));
        QVERIFY2(itemWarnings(services).contains("BSB"), qPrintable(itemWarnings(services)));
    }

    // Without the bundled Bibles a reading has no slides and says why; the service still opens.
    void withoutTheBiblesAReadingSaysWhy()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, m_dir.filePath("nowhere/bibles.sqlite"));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        QVERIFY(services.slidesFor(0).isEmpty());
        QVERIFY2(itemWarnings(services).contains("missing"), qPrintable(itemWarnings(services)));
    }

    void openingALibraryRegistersTheBundledTranslations()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(newLibrary()));
        QCOMPARE(bibles.translations().size(), 2);
        const QVariantMap kjv = entry(bibles, "KJV");
        QCOMPARE(kjv.value("bundled").toBool(), true);
        QCOMPARE(kjv.value("name").toString(), QStringLiteral("KJV Test Bible"));
        QVERIFY(!kjv.value("source").toString().isEmpty());
        QVERIFY(!kjv.value("status").toString().isEmpty());
        QVERIFY(bibles.status().isEmpty());
        QCOMPARE(TranslationStore(*songs.library()).list().size(), 2);
    }

    void missingBundledBiblesAreReportedAndTheAppGoesOn()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, m_dir.filePath("nowhere/bibles.sqlite"));
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(bibles.translations().isEmpty());
        QVERIFY2(bibles.status().contains("missing"), qPrintable(bibles.status()));
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
    }

    void theDefaultAndFallbackAreKeptInTheLibrary()
    {
        const QString folder = newLibrary();
        const QString path = buildBibles({"KJV", "BSB", "WEB"});
        {
            SongLibrary songs;
            BibleLibrary bibles(&songs, path);
            QVERIFY(songs.openLibrary(folder));
            QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
            QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("BSB"));
            QSignalSpy changed(&bibles, &BibleLibrary::changed);
            QVERIFY(bibles.setDefaultTranslation("WEB"));
            QVERIFY(bibles.setFallbackTranslation("KJV"));
            QVERIFY(changed.size() >= 2);
            QVERIFY(!bibles.setDefaultTranslation("NIV"));
            QVERIFY(!bibles.status().isEmpty());
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, path);
        QVERIFY(songs.openLibrary(folder));
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("WEB"));
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("KJV"));
    }

    // #611. The app doesn't treat a choice that it can't read as a choice that was never made. A new pick
    // replaces only the choice that it is for.
    void unreadChoicesSayWhyAndANewPickReplacesOne()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        QVERIFY(songs.openLibrary(newLibrary()));
        QCOMPARE(bibles.status(), QString());   // never chosen
        QVERIFY(bibles.setDefaultTranslation("WEB"));
        QVERIFY(bibles.setFallbackTranslation("KJV"));
        UnreadableTable settings(songs.library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("default translation couldn't be read"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("fallback translation couldn't be read"));
        bibles.setBiblesPath(bibles.biblesPath());   // reads them again
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("BSB"));
        QCOMPARE(bibles.translations().size(), 3);
        QVERIFY2(bibles.status().contains("default translation couldn't be read"), qPrintable(bibles.status()));

        QVERIFY(settings.restore());
        QCOMPARE(songs.library()->setting(TranslationStore::kDefaultSetting), QStringLiteral("WEB"));
        QVERIFY(bibles.setDefaultTranslation("KJV"));   // what stood in for it is a pick too
        QCOMPARE(songs.library()->setting(TranslationStore::kDefaultSetting), QStringLiteral("KJV"));
        QCOMPARE(songs.library()->setting(TranslationStore::kFallbackSetting), QStringLiteral("KJV"));
        QVERIFY2(bibles.status().contains("fallback translation couldn't be read"), qPrintable(bibles.status()));
        QVERIFY(bibles.setFallbackTranslation("WEB"));
        QCOMPARE(bibles.status(), QString());
    }

    // #611. The retry changes what the next reading shows, but not the live reading. The live reading also stays
    // the same after a song edit made between the end of the lock and the retry.
    void aBusyReadOfTheChoicesIsTriedAgainAndLeavesTheLiveReading()
    {
        const QString folder = newLibrary();
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        QVERIFY(bibles.setDefaultTranslation("WEB"));
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        QVERIFY(useRollbackJournal(*songs.library()));
        {
            OtherProgram other(folder);
            QVERIFY(other.holdExclusiveLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("default translation couldn't be read.*in use"));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("fallback translation couldn't be read.*in use"));
            bibles.setBiblesPath(bibles.biblesPath());
            QVERIFY2(bibles.status().contains("default translation couldn't be read"), qPrintable(bibles.status()));
        }
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
        QVERIFY(services.goLive(0));
        const auto attribution = [&] { return live.content().regions.value("attribution").text; };
        QCOMPARE(attribution(), QStringLiteral("KJV"));
        emit songs.storedSongsChanged();   // as a song edit does
        QCOMPARE(attribution(), QStringLiteral("KJV"));

        QTRY_COMPARE(bibles.defaultTranslation(), QStringLiteral("WEB"));
        QCOMPARE(bibles.status(), QString());
        QCOMPARE(bibles.translations().size(), 3);
        QCOMPARE(attribution(), QStringLiteral("KJV"));
        const QString id = services.openId();
        live.clearService();
        QVERIFY(services.openService(id));
        QVERIFY(services.goLive(0));
        QCOMPARE(attribution(), QStringLiteral("WEB"));
    }

    // #611 review. The retry renders the service again, but a live song stays as it is too, though another
    // program changed it since it went live.
    void aLateReadOfTheChoicesLeavesALiveSong()
    {
        const QString folder = newLibrary();
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(folder));
        QVERIFY(bibles.setDefaultTranslation("WEB"));
        QVERIFY(songs.createFromPaste("Joy", "Verse 1\nJoy to the world\n"));
        QVERIFY(services.createService("Sunday"));
        QVERIFY(services.addSong(songs.selectedId()));
        QVERIFY(useRollbackJournal(*songs.library()));
        {
            OtherProgram other(folder);
            QVERIFY(other.holdExclusiveLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("default translation couldn't be read.*in use"));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("fallback translation couldn't be read.*in use"));
            bibles.disconnect(&services);   // so that the service isn't rendered while its songs can't be read
            bibles.setBiblesPath(bibles.biblesPath());
        }
        services.followBibles(&bibles);
        QVERIFY(services.goLive(0));
        std::optional<Song> song = songs.loadSong(QUuid::fromString(songs.selectedId()));
        QVERIFY(song);
        song->groups[0].slides[0] = QStringLiteral("Changed outside");
        QVERIFY(SongStore(*songs.library()).saveAlone(*song, Library::Transaction::Lock::Wait).ok);
        QTRY_COMPARE(bibles.defaultTranslation(), QStringLiteral("WEB"));
        QCOMPARE(live.content().regions.value("main").text, QStringLiteral("Joy to the world"));
        emit songs.storedSongsChanged();   // an edit of the song still reaches it
        QCOMPARE(live.content().regions.value("main").text, QStringLiteral("Changed outside"));
    }

    void withNoLibraryNothingIsListedOrChanged()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV"}));
        QVERIFY(bibles.translations().isEmpty());
        QVERIFY(!bibles.setDefaultTranslation("KJV"));
    }

    // A library registered BSB under an earlier build; this one's bundle has no BSB. It's
    // listed as missing, isn't offered, and can't be chosen.
    void aBundledTranslationMissingFromThisBuildCantBeChosen()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
            QVERIFY(songs.openLibrary(folder));
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "WEB"}));
        QVERIFY(songs.openLibrary(folder));
        QCOMPARE(entry(bibles, "BSB").value("ready").toBool(), false);
        QCOMPARE(entry(bibles, "KJV").value("ready").toBool(), true);
        // Still the church's choice, but the page says it isn't there.
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("BSB"));
        QVERIFY2(bibles.status().contains("fallback"), qPrintable(bibles.status()));
        QVERIFY(!bibles.setFallbackTranslation("BSB"));
        QVERIFY(!bibles.setDefaultTranslation("BSB"));
        QVERIFY2(bibles.status().contains("BSB"), qPrintable(bibles.status()));
        QVERIFY(bibles.setFallbackTranslation("WEB"));
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("WEB"));
    }

    void aDefaultMissingFromThisBuildIsReported()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(bibles.setDefaultTranslation("WEB"));
            QVERIFY(bibles.status().isEmpty());
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(folder));
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("WEB"));
        QVERIFY2(bibles.status().contains("default") && bibles.status().contains("WEB"), qPrintable(bibles.status()));
    }

    void twoSkippedBundledTranslationsAreNamedTogether()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            for (const char *abbrev : {"BSB", "WEB"}) {
                BibleTranslation mine;
                mine.abbrev = QString::fromLatin1(abbrev);
                mine.name = QStringLiteral("The church's own");
                mine.source = QStringLiteral("pasted");
                mine.licenseBasis = QStringLiteral("quotation_limits");
                mine.attributionShort = mine.abbrev;
                QVERIFY(TranslationStore(*songs.library()).save(mine).ok);
            }
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        QVERIFY(songs.openLibrary(folder));
        QVERIFY2(bibles.status().contains("BSB, WEB weren't added"), qPrintable(bibles.status()));
    }

    void aBundledTranslationSkippedForTheChurchsOwnIsNamed()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            BibleTranslation mine;
            mine.abbrev = QStringLiteral("BSB");
            mine.name = QStringLiteral("The church's own");
            mine.source = QStringLiteral("pasted");
            mine.licenseBasis = QStringLiteral("quotation_limits");
            mine.attributionShort = QStringLiteral("BSB");
            QVERIFY(TranslationStore(*songs.library()).save(mine).ok);
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(folder));
        QVERIFY2(bibles.status().contains("BSB"), qPrintable(bibles.status()));
        QCOMPARE(entry(bibles, "KJV").value("bundled").toBool(), true);
        QCOMPARE(entry(bibles, "BSB").value("bundled").toBool(), false);
    }

    // #209: side by side from the bundled Bibles. The WEB-shaped fixture has the Romans
    // doxology at 14:24-26 and only a footnote at 16:25; it pairs with the KJV's 16:25-27.
    void sideBySidePairsTheMovedDoxology()
    {
        ScriptureExpander expander(BibleTexts{buildBiblesFrom({
            {"KJV", "romans_standard_usfx.xml"}, {"WEB", "romans_moved_usfx.xml"}})});
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.body = QStringLiteral("Romans 16:24-27");
        const TemplateSet templates = templateSet({});
        const auto columns = [](const ScriptureExpansion &e, const QString &region) {
            QStringList texts;
            for (const Group &g : e.song->groups)
                texts << g.regionText.value(region);
            return texts.join(' ');
        };
        // The item with its passage set to `layout` and `translations`, as the Reading tab sets it.
        const auto showing = [](ServiceItem shown, PassageLayout layout, const QStringList &translations) {
            itempassage::setLayout(shown.passage, layout);
            itempassage::setTranslations(shown.passage, translations);
            return shown;
        };

        const ScriptureExpansion e =
            expander.expand(showing(item, PassageLayout::SideBySide, {"KJV", "WEB"}), nullptr, templates, kWide, {});
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.song->defaultTemplate, builtInSideBySideScriptureTemplateId());
        const QString web = columns(e, "main_2");
        for (const char *verse : {"24</font> Web sixteen twenty-four.", "25</font> Web doxology one.",
                                  "26</font> Web doxology two.", "27</font> Web doxology three."})
            QVERIFY2(web.contains(QLatin1String(verse)), qPrintable(web));
        QVERIFY2(columns(e, "main").contains("27</font> Std doxology three."), qPrintable(columns(e, "main")));

        // liveItem draws both columns and both attributions.
        const LiveItem live = liveItem(item, e.song, templates, {});
        QVERIFY(!live.slides.isEmpty());
        const Content content = live.slides[0].content.value_or(Content{});
        QCOMPARE(content.regions.value("main_2").text, e.song->groups[0].regionText.value("main_2"));
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QCOMPARE(content.regions.value("attribution_2").text, QStringLiteral("WEB"));

        // The layout and the translations are part of what's kept.
        const ScriptureExpansion single = expander.expand(item, nullptr, templates, kWide, {});
        QVERIFY(single.song);
        QCOMPARE(single.song->defaultTemplate, builtInScriptureTemplateId());
        QCOMPARE(columns(single, "main_2").trimmed(), QString());
        const ScriptureExpansion swapped =
            expander.expand(showing(item, PassageLayout::SideBySide, {"WEB", "KJV"}), nullptr, templates, kWide, {});
        QVERIFY(swapped.song);
        QVERIFY(columns(swapped, "main").contains("Web doxology one."));
        const ScriptureExpansion alternating =
            expander.expand(showing(item, PassageLayout::Alternating, {"KJV", "WEB"}), nullptr, templates, kWide, {});
        QVERIFY(alternating.song);
        QVERIFY(alternating.song->groups.last().label.endsWith("(WEB)"));

        // Review round 1: the layout alone is part of what's kept. With the template fixed by
        // an override and the same translations, side by side and alternating differ.
        ServiceItem fixed = item;
        fixed.overrides = QJsonObject{
            {"template", builtInSideBySideScriptureTemplateId().toString(QUuid::WithoutBraces)}};
        const ScriptureExpansion pairedUp =
            expander.expand(showing(fixed, PassageLayout::SideBySide, {"KJV", "WEB"}), nullptr, templates, kWide, {});
        const ScriptureExpansion takingTurns =
            expander.expand(showing(fixed, PassageLayout::Alternating, {"KJV", "WEB"}), nullptr, templates, kWide, {});
        QVERIFY(pairedUp.song && takingTurns.song);
        QVERIFY(!columns(pairedUp, "main_2").trimmed().isEmpty());
        QCOMPARE(columns(takingTurns, "main_2").trimmed(), QString());
        QVERIFY(takingTurns.song->groups.last().label.endsWith("(WEB)"));
    }

    // Review #231 round 5: side by side with only one translation shows across the whole
    // screen in the single template, so it's split for that, not for half-width columns.
    void sideBySideWithOneTranslationIsSplitForTheWholeScreen()
    {
        ScriptureExpander expander(BibleTexts{buildBiblesFrom({{"KJV", "romans_standard_usfx.xml"}})});
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.body = QStringLiteral("Romans 16:24-27");
        TemplateSet templates = templateSet({});
        // Columns whose text is so large that each verse needs a slide of its own.
        for (TextRegion &r : templates[builtInSideBySideScriptureTemplateId()].regions) {
            if (r.id.startsWith(QLatin1String("main")))
                r.style.maxSize = r.style.minSize = 0.3;
        }
        const ScriptureExpansion single = expander.expand(item, nullptr, templates, kWide, {});
        QVERIFY(single.song);

        itempassage::setLayout(item.passage, PassageLayout::SideBySide);   // and the church's default only
        const ScriptureExpansion e = expander.expand(item, nullptr, templates, kWide, {});
        QVERIFY(e.song);
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.song->defaultTemplate, builtInScriptureTemplateId());
        QCOMPARE(e.song->groups, single.song->groups);
    }

    // #509: ScriptureExpander splits a reading for the audience output's shape. Text sizes are
    // fractions of the height, so a narrower screen fits fewer words on a line and needs more slides.
    void aReadingIsSplitForTheAudiencesShape()
    {
        ScriptureExpander expander(BibleTexts{buildBiblesFrom({{"KJV", "romans_standard_usfx.xml"}})});
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.body = QStringLiteral("Romans 16:24-27");
        TemplateSet templates = templateSet({});
        templates[builtInScriptureTemplateId()].region("main")->style.maxSize = 0.16;
        templates[builtInScriptureTemplateId()].region("main")->style.minSize = 0.16;
        const auto slides = [&](QSize outputSize) {
            const ScriptureExpansion e = expander.expand(item, nullptr, templates, outputSize, {});
            return e.song ? e.song->groups.size() : 0;
        };

        const qsizetype wide = slides(kWide);
        QVERIFY(wide > 0);
        const qsizetype narrow = slides(QSize(1440, 1080));
        QVERIFY2(narrow > wide, qPrintable(QStringLiteral("4:3 %1, 16:9 %2").arg(narrow).arg(wide)));
        QCOMPARE(slides(kWide), wide);   // kept by size, not mixed up with the 4:3 one
    }
};

QTEST_MAIN(BibleLibraryTest)
#include "tst_biblelibrary.moc"
