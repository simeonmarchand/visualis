#include "testbibles.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "live/recovery.h"
#include "scripture/biblelibrary.h"
#include "scripture/itempassage.h"
#include "scripture/passagelookup.h"
#include "scripture/translationstore.h"
#include "service/servicestore.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

// A passage the operator looks up and takes live without adding it to a service (#416).
class PassageLookupTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_libraries = 0;

    // A bibles.sqlite that holds the tiny synthetic fixture as each of `abbrevs`.
    QString buildBibles(const QStringList &abbrevs)
    {
        return writeTestBiblesFrom(m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries)),
                                   QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"), abbrevs);
    }

    QString newLibrary() { return m_dir.filePath(QStringLiteral("library-%1").arg(++m_libraries)); }

    // Everything a lookup works with. Each test opens the library, and a service when it needs one.
    struct App {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles;
        ServiceList services;
        PassageLookup lookup;

        App(const QString &biblesPath)
            : bibles(&songs, biblesPath), services(&songs, &live), lookup(&services, &live, &bibles)
        {
            services.followBibles(&bibles);
        }
    };

private slots:
    void init() { QSettings().remove(QStringLiteral("scripture/lookupHistory")); }

    // A looked-up passage goes live from its first slide in the church's default translation,
    // with its reference and attribution. Nothing is added to the open service.
    void aPassageGoesLiveWithoutJoiningTheService()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));

        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));

        QVERIFY(app.live.hasSlide());
        QCOMPARE(app.live.slideIndex(), 0);
        const Content content = app.live.content();
        QCOMPARE(content.regions.value("reference").text, QStringLiteral("Acts 8:36–38"));
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QVERIFY(content.regions.value("main").text.contains(QStringLiteral("A verse.")));
        QVERIFY(app.services.items().isEmpty());
        // It came from no service, so the sidebar doesn't mark the open service live.
        QCOMPARE(app.live.liveServiceIdString(), QString());
        QCOMPARE(app.live.itemIndex(), -1);
    }

    // Next at the passage's last slide stays there, as it does for a library song. The service
    // the operator is running doesn't start in the middle of the reading.
    void nextStopsAtThePassagesEnd()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
        const QString itemId = app.live.itemIdString();
        QVERIFY(app.live.goToSlide(app.live.slideCount() - 1));

        QVERIFY(!app.live.next());
        QCOMPARE(app.live.itemIdString(), itemId);
        QCOMPARE(app.live.endText(), QStringLiteral("(end of reading)"));
    }

    // A reference that can't be read is refused with a reason, and what's live stays.
    void anUnreadableReferenceChangesNothingLive()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        const LiveItem shown = app.live.item();
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);

        QVERIFY(!app.lookup.show(QStringLiteral("Hezekiah 3:1")));
        QCOMPARE(app.live.item(), shown);
        QCOMPARE(reported.size(), 1);
        const QString why = reported.first().first().toString();
        QVERIFY2(why.startsWith(QStringLiteral("Nothing was shown")), qPrintable(why));

        // A lookup that goes live with nothing to say clears it, so it isn't read as about
        // the new passage (review).
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:37")));
        QCOMPARE(reported.size(), 2);
        QCOMPARE(reported.last().first().toString(), QString());
    }

    // A reference that reads but has no text in the translation, such as a verse past the
    // chapter's end, is refused the same way. Going live with no slide would blank the screen.
    void aPassageWithNoTextChangesNothingLive()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        const LiveItem shown = app.live.item();
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);

        QVERIFY(!app.lookup.show(QStringLiteral("Ps 1:9")));
        QCOMPARE(app.live.item(), shown);
        QVERIFY(app.live.hasSlide());
        QCOMPARE(reported.size(), 1);
        const QString why = reported.first().first().toString();
        QVERIFY2(why.startsWith(QStringLiteral("Nothing was shown")), qPrintable(why));
        QCOMPARE(app.lookup.history().size(), 1);
    }

    // A lookup's warnings, here the fallback, are reported with it. A reading in a service
    // keeps its warnings on its item, and a looked-up passage has no item.
    void whatALookupWarnsAboutIsReported()
    {
        App fresh(buildBibles({"KJV", "BSB"}));
        QVERIFY(fresh.songs.openLibrary(newLibrary()));
        BibleTranslation pasted;
        pasted.abbrev = QStringLiteral("NIV");
        pasted.name = QStringLiteral("Pasted");
        pasted.source = QStringLiteral("pasted");
        pasted.licenseBasis = QStringLiteral("quotation_limits");
        pasted.attributionShort = QStringLiteral("NIV");
        QVERIFY(TranslationStore(*fresh.songs.library()).save(pasted).ok);
        QVERIFY(fresh.bibles.setDefaultTranslation("NIV"));
        QSignalSpy reported(&fresh.lookup, &PassageLookup::reported);
        QVERIFY(fresh.lookup.show(QStringLiteral("Acts 8:36")));
        QCOMPARE(fresh.live.content().regions.value("attribution").text, QStringLiteral("BSB"));
        QCOMPARE(reported.size(), 1);
        const QString warning = reported.first().first().toString();
        QVERIFY2(warning.contains(QStringLiteral("shows in BSB")), qPrintable(warning));
    }

    // Show mode lists the looked-up passage, as it lists a library song, until the operator
    // picks a service item or a library song, or until a service item goes live. A tile takes
    // its slide live.
    void showModeListsThePassageUntilSomethingElseIsPicked()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(!app.lookup.shown());

        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
        QVERIFY(app.lookup.shown());
        QCOMPARE(app.services.showSource(), ServiceList::ShowSource::Passage);   // the service grid steps aside
        QCOMPARE(app.lookup.title(), QStringLiteral("Acts 8:36–38"));
        QCOMPARE(app.lookup.slides().size(), app.live.slideCount());
        QCOMPARE(app.lookup.itemId(), app.live.itemIdString());

        app.live.clearAll();
        QVERIFY(app.lookup.goLive(0));
        QVERIFY(!app.live.textCleared());
        QCOMPARE(app.live.itemIdString(), app.lookup.itemId());
        QVERIFY(!app.lookup.goLive(app.live.slideCount()));   // no such slide: nothing changes
        QCOMPARE(app.live.itemIdString(), app.lookup.itemId());

        app.services.select(0);
        QVERIFY(!app.lookup.shown());
        QVERIFY(!app.lookup.goLive(0));

        // When a service item goes live, its slides come back into view.
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        QVERIFY(app.services.goLive(0));
        QVERIFY(!app.lookup.shown());

        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(app.songs.saveSong(song).ok);
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        app.songs.select(song.id.toString(QUuid::WithoutBraces));   // as the song list picks one
        app.services.showLibrarySong();
        QVERIFY(!app.lookup.shown());
        QCOMPARE(app.services.showSource(), ServiceList::ShowSource::LibrarySong);
        // The operator picks the already-picked song again.
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        app.services.showLibrarySong();
        QVERIFY(!app.lookup.shown());
    }

    // Review: a library song still picked from earlier replaces the passage only when the
    // operator picks it. It doesn't replace the passage when the library reports a change, such
    // as a saved song or an edited template.
    void aLibraryChangeKeepsThePassageShown()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(app.songs.saveSong(song).ok);
        app.songs.select(song.id.toString(QUuid::WithoutBraces));
        app.services.showLibrarySong();
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));

        song.title = QStringLiteral("Joy to the World (Isaac Watts)");
        QVERIFY(app.songs.saveSong(song).ok);
        QVERIFY(app.lookup.shown());
        QCOMPARE(app.services.showSource(), ServiceList::ShowSource::Passage);
    }

    // Review: a new default translation changes the previews of a listed passage that isn't
    // live, and a tile takes the new translation live. While the passage is live, its tiles are
    // the slides on screen, as a service reading's are, so a tile never sends another verse.
    void theListedPassageFollowsANewDefaultTranslation()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
        const auto attribution = [](const QVariantList &slides) {
            return slides.value(0).toMap().value("content").value<Content>().regions.value("attribution").text;
        };
        QCOMPARE(attribution(app.lookup.slides()), QStringLiteral("KJV"));
        QSignalSpy changed(&app.lookup, &PassageLookup::changed);

        QVERIFY(app.bibles.setDefaultTranslation("BSB"));

        // Live: the tiles stay what's on screen, and the grid isn't read again for them.
        QCOMPARE(changed.size(), 0);
        QCOMPARE(attribution(app.lookup.slides()), QStringLiteral("KJV"));
        QCOMPARE(app.live.content().regions.value("attribution").text, QStringLiteral("KJV"));

        // Another item takes the screen: the previews follow the church's translation.
        changed.clear();
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(app.songs.saveSong(song).ok);
        QVERIFY(app.live.show(liveSong(song, {}, app.songs.templates(), app.songs.ccliLicense())));
        QVERIFY(!changed.isEmpty());   // so a grid bound to slides reads them again
        QCOMPARE(attribution(app.lookup.slides()), QStringLiteral("BSB"));
        QVERIFY(app.lookup.goLive(0));
        QCOMPARE(app.live.content().regions.value("attribution").text, QStringLiteral("BSB"));
        QCOMPARE(attribution(app.lookup.slides()), QStringLiteral("BSB"));
    }

    // Review: after a crash without the Bibles, the listed live passage still has its slides.
    void theLivePassageIsListedWithoutTheBibles()
    {
        const QString library = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        const QString bibles = buildBibles({"KJV"});
        {
            App app(bibles);
            QVERIFY(app.songs.openLibrary(library));
            Recovery recovery;
            recovery.start(journal, &app.live);
            QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
        }   // no finish(): the process died

        App app(m_dir.filePath(QStringLiteral("no-bibles.sqlite")));
        QVERIFY(app.songs.openLibrary(library));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &app.live));
        app.services.resumeLive();
        QVERIFY(app.lookup.listLive());
        QCOMPARE(app.lookup.slides().size(), app.live.slideCount());
        QVERIFY(app.live.slideCount() > 0);
    }

    // Review: a lookup's warning is about what's on screen. It is cleared once the passage
    // leaves the screen. A refusal is about an action and stays.
    void aWarningGoesWhenThePassageLeavesTheScreen()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        BibleTranslation pasted;
        pasted.abbrev = QStringLiteral("NIV");
        pasted.name = QStringLiteral("Pasted");
        pasted.source = QStringLiteral("pasted");
        pasted.licenseBasis = QStringLiteral("quotation_limits");
        pasted.attributionShort = QStringLiteral("NIV");
        QVERIFY(TranslationStore(*app.songs.library()).save(pasted).ok);
        QVERIFY(app.bibles.setDefaultTranslation("NIV"));
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(app.songs.saveSong(song).ok);
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);

        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        QCOMPARE(reported.size(), 1);
        QVERIFY(!reported.last().first().toString().isEmpty());
        QVERIFY(app.live.goToSlide(0));   // moving within the passage keeps it
        QCOMPARE(reported.size(), 1);

        QVERIFY(app.live.show(liveSong(song, {}, app.songs.templates(), app.songs.ccliLicense())));
        QCOMPARE(reported.size(), 2);
        QCOMPARE(reported.last().first().toString(), QString());
        QVERIFY(app.live.goToSlide(0));
        QCOMPARE(reported.size(), 2);   // once

        // A refusal stays up when something else goes live.
        QVERIFY(!app.lookup.show(QStringLiteral("Hezekiah 3:1")));
        QCOMPARE(reported.size(), 3);
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));   // live again, with its warning
        QVERIFY(!app.lookup.show(QStringLiteral("Hezekiah 3:1")));   // the refusal replaced the warning
        const int before = reported.size();
        QVERIFY(app.live.show(liveSong(song, {}, app.songs.templates(), app.songs.ccliLicense())));
        QCOMPARE(reported.size(), before);
    }

    // Review: a LiveState refusal that took the banner's place isn't wiped when the passage
    // leaves the screen later.
    void aRefusalFromLiveStateStaysWhenThePassageLeaves()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        BibleTranslation pasted;
        pasted.abbrev = QStringLiteral("NIV");
        pasted.name = QStringLiteral("Pasted");
        pasted.source = QStringLiteral("pasted");
        pasted.licenseBasis = QStringLiteral("quotation_limits");
        pasted.attributionShort = QStringLiteral("NIV");
        QVERIFY(TranslationStore(*app.songs.library()).save(pasted).ok);
        QVERIFY(app.bibles.setDefaultTranslation("NIV"));
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(app.songs.saveSong(song).ok);
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));   // with a warning
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);

        emit app.live.refused(QStringLiteral("too big"));   // the banner shows this now
        QVERIFY(app.live.show(liveSong(song, {}, app.songs.templates(), app.songs.ccliLicense())));
        QCOMPARE(reported.size(), 0);
    }

    // Review: a tile that can't take its slide live says why, as Show does.
    void aFailedTileReportsWhy()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);
        QVERIFY(!app.lookup.goLive(99));
        QCOMPARE(reported.size(), 1);
        QVERIFY(reported.first().first().toString().startsWith(QStringLiteral("Nothing was shown")));
    }

    // Review: the live passage is listed again where the reader is, without going live again
    // from its first slide, after the operator picked a service item to cue it.
    void theLivePassageIsListedAgainWhereItIs()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(!app.lookup.listLive());   // nothing looked up is live
        QVERIFY(app.lookup.show(QStringLiteral("Ps 1:1-2")));
        const QString itemId = app.live.itemIdString();
        app.services.select(0);
        QVERIFY(!app.lookup.shown());

        QVERIFY(app.lookup.listLive());
        QVERIFY(app.lookup.shown());
        QCOMPARE(app.lookup.itemId(), itemId);
        QCOMPARE(app.live.itemIdString(), itemId);
        QCOMPARE(app.lookup.title(), QStringLiteral("Psalm 1:1–2"));
    }

    // Review: Show mode's grid isn't rebuilt (and scrolled to the top) by a service rebuild
    // while the passage stays listed, such as one a song save brings.
    void aServiceRebuildLeavesTheListedPassageAlone()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        QSignalSpy changed(&app.lookup, &PassageLookup::changed);
        QSignalSpy selection(&app.services, &ServiceList::selectionChanged);
        Song song;
        song.title = QStringLiteral("Joy to the World");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        QVERIFY(app.songs.saveSong(song).ok);
        QVERIFY(!selection.isEmpty());   // the rebuild announced itself
        QVERIFY(app.lookup.shown());
        QCOMPARE(changed.size(), 0);

        app.services.select(0);
        QCOMPARE(changed.size(), 1);
    }

    // #637: a passage goes live in the picked translation, and Add keeps it. The church's default doesn't change.
    void aPassageGoesLiveInThePickedTranslation()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36"), QStringLiteral("BSB")));
        QCOMPARE(app.live.content().regions.value("attribution").text, QStringLiteral("BSB"));
        QCOMPARE(app.bibles.defaultTranslation(), QStringLiteral("KJV"));

        QVERIFY(app.lookup.addToService());
        const Service stored = *ServiceStore(*app.songs.library()).load(QUuid::fromString(app.services.openId()));
        QCOMPARE(itempassage::translations(stored.items[0].passage), QStringList{"BSB"});
    }

    // #637: the operator picked that translation, so another one never goes live in its place. The live slide stays.
    void aPickedTranslationWithoutThePassageChangesNothingLive()
    {
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        QFile fixture(QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const UsfxImport whole = importUsfx(fixture);
        UsfxImport psalms = whole;
        psalms.verses.removeIf([](const UsfxVerse &v) { return v.book != QLatin1String("PSA"); });
        QVERIFY(writeTestBibles(path, {{QStringLiteral("KJV"), whole}, {QStringLiteral("BSB"), whole}, {QStringLiteral("WEB"), psalms}}).isEmpty());
        App app(path);
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Ps 1:1"), QStringLiteral("WEB")));
        const LiveItem shown = app.live.item();
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);

        QVERIFY(!app.lookup.show(QStringLiteral("Acts 8:36"), QStringLiteral("WEB")));
        QCOMPARE(app.live.item(), shown);
        QCOMPARE(reported.size(), 1);
        QCOMPARE(reported.first().first().toString(), QStringLiteral("Nothing was shown: WEB doesn't have Acts."));
        QCOMPARE(app.lookup.history().size(), 1);

        // A verse that the translation leaves out is refused too, because its slide would have only the verse number.
        QVERIFY(!app.lookup.show(QStringLiteral("Acts 8:37"), QStringLiteral("BSB")));
        QCOMPARE(app.live.item(), shown);
        QCOMPARE(reported.last().first().toString(), QStringLiteral("Nothing was shown: BSB leaves out Acts 8:37."));
    }

    // #637: the history keeps each passage's translation. The same passage in two translations is two entries.
    void theHistoryKeepsTheTranslation()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36"), QStringLiteral("BSB")));
        QCOMPARE(translationsIn(app.lookup.history()), QStringList({"BSB", "KJV"}));
        QVERIFY(app.lookup.show(QStringLiteral("acts 8:36"), QStringLiteral("KJV")));   // again, moved up
        QCOMPARE(translationsIn(app.lookup.history()), QStringList({"KJV", "BSB"}));

        QVERIFY(app.bibles.setDefaultTranslation(QStringLiteral("BSB")));
        QCOMPARE(translationsIn(app.lookup.history()), QStringList({"KJV", "BSB"}));
    }

    // #637: entries saved before translations were stored use the church's current default.
    void anOldHistoryMeansTheDefaultTranslation()
    {
        QSettings().setValue(QStringLiteral("scripture/lookupHistory"),
                             QVariantList{QVariantMap{{"reference", "Acts 8:36"}, {"query", "Acts 8:36"}},
                                          QVariantMap{{"reference", "Psalm 1:1"}, {"query", "Ps 1:1"}}});
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QCOMPARE(translationsIn(app.lookup.history()), QStringList({"KJV", "KJV"}));
        QSignalSpy changed(&app.lookup, &PassageLookup::historyChanged);
        QVERIFY(app.bibles.setDefaultTranslation(QStringLiteral("BSB")));
        QCOMPARE(translationsIn(app.lookup.history()), QStringList({"BSB", "BSB"}));
        QCOMPARE(changed.size(), 1);

        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36"), QStringLiteral("BSB")));   // the same one, moved up
        QCOMPARE(referencesIn(app.lookup.history()), QStringList({"Acts 8:36", "Psalm 1:1"}));
        // A new lookup keeps its own translation. The old entry still uses the default.
        QVERIFY(app.bibles.setDefaultTranslation(QStringLiteral("KJV")));
        QCOMPARE(translationsIn(app.lookup.history()), QStringList({"BSB", "KJV"}));
    }

    // Review: a stored history that isn't what Visualis writes (another version, a hand edit)
    // shows only the entries that can be looked up, at most 20.
    void aBadStoredHistoryIsFilteredAndCapped()
    {
        QVariantList stored{42, QStringLiteral("Acts 8:36"), QVariantMap{{"reference", ""}, {"query", "Acts 8:36"}},
                            QVariantMap{{"reference", "Acts 8:36"}}};
        for (int i = 0; i < 25; ++i)
            stored << QVariantMap{{"reference", QStringLiteral("Psalm 1:%1").arg(i)}, {"query", QStringLiteral("Ps 1:%1").arg(i)}};
        QSettings().setValue(QStringLiteral("scripture/lookupHistory"), stored);
        App app(buildBibles({"KJV"}));

        const QVariantList history = app.lookup.history();
        QCOMPARE(history.size(), 20);
        QCOMPARE(history.first().toMap().value("reference").toString(), QStringLiteral("Psalm 1:0"));
    }

    // Add puts the listed passage into the open service as a reading, after the selected item.
    void thePassageShownIsAddedToTheService()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("acts 8:36-38")));
        QVERIFY(!app.lookup.addToService());   // no service open

        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Notices"), QStringLiteral("Lunch after")));
        app.services.select(0);
        QVERIFY(app.lookup.show(QStringLiteral("acts 8:36-38")));
        QVERIFY(app.lookup.addToService());
        QCOMPARE(app.services.items().size(), 3);
        QCOMPARE(app.services.items().value(1).toMap().value("title").toString(), QStringLiteral("Acts 8:36–38"));
    }

    // After a crash the passage comes back on screen at its slide without the Bibles, as a
    // reading does. The journal keeps the item and the song it expanded to.
    void aPassageComesBackAfterACrashWithoutTheBibles()
    {
        const QString library = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        Content shown;
        {
            App app(buildBibles({"KJV"}));
            QVERIFY(app.songs.openLibrary(library));
            // Review: with a service open and running, the passage still came from no service.
            QVERIFY(app.services.createService(QStringLiteral("Sunday")));
            QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
            QVERIFY(app.services.goLive(0));
            Recovery recovery;
            recovery.start(journal, &app.live);
            QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
            shown = app.live.content();
        }   // no finish(): the process died

        App app(m_dir.filePath(QStringLiteral("no-bibles.sqlite")));
        QVERIFY(app.songs.openLibrary(library));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &app.live));
        app.services.resumeLive();
        QVERIFY(app.live.hasSlide());
        QCOMPARE(app.live.content(), shown);
        QCOMPARE(app.services.items().size(), 1);   // the welcome; the passage didn't join
        QVERIFY(app.live.fromNoService());
        QCOMPARE(app.live.liveServiceIdString(), QString());
    }

    // Review: with no service running, the passage comes back after a crash too, and no
    // service is opened for it.
    void aPassageComesBackAfterACrashWithNoService()
    {
        const QString library = newLibrary();
        const QString journal = m_dir.filePath(QStringLiteral("journal-%1.json").arg(++m_libraries));
        const QString bibles = buildBibles({"KJV"});
        Content shown;
        {
            App app(bibles);
            QVERIFY(app.songs.openLibrary(library));
            Recovery recovery;
            recovery.start(journal, &app.live);
            QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
            shown = app.live.content();
        }   // no finish(): the process died

        App app(bibles);
        QVERIFY(app.songs.openLibrary(library));
        Recovery recovery;
        QVERIFY(recovery.start(journal, &app.live));
        app.services.resumeLive();
        QCOMPARE(app.live.content(), shown);
        QVERIFY(app.live.fromNoService());
        QCOMPARE(app.services.openId(), QString());
        // Its slides can be listed again, as recovered.
        QVERIFY(app.lookup.listLive());
        QCOMPARE(app.lookup.title(), QStringLiteral("Acts 8:36–38"));
    }

    static QStringList referencesIn(const QVariantList &history)
    {
        QStringList out;
        for (const QVariant &entry : history)
            out << entry.toMap().value("reference").toString();
        return out;
    }

    static QStringList translationsIn(const QVariantList &history)
    {
        QStringList out;
        for (const QVariant &entry : history)
            out << entry.toMap().value("translation").toString();
        return out;
    }

    // The history lists looked-up passages newest first, with each passage once however it
    // was typed. It is kept across launches and holds up to 20.
    void theHistoryKeepsWhatWasLookedUp()
    {
        const QString bibles = buildBibles({"KJV"});
        const QString library = newLibrary();
        {
            App app(bibles);
            QVERIFY(app.songs.openLibrary(library));
            QVERIFY(app.lookup.history().isEmpty());
            QVERIFY(app.lookup.show(QStringLiteral("acts 8:36-38")));
            QVERIFY(app.lookup.show(QStringLiteral("Ps 1:1")));
            QVERIFY(!app.lookup.show(QStringLiteral("Hezekiah 3:1")));
            QCOMPARE(referencesIn(app.lookup.history()), (QStringList{"Psalm 1:1", "Acts 8:36–38"}));
            QCOMPARE(app.lookup.history().value(0).toMap().value("query").toString(), QStringLiteral("Ps 1:1"));

            QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36–38")));   // again, moved up
            QCOMPARE(referencesIn(app.lookup.history()), (QStringList{"Acts 8:36–38", "Psalm 1:1"}));
        }

        App app(bibles);
        QVERIFY(app.songs.openLibrary(library));
        QCOMPARE(referencesIn(app.lookup.history()), (QStringList{"Acts 8:36–38", "Psalm 1:1"}));
        // Look up 21 more passages from the fixture, and the oldest drop off.
        QStringList more;
        for (int from = 36; from <= 40; ++from)
            for (int to = from; to <= 40; ++to)
                more << QStringLiteral("Acts 8:%1-%2").arg(from).arg(to);
        more << "Ps 1:1-2" << "Ps 2:1" << "Ps 2:2" << "Ps 2:1-2" << "Ps 1:2" << "Ps 1:1";
        QCOMPARE(more.size(), 21);
        for (const QString &reference : more)
            QVERIFY2(app.lookup.show(reference), qPrintable(reference));
        const QStringList kept = referencesIn(app.lookup.history());
        QCOMPARE(kept.size(), 20);
        QCOMPARE(kept.first(), QStringLiteral("Psalm 1:1"));
        QCOMPARE(kept.last(), QStringLiteral("Acts 8:36–37"));   // "Acts 8:36" dropped
    }

    // #208: search offers the default translation from API.Bible by its name. Showing the fallback just before the
    // text arrives would show a different translation than the row named.
    void aPassageThatApiBibleHasntSentIsRefused()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        BibleTranslation t{{}, "NXT", "Next Test Bible", "api_bible", R"({"bibleId":"nxt-01"})", "api_terms", "NXT", "Notice", true};
        QVERIFY(TranslationStore(*app.songs.library()).save(t).ok);
        app.bibles.registryChanged();
        QVERIFY(app.bibles.setDefaultTranslation("NXT"));
        QSignalSpy reported(&app.lookup, &PassageLookup::reported);
        QVERIFY(!app.lookup.show("Acts 8:36", "NXT"));
        QVERIFY(!app.live.hasSlide());
        QCOMPARE(reported.takeFirst().first().toString(),
                 QStringLiteral("Nothing was shown: Acts 8 in NXT hasn't been fetched from API.Bible yet."));

        const Verse verse{"ACT", 8, 36, 36, true, "Fetched.", "Fetched."};
        app.bibles.setFetched(std::make_shared<const FetchedChapters>(
            FetchedChapters{{{"nxt-01", "ACT", 8}, {QDateTime::currentDateTimeUtc(), false, {verse}}}}));
        QVERIFY(!app.live.hasSlide());   // arriving text changes nothing on screen
        QVERIFY(app.lookup.show("Acts 8:36", "NXT"));
        QVERIFY(app.live.content().regions.value("main").text.contains("Fetched."));
    }

    // #208: the grid starts from the top when its slides are announced, and API.Bible's chapters arrive at any time.
    void anotherPassagesTextDoesntAnnounceTheSlides()
    {
        App app(buildBibles({"KJV", "BSB"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        BibleTranslation t{{}, "NXT", "Next Test Bible", "api_bible", R"({"bibleId":"nxt-01"})", "api_terms", "NXT", "Notice", true};
        QVERIFY(TranslationStore(*app.songs.library()).save(t).ok);
        app.bibles.registryChanged();
        const auto chapter = [](int number, const QString &text) {
            return std::pair{ChapterId{"nxt-01", "ACT", number},
                             FetchedChapter{QDateTime::currentDateTimeUtc(), false, {Verse{"ACT", number, 1, 1, true, text, text}}}};
        };
        const auto fetch = [&app](const FetchedChapters &chapters) {
            app.bibles.setFetched(std::make_shared<const FetchedChapters>(chapters));
        };
        fetch({chapter(8, "Eight.")});
        // As in the app, ServiceList hears of the new text first.
        PassageLookup lookup(&app.services, &app.live, &app.bibles);
        QVERIFY(lookup.show("Acts 8:1", "NXT"));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(app.services.goLive(0));   // the passage is listed now, and not live
        app.services.showPassage();
        QVERIFY(lookup.shown());
        QVERIFY(app.live.itemIdString() != lookup.itemId());
        QSignalSpy changed(&lookup, &PassageLookup::changed);
        fetch({chapter(8, "Eight."), chapter(9, "Nine.")});
        QCOMPARE(changed.size(), 0);
        fetch({chapter(8, "Eight, revised.")});
        QCOMPARE(changed.size(), 1);
    }
};

QTEST_MAIN(PassageLookupTest)
#include "tst_passagelookup.moc"
