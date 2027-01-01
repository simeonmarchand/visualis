#include "fakeapibible.h"
#include "menuhelpers.h"
#include "operatorharness.h"
#include "otherprogram.h"
#include "testbibles.h"
#include "testbuild.h"
#include "testkeychain.h"

#include "library/globalsearch.h"
#include "library/templatelibrary.h"
#include "template/template.h"
#include "live/cuttext.h"
#include "scripture/apibibles.h"
#include "scripture/biblelibrary.h"
#include "scripture/bundledsource.h"
#include "scripture/itempassage.h"
#include "scripture/passagelookup.h"
#include "scripture/translationstore.h"
#include "scripture/usfx.h"
#include "service/servicestore.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

#include <algorithm>
#include <limits>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// Romans 8:28–39 and Esther 8:9–10 (the Bible's longest verse), KJV (public domain).
const char *kRomans8 = R"(<?xml version="1.0" encoding="utf-8"?>
<usfx><book id="ROM"><id id="ROM">- Test Bible</id>
<c id="8" />
<p style="p"><v id="28" bcv="ROM.8.28" />And we know that all things work together for good to them that love God, to them who are the called according to his purpose.<ve />
<v id="29" bcv="ROM.8.29" />For whom he did foreknow, he also did predestinate to be conformed to the image of his Son, that he might be the firstborn among many brethren.<ve />
<v id="30" bcv="ROM.8.30" />Moreover whom he did predestinate, them he also called: and whom he called, them he also justified: and whom he justified, them he also glorified.<ve />
<v id="31" bcv="ROM.8.31" />What shall we then say to these things? If God be for us, who can be against us?<ve />
<v id="32" bcv="ROM.8.32" />He that spared not his own Son, but delivered him up for us all, how shall he not with him also freely give us all things?<ve />
<v id="33" bcv="ROM.8.33" />Who shall lay any thing to the charge of God's elect? It is God that justifieth.<ve />
<v id="34" bcv="ROM.8.34" />Who is he that condemneth? It is Christ that died, yea rather, that is risen again, who is even at the right hand of God, who also maketh intercession for us.<ve />
<v id="35" bcv="ROM.8.35" />Who shall separate us from the love of Christ? shall tribulation, or distress, or persecution, or famine, or nakedness, or peril, or sword?<ve />
<v id="36" bcv="ROM.8.36" />As it is written, For thy sake we are killed all the day long; we are accounted as sheep for the slaughter.<ve />
<v id="37" bcv="ROM.8.37" />Nay, in all these things we are more than conquerors through him that loved us.<ve />
<v id="38" bcv="ROM.8.38" />For I am persuaded, that neither death, nor life, nor angels, nor principalities, nor powers, nor things present, nor things to come,<ve />
<v id="39" bcv="ROM.8.39" />Nor height, nor depth, nor any other creature, shall be able to separate us from the love of God, which is in Christ Jesus our Lord.<ve /></p>
</book>
<book id="EST"><id id="EST">- Test Bible</id>
<c id="8" />
<p style="p"><v id="9" bcv="EST.8.9" />Then were the king's scribes called at that time in the third month, that is, the month Sivan, on the three and twentieth day thereof; and it was written according to all that Mordecai commanded unto the Jews, and to the lieutenants, and the deputies and rulers of the provinces which are from India unto Ethiopia, an hundred twenty and seven provinces, unto every province according to the writing thereof, and unto every people after their language, and to the Jews according to their writing, and according to their language.<ve />
<v id="10" bcv="EST.8.10" />And he wrote in the king Ahasuerus' name, and sealed it with the king's ring, and sent letters by posts on horseback, and riders on mules, camels, and young dromedaries:<ve /></p>
</book></usfx>
)";

} // namespace

// Readings in the operator window (Phase 4 spec section 6, #206): added from search or the add
// menu, edited in Edit's Reading tab, their slide breaks moved in Reflow.
class ReadingsTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_libraryFolder = m_dir.filePath(QString::number(m_libraries));   // before buildBibles counts on
        // The Romans passage as KJV, BSB and WEB: each translation's slides credit it by name.
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        QVERIFY(bibles);
        const QString path = buildBibles({"KJV", "BSB", "WEB"});
        QVERIFY(!path.isEmpty());
        bibles->setBiblesPath(path);
        QVERIFY(m_services->createService(QStringLiteral("Sunday")));
        QSettings().remove(QStringLiteral("scripture/lookupHistory"));
    }

    void cleanup() { m_engine.reset(); }

    PassageLookup *lookup() const { return m_engine->singletonInstance<PassageLookup *>("Visualis.Ui", "PassageLookup"); }

    QString liveReference() const { return m_live->content().regions.value("reference").text; }

    // #416: Show on the Bible row takes the passage live in Show mode without adding it to the
    // service. A tile picks its slide, and Add to service adds it. With the service back in
    // view, the operator is told what's live.
    void showOnTheBibleRowLooksUpThePassage()
    {
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        for (const QChar ch : QStringLiteral("Rom 8:28-39"))
            QTest::keyClick(window, ch.toLatin1());
        click(window, findItem(item(window, "searchBible0"), "searchShow"));

        QTRY_COMPARE(liveReference().left(9), QStringLiteral("Romans 8:"));
        QVERIFY(m_services->items().isEmpty());
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QVERIFY(!field->hasActiveFocus());
        QVERIFY(lookup()->shown());
        QVERIFY(m_live->slideCount() > 1);

        QQuickItem *second = tile(window, 1);
        QVERIFY(second);
        click(window, second);
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->itemIdString(), lookup()->itemId());

        click(window, "addPassageToService");
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items().value(0).toMap().value("title").toString(), QStringLiteral("Romans 8:28–39"));
        QCOMPARE(m_live->slideIndex(), 1);   // still the lookup on screen

        m_services->select(0);
        QQuickItem *callout = item(window, "liveElsewhere");
        QTRY_VERIFY(callout->isVisible());
        QCOMPARE(callout->property("text").toString(), QStringLiteral("Live: Romans 8:28–39, looked up"));

        // Its button lists the passage again where the reader is (review).
        click(window, "listLivePassage");
        QTRY_VERIFY(lookup()->shown());
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #416 review: with no service open, a library song listed over the passage on screen
    // leaves a way back to the passage's slides, at the slide it's on.
    void theLivePassageIsListedAgainWithNoServiceOpen()
    {
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->removeService(m_services->openId()));   // none is open now
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:28-39")));
        QVERIFY(m_live->goToSlide(1));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", QStringLiteral("[Verse 1]\nAmazing grace")));
        m_services->showLibrarySong();
        QVERIFY(!lookup()->shown());

        QQuickItem *callout = item(window, "liveElsewhere");
        QTRY_VERIFY(callout->isVisible());
        QCOMPARE(callout->property("text").toString(), QStringLiteral("Live: Romans 8:28–39, looked up"));
        click(window, "listLivePassage");
        QTRY_VERIFY(lookup()->shown());
        QCOMPARE(m_live->slideIndex(), 1);   // not taken live again from its first slide
        QTRY_VERIFY(!callout->isVisible());
        QQuickItem *third = tile(window, 2);   // the tiles are the slides on screen
        QVERIFY(third);
        click(window, third);
        QTRY_COMPARE(m_live->slideIndex(), 2);
    }

    // "Show in the Grid" on the live preview and "Show slides" on the callout both scroll to the live slide (#572).
    void theLivePassageIsListedAgainAtItsLiveSlide_data()
    {
        QTest::addColumn<bool>("fromPreview");
        QTest::newRow("the preview's menu") << true;
        QTest::newRow("the callout") << false;
    }
    void theLivePassageIsListedAgainAtItsLiveSlide()
    {
        QFETCH(bool, fromPreview);
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Esther 8:9")));
        QQuickWindow *window = activeOperatorWindow();
        window->resize(1000, 480);
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:28-39")));
        const int last = m_live->slideCount() - 1;
        QVERIFY(m_live->goToSlide(last));
        m_services->select(0);
        QQuickItem *grid = item(window, "slideGrid");
        QTRY_VERIFY(!grid->isVisible() && item(window, "serviceGrid")->height() < 400);

        if (fromPreview) {
            QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, "livePreviewFrame")));
            auto *menu = window->findChild<QObject *>("previewMenu");
            QTRY_VERIFY(menu->property("opened").toBool());
            QVERIFY(clickCentre(window, popupItem(menu, "previewShowLive")));
        } else {
            click(window, "listLivePassage");
        }
        QTRY_VERIFY(grid->isVisible());
        QVERIFY(grid->property("contentHeight").toDouble() > grid->height());   // it has to scroll
        const auto liveTileInView = [&] {
            const QQuickItem *tile = findItem(grid, QStringLiteral("slideTile%1").arg(last));
            return tile && QRectF(0, 0, grid->width(), grid->height()).contains(tile->mapRectToItem(grid, tile->boundingRect()));
        };
        QTRY_VERIFY(liveTileInView());
        QCOMPARE(m_live->slideIndex(), last);
    }

    // #416 review: a lookup that can't go live says why in the banner, whatever page the
    // sidebar is on.
    void aRefusedLookupIsShownInTheBanner()
    {
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(!lookup()->show(QStringLiteral("Hezekiah 3:1")));
        QQuickItem *banner = item(window, "liveRefusal");
        QTRY_VERIFY(banner->isVisible());
        QVERIFY(banner->property("text").toString().startsWith(QStringLiteral("Nothing was shown")));
    }

    // #416: Show on a verse found by searching its words takes that verse live.
    void showOnAVerseRowLooksUpTheVerse()
    {
        QQuickWindow *window = activeOperatorWindow();
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item(window, "globalSearchField")->hasActiveFocus());
        for (const QChar ch : QStringLiteral("all things work together"))
            QTest::keyClick(window, ch.toLatin1());
        QTRY_VERIFY(findItem(window->contentItem(), "searchVerse0"));
        click(window, findItem(item(window, "searchVerse0"), "searchShow"));

        QTRY_COMPARE(liveReference(), QStringLiteral("Romans 8:28"));
        QVERIFY(m_services->items().isEmpty());
    }

    // #416: with nothing typed, search lists the most recently looked-up passages. Show takes
    // one live, and Add puts it in the service.
    void recentPassagesAreListedWithNothingTyped()
    {
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:31")));
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:28")));
        QQuickWindow *window = activeOperatorWindow();
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item(window, "globalSearchField")->hasActiveFocus());
        QTRY_VERIFY(window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        QCOMPARE(item(window, "searchGroup_recent")->property("visible").toBool(), true);

        click(window, findItem(item(window, "searchRecent1"), "searchShow"));
        QTRY_COMPARE(liveReference(), QStringLiteral("Romans 8:31"));

        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        click(window, findItem(item(window, "searchRecent1"), "searchAdd"));
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items().value(0).toMap().value("title").toString(), QStringLiteral("Romans 8:28"));

        // Review: Return in the empty field adds nothing, as before #416; Down picks the
        // newest, and Return adds it.
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        QTRY_VERIFY(window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTest::qWait(100);   // to show that nothing is added
        QCOMPARE(m_services->items().size(), 1);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(m_services->items().size(), 2);
    }

    // #637: clicking a translation in search picks it for the passage. The field keeps the focus and the panel stays
    // open. Return adds the reading in that translation, and the next lookup starts from the default.
    void aTranslationIsPickedInSearch()
    {
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = searchFor(window, "Rom 8:28");
        QVERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (KJV)"));
        QVERIFY(chip(window, "KJV")->property("checked").toBool());
        snapshot(window, "search-default");

        click(window, chip(window, "BSB"));
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (BSB)"));
        QVERIFY(chip(window, "BSB")->property("checked").toBool());
        QVERIFY(!chip(window, "KJV")->property("checked").toBool());
        QVERIFY(field->hasActiveFocus());
        QVERIFY(window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        QVERIFY(m_services->items().isEmpty());
        snapshot(window, "search-picked");

        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(attributionOf(0), QStringLiteral("BSB"));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (KJV)"));

        // The + button keeps the panel open, so the pick stays until the panel closes.
        click(window, chip(window, "WEB"));
        click(window, findItem(item(window, "searchBible0"), "searchAdd"));
        QTRY_COMPARE(m_services->items().size(), 2);
        QVERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (WEB)"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (KJV)"));
    }

    // #637: Cmd+T in the field steps through the translations and highlights the passage. Return then adds the
    // passage even when a song with the same title was first. Show live uses the picked translation.
    void commandTStepsThroughTheTranslationsInSearch()
    {
        makeSongs({"Romans 8"});
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = searchFor(window, "Romans 8");
        QTRY_VERIFY(item(window, "searchSong0")->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 8 (BSB)"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("Romans 8"));
        QVERIFY(field->hasActiveFocus());
        makeSongs({"Romans 8 reprise"});   // the results change, and the passage stays highlighted
        QTRY_VERIFY(findItem(window->contentItem(), "searchSong1"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(attributionOf(0), QStringLiteral("BSB"));

        searchFor(window, "Rom 8:31");
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        click(window, findItem(item(window, "searchBible0"), "searchShow"));
        QTRY_COMPARE(liveReference(), QStringLiteral("Romans 8:31"));
        QCOMPARE(m_live->content().regions.value("attribution").text, QStringLiteral("BSB"));
    }

    // #637: when the picked translation doesn't have the passage, the row says so before the operator adds it.
    void searchSaysWhenTheTranslationLacksThePassage()
    {
        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "Rom 9:1 web");
        QVERIFY(hasText(item(window, "searchBible0")->parentItem(), "Romans has 8 chapters in WEB, not 9."));
        snapshot(window, "search-missing");
    }

    // Review: a pick that brings up a long message doesn't move the chips, or the second click of a double-click
    // would land on the row and add the reading.
    void aDoubleClickOnATranslationOnlyPicksIt()
    {
        QVERIFY(addPastedNlt());
        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "Rom 8:28");
        QQuickItem *nlt = chip(window, "NLT");
        const QPoint at = centre(nlt);
        click(window, nlt);
        QVERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (NLT)"));
        window->grabWindow();   // runs the layouts' polish
        QCOMPARE(centre(chip(window, "NLT")), at);
        snapshot(window, "search-long-message");
        QTest::mouseClick(window, Qt::LeftButton, {}, at);
        QVERIFY(m_services->items().isEmpty());
        QVERIFY(window->findChild<QObject *>("searchPanel")->property("visible").toBool());
    }

    // Review: after a refused Show live or Return, the same pick is there when the panel opens again.
    void aRefusalKeepsThePickInSearch()
    {
        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "Rom 9:1");
        click(window, chip(window, "WEB"));
        click(window, findItem(item(window, "searchBible0"), "searchShow"));
        QTRY_VERIFY(!window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        QVERIFY(!m_live->hasSlide());
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 9:1 (WEB)"));

        // Another reference starts from the default.
        searchFor(window, "Rom 8:28");
        QVERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (KJV)"));
        click(window, chip(window, "WEB"));
        {
            OtherProgram other(m_libraryFolder);
            QVERIFY(other.holdWriteLock());
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_VERIFY(!window->findChild<QObject *>("searchPanel")->property("visible").toBool());
            QVERIFY(m_services->items().isEmpty());
        }
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (WEB)"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(attributionOf(0), QStringLiteral("WEB"));
    }

    // Review: Cmd+T picks for what's typed, also before the typing pause is over.
    void commandTDoesNotWaitForTheSearch()
    {
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        for (const QChar ch : QStringLiteral("Rom 8:28"))
            QTest::keyClick(window, ch.toLatin1());
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (BSB)"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(attributionOf(0), QStringLiteral("BSB"));
    }

    // #208: "Show live" waits while API.Bible sends the passage, and "Use" picks a translation that can show it now.
    void searchWaitsForAPassageFromApiBible()
    {
        requireTestKeychain();
        const auto key = BibleKeys::keychainStores()(BibleKeys::kApiBible);
        QVERIFY(key->saveSecret("synthetic-key").ok);
        const auto removeKey = qScopeGuard([&key] { key->remove(); });
        FakeApiBible server;
        server.on("/v1/bibles/nxt-01/chapters/ROM.8", {200, FakeApiBible::chapter("ROM", 8, QStringList(39, "Fetched words.")), {}, true});
        auto *api = m_engine->singletonInstance<ApiBibles *>("Visualis.Ui", "ApiBibles");
        api->setBaseUrl(server.url());
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        BibleTranslation t{{}, "NXT", "Next Test Bible", "api_bible", R"({"bibleId":"nxt-01"})", "api_terms", "NXT", "Notice", true};
        QVERIFY(TranslationStore(*m_songs->library()).save(t).ok);
        bibles->registryChanged();
        auto *search = m_engine->singletonInstance<GlobalSearch *>("Visualis.Ui", "GlobalSearch");
        search->passage()->setWaits(PassageQuery::kPauseMs, 50);

        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "Rom 8:28");
        QVERIFY(findItem(item(window, "searchBible0"), "searchShow")->isEnabled());
        click(window, chip(window, "NXT"));
        QTRY_COMPARE(server.requests.size(), 1);
        QVERIFY(!findItem(item(window, "searchBible0"), "searchShow")->isEnabled());
        QTest::keyClick(window, Qt::Key_Return);   // adding never waits
        QTRY_COMPARE(m_services->items().size(), 1);
        QTRY_VERIFY(!window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        snapshot(window, "reading-not-here");

        searchFor(window, "Rom 8:28");
        click(window, chip(window, "NXT"));
        QQuickItem *instead = nullptr;
        QTRY_VERIFY((instead = item(window, "searchInstead")) && instead->isVisible());
        QCOMPARE(instead->property("text").toString(), "Use " + bibles->defaultTranslation());
        QVERIFY(hasText(item(window, "searchPassageState"), "API.Bible hasn't answered yet. Getting Romans 8:28 (NXT)…"));
        snapshot(window, "search-getting");
        click(window, instead);
        QTRY_VERIFY(hasText(item(window, "searchBible0"), "Add Romans 8:28 (" + bibles->defaultTranslation() + ")"));
        QVERIFY(findItem(item(window, "searchBible0"), "searchShow")->isEnabled());

        click(window, chip(window, "NXT"));
        QVERIFY(!findItem(item(window, "searchBible0"), "searchShow")->isEnabled());
        // "Show live" in the result's menu follows the same rule (#641).
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*findItem(item(window, "searchBible0"), "searchSnippet")));
        auto *menu = window->findChild<QObject *>("searchResultMenu");
        QTRY_VERIFY(menu->property("opened").toBool());
        QObject *show = menuEntry(window, "searchResultMenu", "searchMenuShow");
        QVERIFY(!show->property("enabled").toBool());
        QVERIFY(show->property("toolTip").toString().contains("Getting Romans 8:28"));
        server.release();
        QTRY_VERIFY(findItem(item(window, "searchBible0"), "searchShow")->isEnabled());
        QVERIFY(show->property("enabled").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(!m_live->hasSlide());   // nothing goes live by arriving
        click(window, findItem(item(window, "searchBible0"), "searchShow"));
        QTRY_VERIFY(m_live->hasSlide());
        QVERIFY(m_live->content().regions.value("main").text.contains("Fetched words."));
    }

    // #637: the translations wrap onto more rows, and none is cut off.
    void manyTranslationsWrapInSearch()
    {
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        const QStringList seven{"KJV", "ASV", "BSB", "LSV", "NVI", "WEB", "YLT"};
        bibles->setBiblesPath(buildBibles(seven));
        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "Rom 8:28");
        chip(window, "YLT");
        snapshot(window, "search-seven");

        const QStringList many = seven + QStringList{"RVR1909", "ELB1905", "SCH1951", "LSG1910", "ALMEIDA"};
        bibles->setBiblesPath(buildBibles(many));
        QTRY_VERIFY(findItem(window->contentItem(), "translationChip_ALMEIDA"));
        const auto place = [](const QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
        const QRectF row = place(item(window, "searchBible0"));
        QSet<qreal> tops;
        for (const QString &abbrev : many) {
            const QQuickItem *c = chip(window, abbrev);
            QVERIFY2(place(c).left() >= row.left() && place(c).right() <= row.right(), qPrintable(abbrev));
            tops << place(c).top();
        }
        QVERIFY(tops.size() > 1);
        snapshot(window, "search-many");
    }

    // #637: recent passages show their translation, and Show live and Add use it.
    void recentPassagesKeepTheirTranslation()
    {
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:28")));
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:28"), QStringLiteral("WEB")));
        QVERIFY(lookup()->show(QStringLiteral("Rom 8:31")));
        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "");
        QTRY_VERIFY(hasText(item(window, "searchRecent1"), "Romans 8:28 (WEB)"));
        QVERIFY(hasText(item(window, "searchRecent2"), "Romans 8:28 (KJV)"));
        snapshot(window, "search-recent");

        click(window, findItem(item(window, "searchRecent1"), "searchAdd"));
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(attributionOf(0), QStringLiteral("WEB"));
        click(window, findItem(item(window, "searchRecent1"), "searchShow"));
        QTRY_COMPARE(m_live->content().regions.value("attribution").text, QStringLiteral("WEB"));
    }

    // Review: a recent passage in a translation that's gone says so before it's added.
    void aRecentPassageSaysWhenItsTranslationIsGone()
    {
        QSettings().setValue(QStringLiteral("scripture/lookupHistory"),
                             QVariantList{QVariantMap{{"reference", "Romans 8:28"}, {"query", "Rom 8:28"}, {"translation", "NIV"}}});
        QQuickWindow *window = activeOperatorWindow();
        searchFor(window, "");
        QTRY_VERIFY(hasText(item(window, "searchRecent0")->parentItem(), "NIV isn't in this library."));
        snapshot(window, "search-recent-gone");
    }

    // Acceptance test. Typing "Rom 8:28-39" in search and choosing the Bible row adds the
    // reading in under 2 seconds. Nothing goes live. tst_biblelibrary tests how the reading is
    // split and attributed.
    void searchAddsAReading()
    {
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        // The best of two, so a cold or loaded runner's first pass doesn't decide it (#108, #173).
        qint64 best = std::numeric_limits<qint64>::max();
        for (int added = 1; added <= 2; ++added) {
            QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
            QTRY_VERIFY(field->hasActiveFocus());
            QVERIFY(QMetaObject::invokeMethod(field, "selectAll"));
            QElapsedTimer timer;
            timer.start();
            for (const QChar ch : QStringLiteral("Rom 8:28-39"))
                QTest::keyClick(window, ch.toLatin1());
            QQuickItem *row = item(window, "searchBible0");
            QVERIFY2(row->property("visible").toBool(), "the Bible row shows");
            QTest::keyClick(window, Qt::Key_Return);   // the first row: the reading
            QTRY_COMPARE(m_services->items().size(), added);
            best = std::min(best, timer.elapsed());
            // The panel closes and the field lets go, so a second Return can't add it twice
            // (review #233): it's an operator key again.
            QTRY_VERIFY(!window->findChild<QObject *>("searchPanel")->property("visible").toBool());
            QVERIFY(!field->hasActiveFocus());
        }
        // On an idle machine, asan takes about 120 ms, mostly in QTRY's polling. On loaded E-cores
        // the best runs took 0.7 to 1.5 s in debug and 3.1 to 4.3 s under asan (#517), so asan gets
        // three times the budget. The debug and ci presets still check the 2 s budget.
        constexpr qint64 kTargetMs = 2000;
        const qint64 budget = timingBudget(kTargetMs);
        qInfo("typed, chosen and added in %lld ms at best", best);
        QVERIFY2(best < budget, qPrintable(QStringLiteral("%1 ms, over %2 ms").arg(best).arg(budget)));

        QCOMPARE(m_services->items().value(0).toMap().value("title").toString(), QStringLiteral("Romans 8:28–39"));
        QVERIFY(!m_live->hasSlide());
    }

    // #239: words from a verse find it in the Verses group, with the verse as the snippet.
    // Add puts the reading in the service and leaves the panel open. Nothing goes live.
    void aVerseFoundByItsWordsIsAdded()
    {
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        for (const QChar ch : QStringLiteral("all things work together"))
            QTest::keyClick(window, ch.toLatin1());
        // The search can rebuild its rows during a wait, so each use looks up the row again.
        const auto snippet = [&] {
            QQuickItem *row = findItem(window->contentItem(), "searchVerse0");
            QQuickItem *text = row ? findItem(row, "searchSnippet") : nullptr;
            return text ? text->property("text").toString() : QString();
        };
        QTRY_VERIFY(snippet().startsWith(QStringLiteral("And we know")));

        click(window, findItem(item(window, "searchVerse0"), "searchAdd"));
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items().value(0).toMap().value("title").toString(), QStringLiteral("Romans 8:28"));
        QVERIFY(window->findChild<QObject *>("searchPanel")->property("visible").toBool());
        QVERIFY(!m_live->hasSlide());
    }

    // The add menu asks for a reference, says inline what it reads as or why it can't be
    // read, and adds nothing until it reads.
    void theAddMenuAsksForAReference()
    {
        QQuickWindow *window = activeOperatorWindow();
        QObject *addMenu = window->findChild<QObject *>("addMenu");
        QObject *addScripture = menuEntry(window, "addMenu", "addScripture");
        QObject *dialog = window->findChild<QObject *>("addReadingDialog");
        QVERIFY(addMenu && addScripture && dialog);
        addMenu->setProperty("serviceId", m_services->openId());
        QVERIFY(QMetaObject::invokeMethod(addScripture, "triggered"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QObject *field = dialog->findChild<QObject *>("readingReference");
        QObject *check = dialog->findChild<QObject *>("readingCheck");
        QObject *ok = dialog->findChild<QObject *>("readingOk");
        QVERIFY(field && check && ok);

        field->setProperty("text", "Ju 3");
        QVERIFY2(check->property("text").toString().contains("Judges or Jude"), qPrintable(check->property("text").toString()));
        QVERIFY(!ok->property("enabled").toBool());

        field->setProperty("text", "rom 8:31");
        QCOMPARE(check->property("text").toString(), QStringLiteral("Romans 8:31 (KJV)"));
        QVERIFY(ok->property("enabled").toBool());
        // #637: a chip or Cmd+T picks the translation, as in search.
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(qobject_cast<QQuickItem *>(field)->hasActiveFocus());
        click(window, chip(window, "BSB"));
        QCOMPARE(check->property("text").toString(), QStringLiteral("Romans 8:31 (BSB)"));
        QVERIFY(qobject_cast<QQuickItem *>(field)->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(check->property("text").toString(), QStringLiteral("Romans 8:31 (WEB)"));
        snapshot(window, "add-scripture");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_COMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items().value(0).toMap().value("title").toString(), QStringLiteral("Romans 8:31"));
        QCOMPARE(attributionOf(0), QStringLiteral("WEB"));

        // The next reading starts from the default, also after a pick with nothing typed and Cancel.
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addScripture, "triggered"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        click(window, chip(window, "BSB"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addScripture, "triggered"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!ok->property("enabled").toBool());
        field->setProperty("text", "rom 8:31");
        QCOMPARE(check->property("text").toString(), QStringLiteral("Romans 8:31 (KJV)"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
    }

    // Edit opens a reading from its header in Show: its slides as they show, and the Reading
    // tab. A reference that can't be read says why under the field, saves nothing, and leaves
    // the editor as it was; one that reads is saved on Return, not at a typing pause.
    void editingAReadingsReference()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28-30")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QQuickItem *shell = item(window, "readingEditorShell");
        QTRY_VERIFY(shell->isVisible());
        QVERIFY(!item(window, "slideEditorShell")->isVisible());
        QVERIFY(!findItem(window->contentItem(), "addSlideButton")->isVisible());   // the Bible's slides

        QQuickItem *reference = item(window, "passageReference");
        QQuickItem *check = item(window, "passageReferenceCheck");
        QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:28-30"));
        QCOMPARE(check->property("text").toString(), QStringLiteral("Romans 8:28–30"));

        retype(window, reference, "Ju 3");
        QVERIFY2(check->property("text").toString().contains("Judges or Jude"), qPrintable(check->property("text").toString()));
        QVERIFY(check->property("text").toString().contains("Not saved"));
        QTest::qWait(900);   // past the typing pause: still not saved
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));
        QVERIFY(shell->isVisible());

        retype(window, reference, "Rom 8:31-39");
        QTest::qWait(900);   // a pause doesn't save it: Return does
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));
        QVERIFY(check->property("text").toString().contains("Not saved"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(storedReading().body, QStringLiteral("Rom 8:31-39"));
        QCOMPARE(check->property("text").toString(), QStringLiteral("Romans 8:31–39"));
    }

    // The Reading tab's translations: the church's default is chosen until the reading picks
    // its own; each says where its text comes from.
    void changingAReadingsTranslation()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:31")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *kjv = item(window, "passageTranslation_KJV");
        QQuickItem *web = item(window, "passageTranslation_WEB");
        QVERIFY(kjv->property("checked").toBool());
        QVERIFY(!web->property("checked").toBool());

        click(window, web);
        QTRY_COMPARE(regionText(m_services->slidesFor(0).value(0), "attribution"), QStringLiteral("WEB"));
        QTRY_VERIFY(item(window, "passageTranslation_WEB")->property("checked").toBool());
        QVERIFY(!item(window, "passageTranslation_KJV")->property("checked").toBool());   // single layout: one

        QVERIFY(item(window, "passageLayout_single")->property("checked").toBool());
    }

    // #207: a translation the app can't look up is pasted from the Reading tab. The reading
    // keeps the text, its slides show it, and a paste the busy library refused isn't lost.
    void aTranslationsTextIsPastedInTheReadingTab()
    {
        QVERIFY(addPastedNlt());
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:30")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        click(window, item(window, "passageTranslation_NLT"));
        // Review #235: typed but not applied, the reference is saved as the dialog opens, so
        // the paste is checked against the one the field shows.
        retype(window, item(window, "passageReference"), "Rom 8:31");
        QTRY_COMPARE(regionText(m_services->slidesFor(0).value(0), "attribution"), QStringLiteral("BSB"));   // nothing pasted
        QVERIFY(!item(window, "passagePaste_KJV")->isVisible());

        const QString pasted = QStringLiteral("31 What shall we then say to these things? If God be for us, who can be "
                                              "against us?");
        QQuickItem *paste = item(window, "passagePaste_NLT");
        QCOMPARE(paste->property("text").toString(), QStringLiteral("Paste text…"));
        QVERIFY(!item(window, "passagePasteRemove_NLT")->isVisible());
        click(window, paste);
        QObject *dialog = window->findChild<QObject *>("passagePasteDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Paste Rom 8:31 (NLT)"));
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:31"));
        // Main's shortcuts are off while it's open.
        QVERIFY(window->property("dialogOpen").toBool());
        const auto child = [&](const char *name) {
            QQuickItem *found = dialog->findChild<QQuickItem *>(name);
            if (!found)
                qFatal("no %s in the paste dialog", name);
            return found;
        };
        child("passageText")->setProperty("text", pasted);
        QTRY_VERIFY(child("passageAccept")->property("enabled").toBool());

        // Refused while another program holds the library: the dialog comes back with the
        // paste and why.
        {
            OtherProgram other(m_libraryFolder);
            QVERIFY(other.holdWriteLock());
            click(window, child("passageAccept"));
            QTRY_VERIFY(child("passageMismatches")->isVisible());
            QVERIFY(dialog->property("opened").toBool());
            QVERIFY2(child("passageMismatches")->property("text").toString().contains("in use by another program"),
                     qPrintable(child("passageMismatches")->property("text").toString()));
            QCOMPARE(child("passageText")->property("text").toString(), pasted);
            QVERIFY(other.releaseLock());
        }
        click(window, child("passageAccept"));
        QTRY_COMPARE(regionText(m_services->slidesFor(0).value(0), "attribution"), QStringLiteral("NLT"));
        QCOMPARE(itempassage::pastedText(storedReading().passage, QStringLiteral("NLT")), pasted);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(item(window, "passagePaste_NLT")->property("text").toString(), QStringLiteral("Edit pasted text…"));

        // Editing opens on the text kept.
        click(window, item(window, "passagePaste_NLT"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(child("passageText")->property("text").toString(), pasted);
        QVERIFY(!child("passageMismatches")->isVisible());
        // Review #235: Escape closes it, with focus in the text, and a click outside doesn't.
        QCOMPARE(dialog->property("closePolicy").toInt(), 0x010);   // Popup.CloseOnEscape alone
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(!window->property("dialogOpen").toBool());

        click(window, item(window, "passagePasteRemove_NLT"));
        QTRY_VERIFY(itempassage::pastedText(storedReading().passage, QStringLiteral("NLT")).isEmpty());
        QTRY_COMPARE(regionText(m_services->slidesFor(0).value(0), "attribution"), QStringLiteral("BSB"));
    }

    // #444: after an overlapping reference merges, the paste dialog opens on the stored text,
    // with its repeated verses parsed against the reference it was pasted for, so the user can
    // use it as it is. tst_pastepassagedialog and tst_biblelibrary test the cases.
    void storedTextForAMergedReferenceOpensReadyToUse()
    {
        QVERIFY(addPastedNlt());
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:30-31; 8:31-32")));
        const QString id = m_services->items().value(0).toMap().value("id").toString();
        QVERIFY(m_services->chooseReadingTranslation(m_services->openId(), id, QStringLiteral("NLT"), true));
        QVERIFY(m_services->setReadingPastedText(m_services->openId(), id, QStringLiteral("NLT"),
                                                 QStringLiteral("30 Thirty.\n31 Thirty-one.\n31 Thirty-one.\n32 Thirty-two.")));
        QVERIFY(m_services->setReadingReference(m_services->openId(), id, QStringLiteral("Rom 8:30-32")));
        QTRY_COMPARE(regionText(m_services->slidesFor(0).value(0), "attribution"), QStringLiteral("NLT"));

        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        click(window, item(window, "passagePaste_NLT"));
        QObject *dialog = window->findChild<QObject *>("passagePasteDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QQuickItem *accept = dialog->findChild<QQuickItem *>("passageAccept");
        QVERIFY(accept);
        QTRY_VERIFY(accept->property("enabled").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
    }

    // #209. The layout buttons on the Reading tab set the reading's layout. The button picked is
    // the button shown as checked.
    void theLayoutButtonsSetTheReadingsLayout()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:31")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QVERIFY(item(window, "passageLayout_single")->property("checked").toBool());

        click(window, item(window, "passageLayout_side_by_side"));
        QTRY_COMPARE(storedReading().passage.value("layout").toString(), QStringLiteral("side_by_side"));
        QTRY_VERIFY(item(window, "passageLayout_side_by_side")->property("checked").toBool());
        QVERIFY(!item(window, "passageLayout_single")->property("checked").toBool());
    }

    // Review #233: retyping the reference of the reading on screen changes nothing the audience
    // sees until the operator commits it, however long the operator pauses on a reference that
    // reads.
    void aLiveReadingChangesOnlyWhenTheReferenceIsCommitted()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28-30")));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0));
        const LiveItem before = m_live->item();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        retype(window, reference, "Rom 8:31-39");
        QTest::qWait(900);   // past the typing pause
        QCOMPARE(m_live->item(), before);
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));

        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(storedReading().body, QStringLiteral("Rom 8:31-39"));
    }

    // Review #233: a reference the library was too busy to take says "Not saved", and is
    // tried again on leaving the reading.
    void aBusyLibraryLeavesTheReferenceNotSavedAndRetries()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        QQuickItem *check = item(window, "passageReferenceCheck");
        retype(window, reference, "Rom 8:31");
        {
            OtherProgram other(m_libraryFolder);
            QVERIFY(other.holdWriteLock());
            QTest::keyClick(window, Qt::Key_Return);
            QVERIFY2(check->property("text").toString().contains("Not saved"), qPrintable(check->property("text").toString()));
            QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:31"));
            QVERIFY(other.releaseLock());
        }
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28"));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QTRY_COMPARE(storedReading().body, QStringLiteral("Rom 8:31"));
    }

    // Review #233: when the reading's reference changes elsewhere while the operator is typing,
    // what they typed stays in the field, marked as not saved.
    void typingIsKeptWhenTheReferenceChangesElsewhere()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28")));
        const QString id = m_services->items().value(0).toMap().value("id").toString();
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        retype(window, reference, "Rom 8:33");
        QVERIFY(m_services->setReadingReference(m_services->openId(), id, QStringLiteral("Rom 8:38")));   // elsewhere
        QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:33"));
        const QString check = item(window, "passageReferenceCheck")->property("text").toString();
        QVERIFY2(check.contains("changed elsewhere"), qPrintable(check));

        // The message about it names the reading as the list does now.
        QVERIFY(m_services->goLive(0));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QTRY_VERIFY2(m_services->unsavedReferences().startsWith("The reference \"Rom 8:33\" for the reading \"Romans 8:38\" "),
                     qPrintable(m_services->unsavedReferences()));
    }

    // #635. The library was too busy to take a reference, and then another reading takes the field. The message
    // quotes what was typed. It goes once a reference is saved for that reading.
    void aReferenceThatCantBeSavedIsReportedOnLeavingItsReading()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), "Rom 8:28"));
        QVERIFY(m_services->addScripture(m_services->openId(), "Rom 8:35"));
        const QString first = itemField(0, "id"), second = itemField(1, "id");
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        const QString message = "The reference \"Rom 8:31\" for the reading \"Romans 8:28\" couldn't be saved.";
        retype(window, item(window, "passageReference"), "Rom 8:31");
        {
            OtherProgram other(m_libraryFolder);
            QVERIFY(other.holdWriteLock());
            QTest::ignoreMessage(QtWarningMsg, qPrintable(message));   // at quit, only the log has it
            QVERIFY(QMetaObject::invokeMethod(window, "editReading", Q_ARG(QString, second), Q_ARG(QString, "edit")));
            QVERIFY(other.releaseLock());
        }
        QCOMPARE(m_services->unsavedReferences(), message);
        QCOMPARE(item(window, "passageReference")->property("text").toString(), QStringLiteral("Rom 8:35"));
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28"));
        QVERIFY(m_services->setReadingReference(m_services->openId(), first, "Rom 8:31"));
        QCOMPARE(m_services->unsavedReferences(), QString());
    }

    // An emptied field quotes nothing, so leaving it keeps the message that quotes an earlier reference.
    void anEmptiedReferenceIsNotReported()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), "Rom 8:28"));
        QQuickWindow *window = activeOperatorWindow();
        m_services->reportUnsavedReference(m_services->openId(), itemField(0, "id"), itemField(0, "title"), "Rom 8:31");
        const QString before = m_services->unsavedReferences();
        QVERIFY2(before.contains("Rom 8:31"), qPrintable(before));
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        retype(window, reference, "");
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(reference->property("text").toString(), QString());
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QTRY_COMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:28"));
        QCOMPARE(m_services->unsavedReferences(), before);
    }

    // Review #233: opening another reading mid-typing saves what was typed to the reading it
    // was typed for.
    void typingGoesToItsReadingWhenAnotherOpens()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28")));
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:35")));
        const QString second = m_services->items().value(1).toMap().value("id").toString();
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        retype(window, item(window, "passageReference"), "Rom 8:39");
        QVERIFY(QMetaObject::invokeMethod(window, "editReading", Q_ARG(QString, second), Q_ARG(QString, "edit")));
        QTRY_COMPARE(storedReading().body, QStringLiteral("Rom 8:39"));
        QCOMPARE(item(window, "passageReference")->property("text").toString(), QStringLiteral("Rom 8:35"));
    }

    // #578: a live reading's slide is marked in Edit's strip and in Reflow's verses.
    void aLiveReadingIsMarkedInEditAndReflow()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28-39")));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0, 1));
        click(window, item(window, "gridEdit0"));
        QQuickItem *shell = item(window, "readingEditorShell");
        QTRY_VERIFY(shell->isVisible());
        QTRY_VERIFY(findItem(shell, "canvasOnScreenBar")->isVisible());
        QQuickItem *strip = findItem(shell, "editSlideList");
        QTRY_VERIFY(placedItem(strip, 1) && findItem(placedItem(strip, 1), "stripLive")->isVisible());
        QVERIFY(!findItem(placedItem(strip, 0), "stripLive")->isVisible());

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());
        QTRY_VERIFY(item(window, "readingOnScreenBar")->isVisible());
        QQuickItem *verses = item(window, "reflowVerses");
        const QVariantList rows = verses->property("model").toList();
        // Wait until the list is laid out, so it has built every row in view, and for the live
        // slide's row (#598).
        const int liveRow = rowStartingSlide(rows, 1);
        QVERIFY(liveRow > 0);
        QTRY_VERIFY(verses->height() > 0);
        QTRY_VERIFY(placedItem(verses, liveRow));
        int marked = 0;
        for (int i = 0; i < rows.size(); ++i) {
            const QVariantMap verse = rows[i].toMap();
            QQuickItem *placed = placedItem(verses, i);
            if (!placed)
                continue;   // below the fold
            const bool isMarked = findItem(placed, "verseSlideLive")->isVisible();
            QCOMPARE(isMarked, verse.value("startsSlide").toBool() && verse.value("slide").toInt() == 1);
            marked += isMarked;
        }
        QCOMPARE(marked, 1);
    }

    // Edit's strip and Reflow mark a reading's slides whose text the audience output cuts off (#583).
    // Reflow puts the mark beside "Slide N". Readings are split to fit, so this test checks them against a
    // shape that is far too narrow.
    void aReadingWithCutTextIsMarkedInEditAndReflow()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28-39")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QQuickItem *shell = item(window, "readingEditorShell");
        QTRY_VERIFY(shell->isVisible());
        QQuickItem *strip = findItem(shell, "editSlideList");
        const auto marked = [](QQuickItem *row) {
            QQuickItem *badge = row ? findItem(row, "cutTextBadge") : nullptr;
            return badge && badge->property("active").toBool();
        };
        QTRY_VERIFY(placedItem(strip, 0));
        auto *cutText = m_engine->singletonInstance<CutText *>("Visualis.Ui", "CutText");
        QTRY_VERIFY(!cutText->busy());
        QVERIFY(!marked(placedItem(strip, 0)));
        cutText->setOutputSize(QSize(108, 1080));
        QTRY_VERIFY(marked(placedItem(strip, 0)));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());
        QQuickItem *verses = item(window, "reflowVerses");
        QTRY_VERIFY(marked(placedItem(verses, 0)));
        const QVariantList rows = verses->property("model").toList();
        const int secondSlide = rowStartingSlide(rows, 1);
        QVERIFY(secondSlide > 0);
        QTRY_VERIFY(verses->height() > 0);   // laid out, so every row in view is built
        QTRY_VERIFY(placedItem(verses, secondSlide));
        QTRY_VERIFY(!cutText->busy());   // every placed row's slide is measured
        for (int i = 0; i < rows.size(); ++i) {
            if (QQuickItem *placed = placedItem(verses, i))   // else below the fold
                QCOMPARE(marked(placed), rows[i].toMap().value("startsSlide").toBool());
        }
        cutText->setOutputSize(QSize(1920, 1080));
        QTRY_VERIFY(!marked(placedItem(verses, 0)));
    }

    // Review #233: clicking the song already selected in the sidebar shows it again in
    // Reflow, in place of the reading; the selection doesn't change, so only the click says so.
    void pickingTheSelectedSongLeavesTheReading()
    {
        makeSongs({"Song 1"});
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:31-33")));
        QQuickWindow *window = activeOperatorWindow();
        m_services->pick(0);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());

        click(window, item(window, "songsTab"));
        click(window, item(window, "librarySong0"));
        QTRY_VERIFY(!window->property("editingReading").toBool());
        QVERIFY(!item(window, "reflowReading")->isVisible());
    }

    // Review #233 round 2: Esc backs out of a half-typed reference, and while the reading is
    // live a click elsewhere doesn't save it either: only Return or leaving the reading does.
    void escAndClickingAwayDontChangeALiveReading()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28-30")));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0));
        const LiveItem before = m_live->item();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        QQuickItem *check = item(window, "passageReferenceCheck");

        retype(window, reference, "Rom 8:3");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:28-30"));
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));
        QCOMPARE(m_live->item(), before);

        retype(window, reference, "Rom 8:3");
        reference->setFocus(false);   // a click elsewhere
        QTRY_VERIFY(!reference->hasActiveFocus());
        QTest::qWait(100);
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));
        QCOMPARE(m_live->item(), before);
        QVERIFY2(check->property("text").toString().contains("press Return"), qPrintable(check->property("text").toString()));

        // Review round 5: a click on a slide in the strip isn't leaving: the typing stays.
        click(window, item(window, "previewTile0"));
        QObject *editor = window->findChild<QObject *>("readingEditor");
        QTRY_VERIFY(!editor->property("selectedKeys").toStringList().isEmpty());   // the click landed
        QTest::qWait(100);
        QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:3"));
        QCOMPARE(m_services->unsavedReferences(), QString());

        // Leaving Edit doesn't save it either. A message quotes it and the field shows the
        // stored reference, so it can't be saved later, once something else is live.
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QTRY_COMPARE(m_services->unsavedReferences(), "The reference \"Rom 8:3\" for the reading \"Romans 8:28–30\" wasn't "
                                                      "saved: its reading is live. Type it again and press Return to show it.");
        QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:28-30"));
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));
        QCOMPARE(m_live->item(), before);

        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:35")));
        QVERIFY(m_services->goLive(1));   // the first reading isn't live any more
        const QString second = m_services->items().value(1).toMap().value("id").toString();
        QVERIFY(QMetaObject::invokeMethod(window, "editReading", Q_ARG(QString, second), Q_ARG(QString, "edit")));
        QTRY_COMPARE(item(window, "passageReference")->property("text").toString(), QStringLiteral("Rom 8:35"));
        QCOMPARE(storedReading().body, QStringLiteral("Rom 8:28-30"));
    }

    // Review #233 round 3: a reading that isn't live is saved when the field loses focus.
    void clickingAwaySavesAReadingThatIsntLive()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28")));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        retype(window, reference, "Rom 8:31");
        reference->setFocus(false);   // a click elsewhere
        QTRY_COMPARE(storedReading().body, QStringLiteral("Rom 8:31"));
    }

    // Review #233 round 6: typing undone back to the stored reference isn't reported on leaving.
    void typingPutBackIsNotReported()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28-30")));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0));
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        QQuickItem *reference = item(window, "passageReference");
        reference->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_1);
        QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:28-301"));   // the typing landed
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(reference->property("text").toString(), QStringLiteral("Rom 8:28-30"));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_services->unsavedReferences(), QString());
    }

    // Review #233 round 2: a reference typed for a reading that's then removed is reported.
    void typingForARemovedReadingIsReported()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28")));
        const QString id = m_services->items().value(0).toMap().value("id").toString();
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        retype(window, item(window, "passageReference"), "Rom 8:33");
        QVERIFY(m_services->removeItem(m_services->openId(), id));   // elsewhere
        QTRY_COMPARE(m_services->unsavedReferences(), "The reference \"Rom 8:33\" for the reading \"Romans 8:28\" "
                                                      "wasn't saved: its reading was removed.");
    }

    // The same case, with the reading still in its service.
    void typingWhenAnotherServiceOpensIsReported()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), "Rom 8:28"));
        QQuickWindow *window = activeOperatorWindow();
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
        retype(window, item(window, "passageReference"), "Rom 8:33");
        QVERIFY(m_services->createService("Christmas"));   // elsewhere
        QTRY_COMPARE(m_services->unsavedReferences(), "The reference \"Rom 8:33\" for the reading \"Romans 8:28\" "
                                                      "wasn't saved: another service was opened.");
    }

    // Opening another library keeps the message for what was typed before. If the Reading tab still holds a
    // reference for the same reading, that later reference replaces the earlier one.
    void typingWhenAnotherLibraryOpensIsReportedOnce()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), "Rom 8:28"));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0));
        const auto typeInEdit = [&](const QString &typed) {
            QVERIFY(QMetaObject::invokeMethod(window, "editReading", Q_ARG(QString, itemField(0, "id")), Q_ARG(QString, "edit")));
            QTRY_VERIFY(item(window, "readingEditorShell")->isVisible());
            retype(window, item(window, "passageReference"), typed);
        };
        typeInEdit("Rom 8:3");
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        const QString before = m_services->unsavedReferences();
        QVERIFY2(before.contains("is live"), qPrintable(before));
        typeInEdit("Rom 8:33");
        QCOMPARE(m_services->unsavedReferences(), before);
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QTRY_COMPARE(m_services->unsavedReferences(), "The reference \"Rom 8:33\" for the reading \"Romans 8:28\" "
                                                      "wasn't saved: the library was closed.");
    }

    // Smoke test. The service pane shows the message under the report line, so a report that arrives doesn't move
    // the message's ×. That × closes only the message.
    void theTypedReferencesLineClosesWithItsButton()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), "Rom 8:28-30"));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0));
        m_services->reportUnsavedReference(m_services->openId(), itemField(0, "id"), itemField(0, "title"), "Rom 8:3");
        QVERIFY(waitForReportLine(window, "serviceReportUnsaved"));
        QCOMPARE(item(window, "serviceReportUnsaved")->property("text").toString(), m_services->unsavedReferences());
        QVERIFY(!item(window, "serviceReport")->isVisible());
        snapshot(window, "typed-reference-alone");
        const QPoint alone = centre(item(window, "serviceReportUnsavedClose"));

        m_services->reportPresentationNotSaved(ServiceList::PresentationSave::Add, "Sermon", "LibreOffice stopped.");
        QVERIFY(waitForReportLine(window, "serviceReport"));
        QTRY_VERIFY(centre(item(window, "serviceReport")).y() < centre(item(window, "serviceReportUnsaved")).y());
        QTRY_COMPARE(centre(item(window, "serviceReportUnsavedClose")), alone);
        snapshot(window, "typed-reference-and-report");
        click(window, "serviceReportUnsavedClose");
        QCOMPARE(m_services->unsavedReferences(), QString());
        QTRY_VERIFY(!item(window, "serviceReportUnsaved")->isVisible());
        QVERIFY(item(window, "serviceReport")->isVisible());
    }

    // Review #233 round 2: the passage editor works only while Edit or Reflow shows a reading.
    void thePassageEditorIsActiveOnlyWhileShown()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:28")));
        QQuickWindow *window = activeOperatorWindow();
        QObject *editor = window->findChild<QObject *>("readingEditor");
        QVERIFY(editor);
        QVERIFY(!editor->property("active").toBool());
        click(window, item(window, "gridEdit0"));
        QTRY_VERIFY(editor->property("active").toBool());
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QTRY_VERIFY(!editor->property("active").toBool());
    }

    // Review #233 round 2: Reflow keeps the sidebar, so a reading picked there while a song
    // is open opens at once (#185's rule for songs, merged with #206's).
    void aReadingPickedInReflowOpensAtOnce()
    {
        const QString song = makeSongs({"Song 1"}).first();
        m_services->addSong(song);
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:31-33")));
        QQuickWindow *window = activeOperatorWindow();
        m_services->pick(0);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(!window->property("editingReading").toBool());
        QVERIFY(!item(window, "reflowReading")->isVisible());

        m_services->pick(1);
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());
        QVERIFY(window->property("editingReading").toBool());
    }

    // Review #233 round 2: a verse cut across slides lists its later part on its own slide,
    // with no break box: no break goes inside a verse.
    void aCutVersesLaterPartHasNoBreakBox()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Esther 8:9-10")));
        Template narrow = builtInScriptureTemplate();   // too small for one long verse
        narrow.id = QUuid::createUuid();
        narrow.name = QStringLiteral("Narrow");
        narrow.regions[0].style.frame = QRectF(0.06, 0.08, 0.3, 0.15);
        QVERIFY(m_songs->templateLibrary()->save(narrow).ok);
        QVERIFY(m_services->setItemTemplate(m_services->openId(), m_services->items().value(0).toMap().value("id").toString(),
                                            narrow.id.toString(QUuid::WithoutBraces)));
        QQuickWindow *window = activeOperatorWindow();
        m_services->pick(0);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());
        // Esther 8:9 is cut across slides: its later parts are listed, each without a box.
        QQuickItem *verses = item(window, "reflowVerses");
        QQuickItem *cont = waitForPlacedNamed(verses, "verseBreak_EST.8.9_continued");
        QVERIFY(cont);
        QVERIFY(!cont->property("enabled").toBool());
        auto *box = cont->property("indicator").value<QQuickItem *>();
        QVERIFY(box);
        QVERIFY(!box->isVisible());
        QQuickItem *verse10 = waitForPlacedNamed(verses, "verseBreak_EST.8.10");
        QVERIFY(verse10);
        QVERIFY(verse10->property("enabled").toBool());
    }

    // Review #233 round 2: a song titled like a reference opens on Return, ahead of the reading.
    void aSongTitledLikeAReferenceOpensFromSearch()
    {
        const QString song = makeSongs({"Romans 8"}).first();
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        for (const QChar ch : QStringLiteral("Romans  8"))   // extra spaces still match the title
            QTest::keyClick(window, ch.toLatin1());
        // The song row is built a step after the first search: wait for it, not the Bible row.
        QTRY_VERIFY(item(window, "searchSong0")->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(m_songs->selectedId(), song);
    }

    // Reflow lists the reading's verses slide by slide; ticking a verse starts a slide there.
    void reflowMovesAReadingsSlideBreaks()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:31-33")));
        QQuickWindow *window = activeOperatorWindow();
        m_services->pick(0);   // a click on it in the sidebar
        const int before = m_services->slidesFor(0).size();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());
        QQuickItem *verses = item(window, "reflowVerses");
        QTRY_VERIFY(verses->height() > 0);   // laid out, so the click below lands on the row
        QQuickItem *verse31 = waitForPlacedNamed(verses, "verseBreak_ROM.8.31");
        QQuickItem *verse33 = waitForPlacedNamed(verses, "verseBreak_ROM.8.33");
        QVERIFY(verse31 && verse33);
        QVERIFY(verse31->property("checked").toBool());
        QVERIFY(!verse31->property("enabled").toBool());   // the first starts the first

        const bool started = verse33->property("checked").toBool();
        click(window, verse33);
        QTRY_COMPARE(m_services->slidesFor(0).size(), started ? before - 1 : before + 1);

        click(window, item(window, "resetReadingBreaks"));
        QTRY_COMPARE(m_services->slidesFor(0).size(), before);
    }

    // A verse's right-click menu moves its break, as its box does. The menu below the verses has only the reset (#571).
    void aVersesMenuMovesItsBreak()
    {
        QVERIFY(m_services->addScripture(m_services->openId(), QStringLiteral("Rom 8:31-33")));
        QQuickWindow *window = activeOperatorWindow();
        m_services->pick(0);
        const int before = m_services->slidesFor(0).size();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));
        QTRY_VERIFY(item(window, "reflowReading")->isVisible());
        QQuickItem *verses = item(window, "reflowVerses");
        QTRY_VERIFY(verses->height() > 0);
        QQuickItem *verse33 = waitForPlacedNamed(verses, "verseBreak_ROM.8.33");
        QVERIFY(verse33);
        auto *menu = window->findChild<QObject *>("readingBreaksMenu");
        const auto open = [&](QPoint at) {
            return rightClickOpens(window, at, window, "readingBreaksMenu",
                                   [&] { return QVariantList{m_services->slidesFor(0).size()}; });
        };

        const bool started = verse33->property("checked").toBool();
        QCOMPARE(open(centreOf(*verse33)), QString());
        QCOMPARE(popupItem(menu, "moveBreakItem")->property("text").toString(),
                 started ? QStringLiteral("Join the Slide Before") : QStringLiteral("Start a Slide Here"));
        QVERIFY(!popupItem(menu, "resetBreaksItem")->isEnabled());
        QVERIFY(chooseFromMenu(window, menu, "moveBreakItem"));
        QTRY_COMPARE(m_services->slidesFor(0).size(), started ? before - 1 : before + 1);

        QCOMPARE(open(verses->mapToScene(QPointF(40, verses->height() - 6)).toPoint()), QString());
        QVERIFY(!popupItem(menu, "moveBreakItem")->isVisible());
        QVERIFY(chooseFromMenu(window, menu, "resetBreaksItem"));
        QTRY_COMPARE(m_services->slidesFor(0).size(), before);
    }

private:
    QString m_libraryFolder;

    // Presses Cmd+F and types `text` over what the search field has. Waits for the panel, and for the search that runs
    // after the typing pause, so the rows aren't from the previous text.
    QQuickItem *searchFor(QQuickWindow *window, const QString &text)
    {
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        if (!QTest::qWaitFor([&] { return field->hasActiveFocus(); }))
            qFatal("the search field didn't take the focus");
        QMetaObject::invokeMethod(field, "selectAll");
        for (const QChar ch : text)
            QTest::keyClick(window, ch.toLatin1());
        QObject *panel = window->findChild<QObject *>("searchPanel");
        if (!QTest::qWaitFor([&] { return panel->property("opened").toBool(); }))
            qFatal("the search panel didn't open");
        auto *search = m_engine->singletonInstance<GlobalSearch *>("Visualis.Ui", "GlobalSearch");
        if (!text.isEmpty() && !QTest::qWaitFor([&] { return search->passage()->text() == text; }))
            qFatal("the search didn't run");
        return field;
    }

    static QQuickItem *chip(QQuickWindow *window, const QString &abbrev)
    {
        QQuickItem *found = item(window, "translationChip_" + abbrev);
        window->grabWindow();   // runs the layouts' polish, which places it
        return found;
    }

    // Whether `in` has a visible text that is `text`.
    static bool hasText(QQuickItem *in, const QString &text)
    {
        if (in->isVisible() && in->property("text").toString() == text)
            return true;
        const QList<QQuickItem *> children = in->childItems();
        return std::any_of(children.cbegin(), children.cend(), [&](QQuickItem *c) { return hasText(c, text); });
    }

    // The credit on the first slide of the service item at `index`.
    QString attributionOf(int index) const
    {
        return m_services->slidesFor(index).value(0).toMap().value("content").value<Content>().regions.value("attribution").text;
    }

    QQuickWindow *activeOperatorWindow()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // The first of Reflow's verse rows on slide `slide`, or -1.
    static int rowStartingSlide(const QVariantList &rows, int slide)
    {
        for (int i = 0; i < rows.size(); ++i) {
            const QVariantMap verse = rows[i].toMap();
            if (verse.value("startsSlide").toBool() && verse.value("slide").toInt() == slide)
                return i;
        }
        return -1;
    }

    // A translation the app can't look up, so the Reading tab offers to paste its text.
    bool addPastedNlt()
    {
        BibleTranslation nlt;
        nlt.abbrev = QStringLiteral("NLT");
        nlt.name = QStringLiteral("Pasted Test Bible");
        nlt.source = QStringLiteral("pasted");
        nlt.licenseBasis = QStringLiteral("quotation_limits");
        nlt.attributionShort = QStringLiteral("NLT");
        if (!TranslationStore(*m_songs->library()).save(nlt).ok)
            return false;
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        bibles->setBiblesPath(bibles->biblesPath());   // reads the registry again
        return true;
    }

    // A bibles.sqlite holding Romans 8:28–39 as each of `abbrevs`.
    QString buildBibles(const QStringList &abbrevs)
    {
        QByteArray usfx(kRomans8);
        QBuffer in(&usfx);
        in.open(QIODevice::ReadOnly);
        const UsfxImport imported = importUsfx(in);
        QList<std::pair<QString, UsfxImport>> bibles;
        for (const QString &abbrev : abbrevs)
            bibles.append({abbrev, imported});
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        return writeTestBibles(path, bibles).isEmpty() ? path : QString();
    }

    // Selects the field's text and types `text` over it, as the operator would.
    static void retype(QQuickWindow *window, QQuickItem *field, const QString &text)
    {
        field->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(field, "selectAll"));
        for (const QChar ch : text)
            QTest::keyClick(window, ch.toLatin1());
    }

    static QString regionText(const QVariant &slide, const char *region)
    {
        return slide.toMap().value("content").value<Content>().regions.value(QString::fromLatin1(region)).text;
    }

    ServiceItem storedReading() const
    {
        return ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()))->items.value(0);
    }
};

QTEST_MAIN(ReadingsTest)
#include "tst_readings.moc"
