#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "live/recovery.h"
#include "service/servicestore.h"
#include "scripture/biblelibrary.h"
#include "scripture/bundledsource.h"
#include "scripture/scriptureexpander.h"
#include "scripture/translationstore.h"
#include "scripture/usfx.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QVariantMap entry(const BibleLibrary &bibles, const QString &abbrev)
{
    for (const QVariant &t : bibles.translations())
        if (t.toMap().value("abbrev").toString() == abbrev)
            return t.toMap();
    return {};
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
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("build"));
            db.setDatabaseName(path);
            if (!db.open())
                return {};
            for (const auto &[abbrev, fixture] : translations) {
                QFile f(QStringLiteral(FIXTURES_DIR "/scripture/") + fixture);
                if (!f.open(QIODevice::ReadOnly))
                    return {};
                const UsfxImport imported = importUsfx(f);
                const BundledTranslation t{abbrev, abbrev + QStringLiteral(" Test Bible"), QStringLiteral("public_domain"),
                                           abbrev, QString(), QStringLiteral("test_usfx.xml")};
                if (!writeBundledTranslation(db, t, imported).isEmpty())
                    return {};
            }
        }
        QSqlDatabase::removeDatabase(QStringLiteral("build"));
        return path;
    }

    QString newLibrary() { return m_dir.filePath(QStringLiteral("library-%1").arg(++m_libraries)); }

    // Saves a service holding one scripture item for `reference` and opens it in `services`.
    static void openReading(SongLibrary &songs, ServiceList &services, const QString &reference,
                            const QJsonObject &overrides = {})
    {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.title = QStringLiteral("Scripture Reading: %1").arg(reference);
        item.body = reference;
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

        live.show(liveSong(song, {}, templateSet({})), 0);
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
    // the whole service (20 items, 10 long songs here). The time is Next's own: the frame
    // with the next item waits for it (tst_outputs' nextPastAKeptItemReachesTheOutputQuickly
    // measures the frame for a kept song). The median, so a loaded runner's slow round
    // doesn't count.
    void nextPastAFrozenReadingIsQuick()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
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

        const QStringList translations = {"BSB", "WEB", "KJV"};
        QList<double> times;
        for (int round = 0; round < 6; ++round) {
            QVERIFY(services.goLive(0, -1));
            QVERIFY(bibles.setDefaultTranslation(translations[round % 3]));   // freezes the reading
            const QString shown = live.content().regions.value("attribution").text;
            QElapsedTimer t;
            t.start();
            QVERIFY(live.next());   // past the frozen reading
            times << t.nsecsElapsed() / 1e6;
            QVERIFY(live.previous());   // back to it, in the new translation
            QCOMPARE(live.content().regions.value("attribution").text, translations[round % 3]);
            QVERIFY(shown != translations[round % 3]);
        }
        qInfo() << "Next past a frozen reading, ms:" << times;
        std::sort(times.begin(), times.end());
        QVERIFY2(times[times.size() / 2] < 20, qPrintable(QString::number(times[times.size() / 2])));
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
        QVERIFY(TranslationStore(*songs.library()).setDefaultTranslation("NIV").ok);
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
        ScriptureExpander expander(buildBiblesFrom({
            {"KJV", "romans_standard_usfx.xml"}, {"WEB", "romans_moved_usfx.xml"}}));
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

        const ScriptureExpansion e =
            expander.expand(item, nullptr, templates, {ScriptureLayout::SideBySide, {"KJV", "WEB"}});
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.song->defaultTemplate, builtInSideBySideScriptureTemplateId());
        const QString web = columns(e, "main_2");
        for (const char *verse : {"24</font> Web sixteen twenty-four.", "25</font> Web doxology one.",
                                  "26</font> Web doxology two.", "27</font> Web doxology three."})
            QVERIFY2(web.contains(QLatin1String(verse)), qPrintable(web));
        QVERIFY2(columns(e, "main").contains("27</font> Std doxology three."), qPrintable(columns(e, "main")));

        // liveItem draws both columns and both attributions.
        const LiveItem live = liveItem(item, e.song, templates);
        QVERIFY(!live.slides.isEmpty());
        const Content content = live.slides[0].content.value_or(Content{});
        QCOMPARE(content.regions.value("main_2").text, e.song->groups[0].regionText.value("main_2"));
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QCOMPARE(content.regions.value("attribution_2").text, QStringLiteral("WEB"));

        // The layout and the translations are part of what's kept.
        const ScriptureExpansion single = expander.expand(item, nullptr, templates);
        QVERIFY(single.song);
        QCOMPARE(single.song->defaultTemplate, builtInScriptureTemplateId());
        QCOMPARE(columns(single, "main_2").trimmed(), QString());
        const ScriptureExpansion swapped =
            expander.expand(item, nullptr, templates, {ScriptureLayout::SideBySide, {"WEB", "KJV"}});
        QVERIFY(swapped.song);
        QVERIFY(columns(swapped, "main").contains("Web doxology one."));
        const ScriptureExpansion alternating =
            expander.expand(item, nullptr, templates, {ScriptureLayout::Alternating, {"KJV", "WEB"}});
        QVERIFY(alternating.song);
        QVERIFY(alternating.song->groups.last().label.endsWith("(WEB)"));

        // Review round 1: the layout alone is part of what's kept. With the template fixed by
        // an override and the same translations, side by side and alternating differ.
        ServiceItem fixed = item;
        fixed.overrides = QJsonObject{
            {"template", builtInSideBySideScriptureTemplateId().toString(QUuid::WithoutBraces)}};
        const ScriptureExpansion pairedUp =
            expander.expand(fixed, nullptr, templates, {ScriptureLayout::SideBySide, {"KJV", "WEB"}});
        const ScriptureExpansion takingTurns =
            expander.expand(fixed, nullptr, templates, {ScriptureLayout::Alternating, {"KJV", "WEB"}});
        QVERIFY(pairedUp.song && takingTurns.song);
        QVERIFY(!columns(pairedUp, "main_2").trimmed().isEmpty());
        QCOMPARE(columns(takingTurns, "main_2").trimmed(), QString());
        QVERIFY(takingTurns.song->groups.last().label.endsWith("(WEB)"));
    }
};

QTEST_MAIN(BibleLibraryTest)
#include "tst_biblelibrary.moc"
