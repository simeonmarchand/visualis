#include "operatorharness.h"

#include "library/medialibrary.h"
#include "library/songeditor.h"
#include "live/commands.h"
#include "live/livejournal.h"
#include "live/recovery.h"

#include <QQmlComponent>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests of what's live while the operator views, reloads and edits services, with no window.
// They cover another service open for viewing (#163) and the live item kept as on screen after
// another program changed it (#176). The tests call the functions that Show's entry points
// reach. A tile click calls ServiceList::goLive. When the tile is in the live item, the click
// runs the goto_slide command, which is LiveState::goToSlide. Space and Left run next_slide and
// prev_slide, which are LiveState::next and LiveState::previous. Return calls
// ServiceList::takeSelectedLive. The grid in Show mode shows ServiceList::slidesFor.
class ServiceLiveTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Opening another service while an item is on screen leaves that item's service live.
    void openingAnotherServiceKeepsTheLiveOnesName()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->liveServiceIdString(), sunday);

        QVERIFY(m_services->createService("Evening"));
        QCOMPARE(m_live->liveServiceIdString(), sunday);   // Sunday's song is still on screen
        QCOMPARE(m_live->serviceIdString(), sunday);
        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->itemIndex(), 0);
    }

    // Whether Show can list what's live. What's live stays on screen after it's deleted, and then Show can't.
    void whatIsLiveCanBeListedWhileItExists()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QVERIFY(!m_services->canListLive());   // nothing is live
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]) && m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0));
        QVERIFY(m_services->canListLive());
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->canListLive());   // in the service that isn't open

        QVERIFY(m_services->openService(sunday));
        QVERIFY(m_services->removeItem(sunday, m_live->itemIdString()));
        QVERIFY(m_live->hasSlide());
        QVERIFY(!m_services->canListLive());
        QVERIFY(m_services->createService("Night"));
        QVERIFY(!m_services->canListLive());
        QVERIFY(m_services->openService(sunday) && m_services->goLive(0));
        QVERIFY(m_services->canListLive());
        QVERIFY(m_services->removeService(sunday));
        QVERIFY(!m_services->canListLive());

        m_songs->select(songs[1]);
        m_songs->goLive(0);
        QVERIFY(m_services->canListLive());
        QVERIFY(m_songs->removeSong(songs[1]));
        QVERIFY(!m_services->canListLive());
    }

    // Show shows the whole open service until the operator picks a library song. It shows the
    // service again once the operator picks an item or opens a service.
    void aPickedLibrarySongIsShownUntilTheServiceIsPickedAgain()
    {
        makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(!m_services->showsLibrarySong());
        m_services->showLibrarySong();
        QVERIFY(m_services->showsLibrarySong());
        m_services->select(0);
        QVERIFY(!m_services->showsLibrarySong());
        m_services->showLibrarySong();
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(!m_services->showsLibrarySong());
    }

    // An automatic step (#377) moves the selection only if it was on the item that was live, and never
    // changes what Show lists. The operator's own Next does both, as before.
    void anAutomaticStepLeavesTheOperatorsSelection()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2", "Song 3", "Song 4"});
        QVERIFY(m_services->createService("Sunday"));
        for (const QString &song : songs)
            QVERIFY(m_services->addSong(song));
        const auto toTheNextItem = [this] {
            return m_live->goToSlide(m_live->slideCount() - 1) && m_live->takeAutoStep(SlideAdvance::Then::NextItem);
        };
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_services->selectedIndex(), 0);
        QVERIFY(toTheNextItem());
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_services->selectedIndex(), 1);

        m_services->pick(3);
        QVERIFY(toTheNextItem());
        QCOMPARE(m_live->itemIndex(), 2);
        QCOMPARE(m_services->selectedIndex(), 3);

        QVERIFY(m_services->goLive(0));
        m_services->showLibrarySong();
        QVERIFY(toTheNextItem());
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(m_services->showsLibrarySong());

        QVERIFY(m_live->goToSlide(m_live->slideCount() - 1));
        QVERIFY(m_live->next());
        QCOMPARE(m_services->selectedIndex(), 2);
        QVERIFY(!m_services->showsLibrarySong());
    }

    void songItemsNameTheirSong()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addHeader(m_services->openId(), "Offering"));
        const QVariantList items = m_services->items();
        QCOMPARE(items[0].toMap().value("songId").toString(), songs[0]);
        QCOMPARE(items[1].toMap().value("songId").toString(), QString());
    }

    // Opening a service only views it. Next has nothing to step through until an item goes live.
    void viewingAServiceDoesNotArmNext()
    {
        makeSundayService();
        QCOMPARE(m_live->nextItemIdString(), QString());
        QVERIFY(!m_live->next());
        QVERIFY(!m_live->hasSlide());
        QCOMPARE(m_live->itemIdString(), QString());
    }

    // #163: viewing service B while A is live doesn't change A's slide, A's background, or what
    // Next and Previous do. Taking an item of B live is one LiveState change with B's default
    // background, and Next then steps through B.
    void browsingAnotherServiceDoesNotChangeLiveBackgroundOrNext()
    {
        QVERIFY(m_songs->createFromPaste("Song 1", "Verse 1\nSunday one a\n\nSunday one b\n\nChorus\nSunday one c\n"));
        const QString song1 = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Song 2", "Verse 1\nSunday two a\n\nSunday two b\n"));
        const QString song2 = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Song 3", "Verse 1\nEvening three a\n\nEvening three b\n\nChorus\nEvening three c\n"));
        const QString song3 = m_songs->selectedId();
        QVERIFY(m_songs->createFromPaste("Song 4", "Verse 1\nEvening four a\n\nEvening four b\n"));
        const QString song4 = m_songs->selectedId();
        const QString eveningBg = importStill("EveningBg.png");
        QVERIFY(!eveningBg.isEmpty());

        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addSong(song3));
        QVERIFY(m_services->addSong(song4));
        QVERIFY(m_services->setServiceBackground(evening, eveningBg));

        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(song1));
        QVERIFY(m_services->addSong(song2));

        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->currentText(), QStringLiteral("Sunday one a"));
        QCOMPARE(m_live->nextText(), QStringLiteral("Sunday one b"));
        QCOMPARE(m_live->backgroundId(), QString());

        QVERIFY(m_services->openService(evening));
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->currentText(), QStringLiteral("Sunday one a"));
        QCOMPARE(m_live->backgroundId(), QString());

        // Next within Sunday's Song 1 never uses Evening's default background.
        QVERIFY(m_live->next());
        QCOMPARE(m_live->currentText(), QStringLiteral("Sunday one b"));
        QCOMPARE(m_live->backgroundId(), QString());
        QVERIFY(m_live->next());
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->backgroundId(), QString());

        // From Song 1's last slide, Next goes to Sunday's Song 2, and Previous goes back to Song 1.
        QVERIFY(m_live->next());
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 2"));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->currentText(), QStringLiteral("Sunday two a"));
        QCOMPARE(m_live->backgroundId(), QString());
        QVERIFY(m_live->previous());
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(m_services->openId(), evening);

        QSignalSpy liveChanges(m_live, &LiveState::changed);
        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(liveChanges.count(), 1);
        QCOMPARE(m_live->serviceIdString(), evening);
        QCOMPARE(m_live->liveServiceIdString(), evening);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 3"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Evening three a"));
        QCOMPARE(m_live->nextText(), QStringLiteral("Evening three b"));
        QCOMPARE(m_live->backgroundId(), eveningBg);

        QVERIFY(m_live->next());
        QVERIFY(m_live->next());
        QCOMPARE(m_live->slideIndex(), 2);
        QVERIFY(m_live->next());
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 4"));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->currentText(), QStringLiteral("Evening four a"));
    }

    // #163: Return on a header in a viewed service leaves the live service unchanged. Return on a
    // song item makes the viewed service live.
    void goingLiveOnAHeaderInAViewedServiceDoesNotDisturbWhatsLive()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0, 0));

        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addHeader(evening, "Worship"));
        QVERIFY(m_services->addSong(songs[1]));

        m_services->select(0);   // the header
        QVERIFY(!m_services->takeSelectedLive());
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));

        m_services->select(1);   // Song 2
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->serviceIdString(), evening);
        QCOMPARE(m_live->liveServiceIdString(), evening);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 2"));
    }

    // An accidental Return must not send the song on screen back to its first slide (#579).
    void returnOnTheLiveItemDoesNothingWhileTheAudienceSeesIt()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(0, 1));
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);
        QVERIFY(!m_services->takeSelectedLive());
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(wentLive.count(), 0);

        m_services->select(1);   // any other item starts at its first slide
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    void returnBringsBackTheSlideThatWasLive_data()
    {
        QTest::addColumn<QString>("command");
        for (const char *command : {"clear_text", "clear_all", "black", "logo"})
            QTest::newRow(command) << QString(command);
    }
    void returnBringsBackTheSlideThatWasLive()
    {
        QFETCH(QString, command);
        makeSundayService();
        m_live->setLogo(QUuid(importStill("Logo.png")));
        QVERIFY(m_services->goLive(0, 1));
        QVERIFY(visualis::runCommand(*m_live, command));
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
        QVERIFY(!m_services->takeSelectedLive());
    }

    // Bringing a slide back doesn't restart the item, so its time keeps counting and its video plays on.
    void returnDoesNotRestartTheLiveItem()
    {
        makeSundayService();
        QVERIFY(m_services->setItemBackground(m_services->openId(), itemField(0, "id"), importStill("Blue.png")));
        QDateTime now = QDateTime::currentDateTimeUtc();
        m_live->setClock([&now] { return now; });
        QVERIFY(m_services->goLive(0, 1));
        const LiveItemTiming timing = m_live->itemTiming();
        const BackgroundLayer background = m_live->background();
        QVERIFY(!timing.isNull() && !background.background.isNull());

        now = now.addSecs(600);
        QVERIFY(m_live->goToBlack());
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->itemTiming(), timing);
        QVERIFY(m_live->background() == background);
        m_live->setClock([] { return QDateTime::currentDateTimeUtc(); });
    }

    // The audience still sees a song after it is deleted, so Return can bring it back too.
    void returnBringsBackASongThatWasDeleted()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(0, 1));
        const QString shown = m_live->currentText();
        QVERIFY(m_songs->removeSong(itemField(0, "songId")));
        m_services->select(0);
        QVERIFY(m_live->goToBlack());
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->currentText(), shown);
    }

    // Return acts on the mark that the operator sees. Another picture replaced the item's picture, so
    // the item's tile says CLEARED and Return puts the item's picture back.
    void returnPutsBackAReplacedPicture()
    {
        const QString blue = importStill("Blue.png"), red = importStill("Red.png", Qt::red);
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addMedia(m_services->openId(), blue, "Blue", -1));
        m_services->select(0);
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->backgroundId(), blue);
        QVERIFY(!m_services->takeSelectedLive());
        QVERIFY(m_live->pickBackground(red));
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->backgroundId(), blue);
    }

    // A lower third that only the livestream shows is marked STREAM. It is already where it should be.
    void returnLeavesALivestreamOnlyLowerThirdAlone()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Speaker", "Jane Doe"));
        const QString id = itemField(0, "id");
        QVERIFY(m_services->setItemTemplate(sunday, id, visualis::builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)));
        QVERIFY(m_services->setItemLowerThirdRoute(sunday, id, "livestream"));
        m_services->select(0);
        QVERIFY(m_services->takeSelectedLive());
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);
        QVERIFY(!m_services->takeSelectedLive());
        QCOMPARE(wentLive.count(), 0);
        m_live->clearLowerThird();
        QVERIFY(m_services->takeSelectedLive());
        QVERIFY(!m_live->lowerThirdCleared());
    }

    // After a crash, the live item can be restored with no slide on.
    void returnStartsALiveItemThatHasNoSlideOn()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(0, 1));
        const LiveItem item = m_live->item();
        QVERIFY(m_live->restore(item, -1, false, {}, m_live->serviceId()));
        QCOMPARE(m_live->slideIndex(), -1);
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // A song can be in two services. The copy in the open service isn't the one on screen.
    void returnOnAnotherServicesItemStartsAtItsFirstSlide()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0, 1));
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->addSong(songs[0]));
        m_services->select(0);
        QVERIFY(m_services->takeSelectedLive());
        QCOMPARE(m_live->liveServiceIdString(), m_services->openId());
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // #163: editing a song used by the live service updates what's live, even while another
    // service is open for viewing.
    void editsToTheLiveServicesSongReachLiveWhileViewingAnotherService()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0, 0));
        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addSong(songs[1]));

        editLyrics(songs[0], "Verse 1\nUpdated live lyric\n");
        QCOMPARE(m_services->openId(), evening);
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->currentText(), QStringLiteral("Updated live lyric"));
    }

    // Another program replaces Song 2's item with a new item that plays Song 4 while Song 1 is
    // live. After the service is reopened, the list has the new item, and taking that row live
    // uses the new item (#176).
    void anItemChangedOutsideGoesLiveAsShown()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(0, 0));
        const QString replaced = itemField(1, "id");
        const QString added = QUuid::createUuid().toString(QUuid::WithoutBraces);
        writeOutside("INSERT INTO service_item (id, service_id, position, kind, title, ref_id, arrangement_id, "
                     "custom_sequence, body, service_position, pco_item_id, overrides, import_snapshot, pco_removed) "
                     "SELECT ?, service_id, position, kind, 'Song 4', ?, '', custom_sequence, body, service_position, "
                     "pco_item_id, overrides, import_snapshot, pco_removed FROM service_item WHERE id = ?",
                     {added, itemField(4, "songId"), replaced});
        writeOutside("DELETE FROM service_item WHERE id = ?", {replaced});
        reopen();
        QCOMPARE(itemField(1, "id"), added);

        QVERIFY(m_services->goLive(1, 1));
        QCOMPARE(m_live->itemIdString(), added);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 4"));
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Another program moves Song 2 ahead of Song 1 while Song 2 is live at its last slide. After
    // the service is reopened, the live item stays at its slide, and Next follows the stored
    // order (#176).
    void nextFollowsAnOutsideReorder()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(1, 2));
        writeOutside("UPDATE service_item SET position = 1 - position WHERE id IN (?, ?)",
                     {itemField(0, "id"), itemField(1, "id")});
        reopen();
        QCOMPARE(itemField(0, "title"), QStringLiteral("Song 2"));
        QCOMPARE(m_live->itemIdString(), itemField(0, "id"));
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->nextItemIdString(), itemField(1, "id"));

        QVERIFY(m_live->next());
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // Another program removes Song 2 while Song 1 is live at its last slide. Reopening the
    // service changes nothing on screen, and Next then skips to Song 3 (#176).
    void nextSkipsAnItemRemovedOutside()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(0, 2));
        const QString text = m_live->currentText();
        writeOutside("DELETE FROM service_item WHERE id = ?", {itemField(1, "id")});
        reopen();
        QCOMPARE(itemField(2, "title"), QStringLiteral("Song 3"));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->currentText(), text);
        QCOMPARE(m_live->nextItemIdString(), itemField(2, "id"));

        QVERIFY(m_live->next());
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 3"));
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // Reloading the live service never changes the screen, even when another program changed
    // the live item. The live item keeps the slides that are on screen, so a move within it
    // stays in that copy. The stored item shows once the service is reopened with another item
    // live (#176).
    void reloadingTheLiveServiceLeavesTheScreenAlone()
    {
        makeSundayService();
        const QString other = otherSong(*m_songs);
        QVERIFY(m_services->goLive(0, 1));
        const QString text = m_live->currentText();
        const QString background = m_live->backgroundId();
        const QString live = itemField(0, "id");

        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, live});
        reopen();
        QCOMPARE(m_live->currentText(), text);
        QCOMPARE(m_live->backgroundId(), background);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->itemIdString(), live);
        QCOMPARE(slideText(0, 1), text);

        QVERIFY(m_live->goToSlide(0));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->currentText(), slideText(0, 0));

        QVERIFY(m_services->goLive(1, 0));
        reopen();
        QCOMPARE(slideText(0, 0), QStringLiteral("Uno"));
        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Uno"));
    }

    // Edits to other items keep the live item as on screen after another program changed it,
    // while Next follows the stored list. An edit of the live item itself loads the stored item
    // (#176 review).
    void unrelatedEditsKeepTheLiveItemAsShown()
    {
        makeSundayService();
        const QString other = otherSong(*m_songs);
        const QString sunday = m_services->openId();
        QVERIFY(m_services->goLive(0, 1));
        const QString text = m_live->currentText();
        const QString live = itemField(0, "id");
        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, live});
        reopen();

        QVERIFY(m_services->moveItem(4, 1));   // Song 4 right after the live item
        QVERIFY(m_services->addHeader(sunday, "Closing"));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->currentText(), text);
        QCOMPARE(slideText(0, 1), text);
        QVERIFY(m_live->goToSlide(2));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(itemField(1, "title"), QStringLiteral("Closing"));   // added after the selected item
        QCOMPARE(itemField(2, "title"), QStringLiteral("Song 4"));
        QCOMPARE(m_live->nextItemIdString(), itemField(2, "id"));

        const QString blue = importStill("Blue.png");
        QVERIFY(!blue.isEmpty());
        QVERIFY(m_services->setItemBackground(sunday, live, blue));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Dos"));
        QVERIFY(m_live->next());   // Dos is Other's last slide
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 4"));
    }

    // A service that this app just wrote, here a Planning Center import, opens as stored. The
    // live item shows its new rendering at once, as it did before #176.
    void anAddedServiceUpdatesTheLiveItem()
    {
        makeSundayService();
        const QString other = otherSong(*m_songs);
        QVERIFY(m_services->goLive(0, 1));
        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, itemField(0, "id")});
        QVERIFY(m_services->openAdded(m_services->openId()));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Dos"));
        QCOMPARE(slideText(0, 1), QStringLiteral("Dos"));
    }

    // Relinking the kept live item to another song counts as an edit of it. The screen and the
    // service's slides show the new song at once (#176 review).
    void relinkingTheKeptLiveItemShowsTheNewSong()
    {
        makeSundayService();
        const QString other = otherSong(*m_songs);
        QVERIFY(m_services->goLive(0, 1));
        reopen();

        QVERIFY(m_services->relinkSong(m_services->openId(), itemField(0, "id"), other));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Other"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Dos"));
        QCOMPARE(slideText(0, 1), QStringLiteral("Dos"));
    }

    // Once the kept live item is removed, the app stops keeping it. If another program then puts
    // an item back under the same id, an unrelated edit shows that item as stored (#176 review).
    void removingTheKeptLiveItemStopsKeepingIt()
    {
        makeSundayService();
        const QString other = otherSong(*m_songs);
        const QString sunday = m_services->openId();
        QVERIFY(m_services->goLive(0, 1));
        reopen();
        const QString live = itemField(0, "id");
        QVERIFY(m_services->removeItem(sunday, live));

        writeOutside("INSERT INTO service_item (id, service_id, position, kind, title, ref_id, arrangement_id, "
                     "custom_sequence, body, service_position, pco_item_id, overrides, import_snapshot, pco_removed) "
                     "SELECT ?, service_id, -1, kind, 'Other', ?, '', custom_sequence, body, service_position, "
                     "pco_item_id, overrides, import_snapshot, pco_removed FROM service_item WHERE id = ?",
                     {live, other, itemField(0, "id")});
        QVERIFY(m_services->renameService(sunday, "Sunday morning"));
        QCOMPARE(itemField(0, "id"), live);
        QCOMPARE(slideText(0, 0), QStringLiteral("Uno"));
    }

    // An edit of the kept live item's song shows at once. The app renders it from the item as it
    // went live, not as another program has stored the item since. This also holds while another
    // service is open.
    void editsToTheKeptLiveItemsSongReachLive()
    {
        makeSundayService();
        const QString other = otherSong(*m_songs);
        const QString song1 = itemField(0, "songId");
        QVERIFY(m_services->goLive(0, 0));
        writeOutside("UPDATE service_item SET ref_id = ?, title = 'Other' WHERE id = ?", {other, itemField(0, "id")});
        reopen();
        QVERIFY(m_services->createService("Evening"));

        editLyrics(song1, "Verse 1\nUpdated live lyric\n");
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Updated live lyric"));
    }

    // Crash recovery keeps the journal's live item on screen and in the service's slides, though
    // another program changed that item in storage. Next follows the service as stored
    // (#176 review).
    void crashRecoveryKeepsTheJournalsLiveItem()
    {
        const QString folder = m_dir.filePath(QStringLiteral("recover-%1").arg(++m_libraries));
        const QString journal = m_dir.filePath(QStringLiteral("recover-%1.json").arg(m_libraries));
        QString other;
        QString text;
        QString liveItem;
        QString removed;
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QStringList ids;
            for (const QString &title : {"Song 1", "Song 2", "Song 3"}) {
                QVERIFY(songs.createFromPaste(title, kLyrics));
                ids << songs.selectedId();
            }
            other = otherSong(songs);

            LiveState live;
            Recovery recovery;
            recovery.start(journal, &live);
            ServiceList services(&songs, &live);
            QVERIFY(services.createService("Sunday"));
            for (const QString &id : ids)
                QVERIFY(services.addSong(id));
            QVERIFY(services.goLive(0, 1));
            text = live.currentText();
            liveItem = services.items()[0].toMap().value("id").toString();
            removed = services.items()[1].toMap().value("id").toString();
            // The process dies here without recovery.finish().
        }
        {
            OtherProgram program(folder);
            QSqlQuery q(program.database());
            QVERIFY(q.exec(QStringLiteral("UPDATE service_item SET ref_id = '%1' WHERE id = '%2'").arg(other, liveItem)));
            QVERIFY(q.exec(QStringLiteral("DELETE FROM service_item WHERE id = '%1'").arg(removed)));
        }

        SongLibrary songs;
        QVERIFY(songs.openLibrary(folder));
        MediaLibrary media(&songs);   // so resumeLive's media check runs
        LiveState live;
        ServiceList services(&songs, &live, &media);
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();

        QCOMPARE(live.songTitle(), QStringLiteral("Song 1"));
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.currentText(), text);
        QCOMPARE(services.selectedIndex(), 0);
        QCOMPARE(services.slidesFor(0).value(1).toMap().value("text").toString(), text);
        QVERIFY(live.next());
        QVERIFY(live.next());
        QCOMPARE(live.songTitle(), QStringLiteral("Song 3"));
    }

    // A journal from before #93 names the live item but not its song. Recovery keeps the item
    // live, and a later song change doesn't lose its slides or mark its song as deleted
    // (#176 review).
    // With a "This service" order, where the arrangement is the item's id, the app can't render
    // the item again, so the stored item replaces it.
    void aJournalFromBefore93KeepsItsSlidesThroughASongChange_data()
    {
        QTest::addColumn<bool>("customOrder");
        QTest::newRow("arrangement") << false;
        QTest::newRow("custom order") << true;
    }

    void aJournalFromBefore93KeepsItsSlidesThroughASongChange()
    {
        QFETCH(bool, customOrder);
        const QString folder = m_dir.filePath(QStringLiteral("recover-%1").arg(++m_libraries));
        const QString journal = m_dir.filePath(QStringLiteral("recover-%1.json").arg(m_libraries));
        QString text;
        QString other;
        QString liveItem;
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(songs.createFromPaste("Song 1", kLyrics));
            const QString song1 = songs.selectedId();
            other = otherSong(songs);
            LiveState live;
            ServiceList services(&songs, &live);
            QVERIFY(services.createService("Sunday"));
            QVERIFY(services.addSong(song1));
            if (customOrder) {   // a "This service" order: Chorus first
                const QString sunday = services.openId();
                OtherProgram program(folder);
                QSqlQuery q(program.database());
                QVERIFY(q.exec(QStringLiteral("UPDATE service_item SET custom_sequence = '[\"Chorus\",\"Verse 1\"]' "
                                              "WHERE id = '%1'").arg(services.items()[0].toMap().value("id").toString())));
                QVERIFY(services.createService("Elsewhere"));
                QVERIFY(services.openService(sunday));
            }
            QVERIFY(services.goLive(0, 1));
            QCOMPARE(live.arrangementId() == live.itemId(), customOrder);   // the item's own order
            text = live.currentText();
            liveItem = live.itemIdString();
            LiveSnapshot old;   // as written before #93: the song, no service item
            old.song = live.song();
            old.item = live.itemId();
            old.arrangement = live.arrangementId();
            old.service = live.serviceId();
            old.slideIndex = 1;
            old.savedAt = QDateTime::currentDateTimeUtc();
            QVERIFY(writeJournal(journal, old));
        }
        if (!customOrder) {   // the journal's copy is kept, whatever is stored now
            OtherProgram program(folder);
            QSqlQuery q(program.database());
            QVERIFY(q.exec(QStringLiteral("UPDATE service_item SET ref_id = '%1' WHERE id = '%2'").arg(other, liveItem)));
        }

        SongLibrary songs;
        QVERIFY(songs.openLibrary(folder));
        MediaLibrary media(&songs);
        LiveState live;
        ServiceList services(&songs, &live, &media);
        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();
        QCOMPARE(live.currentText(), text);

        QVERIFY(songs.createFromPaste("Song 2", kLyrics));   // a song change
        QCOMPARE(live.heldBack(), QString());
        QCOMPARE(live.currentText(), text);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(services.slidesFor(0).value(1).toMap().value("text").toString(), text);
    }

    // #163: crash recovery restores the live service's item, and Next continues in that service.
    // The service that was being viewed stays open.
    void crashRecoveryRestoresTheLiveServiceAndReopensTheViewedOne()
    {
        const QString folder = m_dir.filePath(QStringLiteral("recover-%1").arg(++m_libraries));
        const QString journal = m_dir.filePath(QStringLiteral("recover-%1.json").arg(m_libraries));
        QString sunday;
        QString evening;
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(songs.createFromPaste("Song 1", kLyrics));
            const QString song1 = songs.selectedId();
            QVERIFY(songs.createFromPaste("Song 2", kLyrics));
            const QString song2 = songs.selectedId();
            QVERIFY(songs.createFromPaste("Song 3", kLyrics));
            const QString song3 = songs.selectedId();

            LiveState live;
            Recovery recovery;
            recovery.start(journal, &live);
            ServiceList services(&songs, &live);

            QVERIFY(services.createService("Sunday"));
            sunday = services.openId();
            QVERIFY(services.addSong(song1));
            QVERIFY(services.addSong(song2));
            QVERIFY(services.goLive(0, 1));

            QVERIFY(services.createService("Evening"));
            evening = services.openId();
            QVERIFY(services.addSong(song3));
            QCOMPARE(services.openId(), evening);
            QCOMPARE(live.serviceIdString(), sunday);
            // The process dies here without recovery.finish().
        }

        SongLibrary songs;
        QVERIFY(songs.openLibrary(folder));
        LiveState live;
        ServiceList services(&songs, &live);
        QCOMPARE(services.openId(), evening);   // reopened the viewed service

        Recovery recovery;
        QVERIFY(recovery.start(journal, &live));
        services.resumeLive();

        QCOMPARE(services.openId(), evening);
        QCOMPARE(live.serviceIdString(), sunday);
        QCOMPARE(live.liveServiceIdString(), sunday);
        QCOMPARE(live.itemIndex(), 0);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.songTitle(), QStringLiteral("Song 1"));

        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 2);
        QVERIFY(live.next());
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.songTitle(), QStringLiteral("Song 2"));
        QCOMPARE(services.openId(), evening);
    }

private:
    // Adds a two-slide song "Other", with slides Uno and Dos, to `songs` and returns its id.
    static QString otherSong(SongLibrary &songs)
    {
        if (!songs.createFromPaste("Other", "Verse 1\nUno\n\nChorus\nDos\n"))
            qFatal("couldn't create the test song");
        return songs.selectedId();
    }

    // Returns the text of slide `slide` of item `index` as Show's grid shows it.
    QString slideText(int index, int slide) const
    {
        return m_services->slidesFor(index).value(slide).toMap().value("text").toString();
    }

    // Saves `lyrics` for song `songId` the way the song editor does.
    void editLyrics(const QString &songId, const QString &lyrics)
    {
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        std::unique_ptr<SongEditor> editor(qobject_cast<SongEditor *>(component.create()));
        if (!editor)
            qFatal("no song editor: %s", qPrintable(component.errorString()));
        editor->setSongId(songId);
        editor->applyLyrics(lyrics);
        if (!editor->flush())
            qFatal("the song editor didn't save");
    }
};

QTEST_MAIN(ServiceLiveTest)
#include "tst_servicelive.moc"
