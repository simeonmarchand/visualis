#include "library/heldtyping.h"
#include "library/libraryexporter.h"
#include "library/reflowtyping.h"
#include "library/songeditor.h"
#include "live/airguard.h"
#include "operatorharness.h"
#include "song/songjson.h"
#include "song/songtext.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QSignalSpy>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests typing in Reflow while its song is live (#581), with no window. The songs come from makeSundayService.
// Its items 0, 1, 3 and 4 are Songs 1 to 4. settle() does what the typing pause does, so no test waits for it.
class HeldTypingTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        makeSundayService();
        openSession();
    }

    void cleanup()
    {
        m_typing.reset();
        m_editor.reset();
        m_engine.reset();
    }

    // --- When typing is held

    void aSongThatIsNotLiveSavesAsYouType()
    {
        type(song(0), "My chains are gone", "Typed");
        QVERIFY(!m_typing->held());
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    void aSongLiveFromTheServiceIsHeld()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_typing->held());
        QVERIFY(m_held->holds(song(0)));
        QCOMPARE(m_typing->summary(), QStringLiteral("Changes not on screen"));
        QCOMPARE(m_typing->message(), QStringLiteral("The audience doesn't see your changes yet."));
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
        QVERIFY(!m_editor->lyrics().contains("Typed"));   // the preview shows what the audience sees
    }

    // The song's live copy doesn't take edits (#44).
    void aSongLiveFromTheLibrarySavesAsYouType()
    {
        m_songs->select(song(0));
        QVERIFY(m_songs->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(!m_typing->held());
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
    }

    void typingBackToTheSavedTextHoldsNothing()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_typing->held());
        m_typing->typed(before);
        m_typing->settle();
        QVERIFY(!m_typing->held());
        QCOMPARE(m_typing->message(), QString());
    }

    // --- Apply and Discard

    void applySavesItAndTheAudienceSeesIt()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(!m_typing->held());
        QVERIFY(stored(song(0)).contains("Typed"));
        QTRY_VERIFY(m_live->currentText().contains("Typed"));
        QVERIFY(m_typing->text().contains("Typed"));
    }

    // The operator presses Cmd+Return right after a key, before the pause.
    void applyTakesTypingThatHasNotPausedYet()
    {
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    void discardGoesBackToTheSavedText()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "Typed");
        QSignalSpy reset(m_typing.get(), &ReflowTyping::textReset);
        m_held->discard(song(0));
        QVERIFY(!m_typing->held());
        QCOMPARE(m_typing->text(), before);
        QCOMPARE(reset.count(), 1);
        QCOMPARE(stored(song(0)), before);
    }

    // --- Leaving and coming back, and going live or not

    void anotherSongKeepsItHeld()
    {
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));   // before the pause
        QVERIFY(!m_typing->held());
        QVERIFY(m_held->holds(song(0)));
        QCOMPARE(m_typing->text(), m_editor->lyrics());
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(!stored(song(1)).contains("Typed"));
        m_editor->setSongId(song(0));
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
    }

    void aSongThatStopsBeingLiveIsSaved()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_services->goLive(1));
        QTRY_VERIFY(!m_typing->held());
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
    }

    void aSongThatStopsBeingLiveIsSavedWhileAnotherIsOpen()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        QVERIFY(m_services->goLive(3));
        QTRY_VERIFY(!m_held->holds(song(0)));
        QVERIFY(stored(song(0)).contains("Typed"));
        QCOMPARE(m_editor->songId(), song(1));
    }

    // The song stays live after a change to another slide, a clear or black.
    void movingThroughTheSongKeepsItHeld()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_live->goToSlide(1));
        m_live->clearText();
        m_live->goToBlack();
        settleEvents();
        QVERIFY(m_typing->held());
        QVERIFY(!stored(song(0)).contains("Typed"));
    }

    void aSongThatGoesLiveDuringThePauseStaysAsItWentLive()
    {
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(m_services->goLive(0));
        const QString live = m_live->currentText();
        m_typing->settle();
        QVERIFY(m_typing->held());
        QCOMPARE(m_live->currentText(), live);
        QVERIFY(!stored(song(0)).contains("Typed"));
    }

    // --- The song changed after the typing began

    void newerLyricsAreNeverReplacedUnasked()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        saveElsewhere(song(0), "My chains are gone", "Newer");
        QTRY_VERIFY(m_typing->message().contains("changed"));
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));

        QVERIFY(m_services->goLive(1));   // not saved by itself either
        settleEvents();
        QVERIFY(m_typing->held());
        QVERIFY(stored(song(0)).contains("Newer"));
        QVERIFY(!stored(song(0)).contains("Typed"));

        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));   // the operator has read the message
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(!stored(song(0)).contains("Newer"));
    }

    // Apply finds the change before the app has shown it, so Apply reports the change first.
    void applyStopsAtAChangeItHasNotShown()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        saveElsewhere(song(0), "My chains are gone", "Newer");
        QVERIFY(!m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(m_typing->message().contains("changed"));
        QVERIFY(stored(song(0)).contains("Newer"));
        m_held->discard(song(0));
        QVERIFY(m_typing->text().contains("Newer"));
    }

    // Undo and Redo bring back typing from before the change, so it's still held against the older lyrics.
    void typingBroughtBackByUndoStillKnowsTheSongChanged_data()
    {
        QTest::addColumn<bool>("discard");
        QTest::newRow("Discard, Undo") << true;
        QTest::newRow("Undo, Redo") << false;
    }
    void typingBroughtBackByUndoStillKnowsTheSongChanged()
    {
        QFETCH(bool, discard);
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        saveElsewhere(song(0), "My chains are gone", "Newer");
        QTRY_VERIFY(m_typing->message().contains("changed"));
        if (discard)
            m_held->discard(song(0));
        else
            m_typing->undo();
        QVERIFY(!m_typing->held());
        QVERIFY(m_typing->text().contains("Newer"));
        if (discard)
            m_typing->undo();
        else
            m_typing->redo();
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY2(m_typing->message().contains("changed"), qPrintable(m_typing->message()));

        QVERIFY(m_services->goLive(1));
        settleEvents();
        QVERIFY(stored(song(0)).contains("Newer"));
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(m_typing->held());
    }

    // An import changed the song while nothing was held, so the session still has the older lyrics.
    void typingOnAnOlderCopyNeverReplacesNewerWords_data()
    {
        QTest::addColumn<bool>("undoDiscard");
        QTest::newRow("Discard, then Undo") << true;
        QTest::newRow("typing in a song that isn't live") << false;
    }
    void typingOnAnOlderCopyNeverReplacesNewerWords()
    {
        QFETCH(bool, undoDiscard);
        if (undoDiscard) {
            QVERIFY(m_services->goLive(0));
            type(song(0), "Amazing grace", "Typed");
            m_held->discard(song(0));
        }
        saveElsewhere(song(0), "My chains are gone", "Newer");
        if (undoDiscard) {
            QVERIFY(m_services->goLive(1));
            settleEvents();
            m_typing->undo();
        } else {
            type(song(0), "Amazing grace", "Typed");
        }
        settleEvents();
        QVERIFY(stored(song(0)).contains("Newer"));
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
        QCOMPARE(m_typing->summary(), QStringLiteral("Song changed elsewhere"));
        m_typing->undo();
        QVERIFY(m_typing->text().contains("Newer"));
        QVERIFY(!m_typing->held());
    }

    // The same with only the credits changed. There is nothing to choose, so both are kept.
    void typingOnAnOlderCopyKeepsNewerCredits()
    {
        Song edited = *m_songs->loadSong(QUuid::fromString(song(0)));
        edited.credits.authors = "Newton";
        QVERIFY(m_songs->saveSong(edited).ok);
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(!m_typing->held());
        const Song now = *m_songs->loadSong(QUuid::fromString(song(0)));
        QVERIFY(lyricsText(now).contains("Typed"));
        QCOMPARE(now.credits.authors, QStringLiteral("Newton"));
    }

    void aChangeToTheRestOfTheSongIsKept()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        Song edited = *m_songs->loadSong(QUuid::fromString(song(0)));
        edited.credits.authors = "Newton";
        QVERIFY(m_songs->saveSong(edited).ok);
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        const Song now = *m_songs->loadSong(QUuid::fromString(song(0)));
        QVERIFY(lyricsText(now).contains("Typed"));
        QCOMPARE(now.credits.authors, QStringLiteral("Newton"));
    }

    // Edit mode or Quick Edit makes an edit through the same session during the typing pause.
    void aSessionEditDuringThePauseKeepsBoth()
    {
        typeOnly(song(0), "Amazing grace", "Typed");
        m_editor->renameGroup(m_editor->groups().last().toMap().value("id").toString(), "Tag");
        settleEvents();
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->message().contains("changed"));
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(stored(song(0)).contains("[Tag]"));
        QVERIFY(!stored(song(0)).contains("Typed"));
    }

    void aDeletedSongsTypingCanBeCopied()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        const QString deleted = song(0);
        QVERIFY(m_editor->deleteSong());
        QTRY_VERIFY(m_held->deletedMessage().contains("Song 1"));
        QVERIFY(!m_typing->held());
        m_held->copyDeleted();
        QVERIFY(QGuiApplication::clipboard()->text().contains("Typed"));
        QVERIFY(!m_held->deletedMessage().isEmpty());   // until it's dismissed
        m_held->dismissDeleted();
        QCOMPARE(m_held->deletedMessage(), QString());
        QVERIFY(!m_held->holds(deleted));
    }

    void typingInThePauseSurvivesADelete()
    {
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(m_editor->deleteSong());
        QTRY_VERIFY(m_held->deletedMessage().contains("Song 1"));
    }

    // --- An export (#430)

    // Typing still waiting for the pause goes into the export, but an export never puts typing on screen.
    void anExportHasTypingThatCanBeSaved()
    {
        typeOnly(song(0), "Amazing grace", "Typed");
        LibraryExporter exporter(m_songs);
        QVERIFY(exportedSong(exporter, song(0)).contains("Typed"));
        QVERIFY2(!exporter.report().contains("weren't exported"), qPrintable(exporter.report()));
    }

    void anExportLeavesALiveSongsTypingHeldAndSaysSo()
    {
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        LibraryExporter exporter(m_songs);
        const QString line = "Song \"Song 1\": the latest changes aren't saved yet";

        QVERIFY(!exportedSong(exporter, song(0)).contains("Typed"));
        QVERIFY2(exporter.report().contains(line), qPrintable(exporter.report()));
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));

        exportedSong(exporter, song(1));   // which has no typing
        QVERIFY2(!exporter.report().contains("Song 1"), qPrintable(exporter.report()));

        QTemporaryDir out;
        QVERIFY(exporter.exportTo(QUrl::fromLocalFile(out.path())));   // the whole library
        QTRY_VERIFY(!exporter.running());
        QVERIFY2(exporter.report().contains(line), qPrintable(exporter.report()));
    }

    void anExportNamesASongThatABusyLibraryCouldntSave()
    {
        typeOnly(song(0), "Amazing grace", "Typed");
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        LibraryExporter exporter(m_songs);
        QVERIFY(!exportedSong(exporter, song(0)).contains("Typed"));
        QVERIFY2(exporter.report().contains("Song \"Song 1\": the latest changes aren't saved yet"), qPrintable(exporter.report()));
    }

    // --- A library that can't save

    // Another program has the library while the operator types. The song goes live before the typing could
    // be saved, so it's held from then on.
    void typingThatWaitedForABusyLibraryNeverGoesOnScreen_data()
    {
        QTest::addColumn<bool>("wasLive");
        QTest::newRow("typed before the song was live") << false;
        QTest::newRow("held, then not live for a moment") << true;
    }
    void typingThatWaitedForABusyLibraryNeverGoesOnScreen()
    {
        QFETCH(bool, wasLive);
        if (wasLive) {
            QVERIFY(m_services->goLive(0));
            type(song(0), "Amazing grace", "Typed");
        }
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        if (wasLive) {
            QVERIFY(m_services->goLive(1));
            settleEvents();
        } else {
            type(song(0), "Amazing grace", "Typed");
        }
        QVERIFY(m_services->goLive(0));
        const QString live = m_live->currentText();
        QVERIFY(other.releaseLock());
        QTest::qWait(HeldTyping::kRetryMs + 500);   // past every retry
        QCOMPARE(m_live->currentText(), live);
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
        // Nothing is tried again now, so the bar asks for Apply.
        QCOMPARE(m_typing->summary(), QStringLiteral("Changes not on screen"));
        QCOMPARE(m_typing->message(), QStringLiteral("The audience doesn't see your changes yet."));
        QCOMPARE(m_typing->problem(), QString());
    }

    // The operator chose Apply in Edit's question while the library was busy, and then Cancel.
    void anApplyCanBeWithdrawnWhileTheLibraryIsBusy()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        const QString live = m_live->currentText();
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(m_typing->message().contains("Trying again"));
        m_held->withdrawApply(song(0));
        QCOMPARE(m_typing->message(), QStringLiteral("The audience doesn't see your changes yet."));
        QVERIFY(other.releaseLock());
        QTest::qWait(HeldTyping::kRetryMs + 500);   // past the retry
        QVERIFY(m_typing->held());
        QCOMPARE(m_live->currentText(), live);
        QVERIFY(!stored(song(0)).contains("Typed"));
    }

    void aBusyLibraryGetsItLater()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        {
            OtherProgram other(m_songs->folder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(m_services->goLive(3));
            settleEvents();
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(m_held->holds(song(0)));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY(!m_held->holds(song(0)));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    // The operator chose Apply, so it's saved once the library is free, even though the song is live. The file
    // keeps it until then.
    void applyInABusyLibraryKeepsTheFileUntilItIsSaved()
    {
        const QString path = m_dir.filePath("busy.json");
        m_held->start(path);
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        {
            OtherProgram other(m_songs->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!m_held->apply(song(0), m_held->changeFor(song(0))));   // not saved yet
            QVERIFY(m_typing->held());
            QVERIFY2(m_typing->message().startsWith("Not saved yet"), qPrintable(m_typing->message()));
            QVERIFY(QFile::exists(path));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY(!QFile::exists(path));
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(!m_typing->held());
        m_typing->undo();   // still one step
        QVERIFY(!stored(song(0)).contains("Typed"));
    }

    // The song changes elsewhere before the library takes the Apply. The operator hasn't seen that.
    void applyInABusyLibraryStopsAtANewerChange()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        {
            OtherProgram other(m_songs->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!m_held->apply(song(0), m_held->changeFor(song(0))));
            QVERIFY(other.releaseLock());
        }
        saveElsewhere(song(0), "My chains are gone", "Newer");
        QTest::qWait(HeldTyping::kRetryMs + 500);   // past the retry
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->message().contains("changed"));
        QVERIFY(stored(song(0)).contains("Newer"));
        QVERIFY(!stored(song(0)).contains("Typed"));
    }

    // The operator was told about one change, and there was another before they chose Apply.
    void applyReplacesOnlyTheChangeThatWasShown()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        saveElsewhere(song(0), "My chains are gone", "Newer");
        QTRY_VERIFY(m_typing->message().contains("changed"));
        const int seen = m_held->changeFor(song(0));
        saveElsewhere(song(0), "Newer", "Newest");
        QVERIFY(!m_held->apply(song(0), seen));
        QVERIFY(stored(song(0)).contains("Newest"));
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    void aRefusedSaveWaitsForTheOperator()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        refuseSaves(true);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("held typing in \"Song 1\" was not saved"));
        QVERIFY(m_services->goLive(3));
        settleEvents();
        QVERIFY(m_held->holds(song(0)));
        QVERIFY(m_live->goToSlide(1));   // and isn't tried again at each slide, or this would log it again
        settleEvents();
        refuseSaves(false);
        m_editor->setSongId(song(0));
        QVERIFY2(m_typing->message().startsWith("Couldn't save"), qPrintable(m_typing->message()));
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    void aRefusedApplyIsStillThereAfterLeaving()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        refuseSaves(true);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("held typing in \"Song 1\" was not saved"));
        QVERIFY(!m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY2(m_typing->message().startsWith("Couldn't save"), qPrintable(m_typing->message()));
        QVERIFY(m_typing->held());
        m_editor->setSongId(song(1));
        QVERIFY(m_held->holds(song(0)));
        refuseSaves(false);
        m_editor->setSongId(song(0));
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    // --- Undo

    void undoStepsThroughHeldTyping()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "First");
        m_typing->endTypingStep();
        type(song(0), "how sweet", "Second");
        QVERIFY(m_typing->canUndo());
        m_typing->undo();
        QVERIFY(m_typing->text().contains("First") && !m_typing->text().contains("Second"));
        QVERIFY(m_typing->held());
        m_typing->undo();
        QCOMPARE(m_typing->text(), before);
        QVERIFY(!m_typing->held());
        m_typing->redo();
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("First"));
        QCOMPARE(stored(song(0)), before);
    }

    // Undo in Reflow takes back held typing, which the audience doesn't see. If there is no held typing, it takes
    // back the session's edits. Those can take the live slide off the screen (#594).
    void onlyTheSessionsStepsChangeAir()
    {
        const AirGuard guard(m_live);
        QVERIFY(!m_editor->addGroup("Tag").isEmpty());
        QVERIFY(m_services->goLive(0, int(m_editor->previewSlides().size()) - 1));   // the Tag
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Tag"));
        QVERIFY(m_typing->undoChangesAir(guard.onAir()));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_typing->held());
        QVERIFY(!m_typing->undoChangesAir(guard.onAir()));
        m_typing->undo();
        QVERIFY(!m_typing->redoChangesAir(guard.onAir()));
        QVERIFY(m_typing->undoChangesAir(guard.onAir()));

        // The text field took the typing back itself, less than a pause ago. Undo acts on the session again.
        type(song(0), "Amazing grace", "Typed");
        typeOnly(song(0), "Typed", "Amazing grace");
        m_typing->prepareUndo();
        QVERIFY(m_typing->undoChangesAir(guard.onAir()));
        m_typing->undo();
        QVERIFY(m_live->groupLabel() != QStringLiteral("Tag"));
    }

    // The history starts again when the song opens, but the held typing is still one step.
    void undoWorksAfterComingBack()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        m_editor->setSongId(song(0));
        QVERIFY(m_typing->canUndo());
        m_typing->undo();
        QCOMPARE(m_typing->text(), before);
        QVERIFY(m_typing->canRedo());
        m_typing->redo();
        QVERIFY(m_typing->held());
    }

    void discardCanBeUndone()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_held->discard(song(0));
        QVERIFY(m_typing->canUndo());
        m_typing->undo();
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
    }

    // The Edit menu reads canUndo when it gets historyChanged.
    void applyAfterComingBackTurnsUndoOn()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        m_editor->setSongId(song(0));
        bool menu = m_typing->canUndo();
        connect(m_typing.get(), &ReflowTyping::historyChanged, this, [&] { menu = m_typing->canUndo(); });
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        disconnect(m_typing.get(), &ReflowTyping::historyChanged, this, nullptr);
        QVERIFY(m_typing->canUndo());
        QVERIFY(menu);
    }

    void oneApplyIsOneUndoStep()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "First");
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        type(song(0), "how sweet", "Second");
        m_typing->endTypingStep();
        type(song(0), "the sound", "Third");
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        m_typing->undo();
        QVERIFY(m_typing->text().contains("First") && !m_typing->text().contains("Second"));
        QVERIFY(!stored(song(0)).contains("Third"));
        m_typing->undo();
        QCOMPARE(m_typing->text(), before);
        QCOMPARE(stored(song(0)), before);
        QVERIFY(!m_typing->canUndo());
    }

    // --- Quitting

    void quittingSavesItAndTheOutputsStayAsTheyAre()
    {
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");   // not even paused
        const QString live = m_live->currentText();
        QSignalSpy liveChanged(m_live, &LiveState::changed);
        m_held->finish();
        settleEvents();
        QVERIFY(stored(song(0)).contains("Typed"));
        QCOMPARE(m_live->currentText(), live);
        QCOMPARE(liveChanged.count(), 0);
        QVERIFY(!m_typing->held());
    }

    void quittingSavesASongThatIsNotOpen()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        m_held->finish();
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
    }

    // --- The file that keeps typing through a crash

    void theFileFollowsTheHeldTyping()
    {
        const QString path = m_dir.filePath("held.json");
        m_held->start(path);
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(!QFile::exists(path));
        m_typing->settle();
        QVERIFY(QFile::exists(path));
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QVERIFY(!QFile::exists(path));
        type(song(0), "how sweet", "Again");
        QVERIFY(QFile::exists(path));
        m_held->discard(song(0));
        QVERIFY(!QFile::exists(path));
        type(song(0), "how sweet", "Again");
        QVERIFY(m_services->goLive(1));
        QTRY_VERIFY(!QFile::exists(path));
        QVERIFY(stored(song(0)).contains("Again"));
    }

    void afterACrashItComesBackHeld()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        QVERIFY(!stored(id).contains("Typed"));   // not live now, but it waits for the operator
        m_held->start(path);
        settleEvents();
        QVERIFY(m_held->holds(id));
        QVERIFY(!stored(id).contains("Typed"));

        QVERIFY(m_services->goLive(0));
        m_editor->setSongId(id);
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
        settleEvents();
        QVERIFY(m_typing->held());

        QVERIFY(m_services->goLive(1));   // it was live and no longer is
        QTRY_VERIFY(!m_typing->held());
        QVERIFY(stored(id).contains("Typed"));
        QVERIFY(!QFile::exists(path));
    }

    // The operator never saw the typing, so quitting doesn't save it.
    void typingFromACrashNobodyLookedAtStaysInTheFile()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        m_held->start(path);
        settleEvents();
        m_held->finish();
        QVERIFY(!stored(id).contains("Typed"));
        QVERIFY(QFile::exists(path));
    }

    // The app crashed after it saved the song and before it removed the file.
    void typingTheSongAlreadyHasIsDropped()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        saveElsewhere(id, "Amazing grace", "Typed");
        m_held->start(path);
        QTRY_VERIFY(!m_held->holds(id));
        QVERIFY(!QFile::exists(path));
    }

    void anotherLibraryLeavesItInTheFile()
    {
        const QString id = song(0), folder = m_songs->folder();
        const QString path = crashWhileTyping();
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        m_held->start(path);
        settleEvents();
        QCOMPARE(m_held->deletedMessage(), QString());
        QVERIFY(QFile::exists(path));
        QVERIFY(m_songs->openLibrary(folder));
        m_editor->setSongId(id);
        QVERIFY(m_typing->held());
    }

    // --- Another library

    // Typing is held for the first library's live song. Then the operator opens another library, and something
    // else goes live there.
    void switchingLibraryLeavesTheTypingToItsOwn()
    {
        QVERIFY(m_services->goLive(0));
        const QString id = song(0), folder = m_songs->folder();
        type(id, "Amazing grace", "Typed");
        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        QSignalSpy changed(m_held, &HeldTyping::changed);
        makeSundayService();
        QVERIFY(m_services->goLive(0));
        for (int i = 0; i < 200; ++i)
            QCoreApplication::processEvents();
        QVERIFY2(changed.count() < 20, qPrintable(QString::number(changed.count())));   // it was endless
        QCOMPARE(m_held->deletedMessage(), QString());

        QVERIFY(m_songs->openLibrary(folder));
        QTRY_VERIFY(stored(id).contains("Typed"));   // no longer live, so it's saved there
    }

    void typingInThePauseStaysWithItsOwnLibrary()
    {
        const QString id = song(0), folder = m_songs->folder();
        typeOnly(id, "Amazing grace", "Typed");
        QVERIFY(m_songs->openLibrary(m_dir.filePath("empty")));
        QCOMPARE(m_held->deletedMessage(), QString());
        QVERIFY(m_songs->openLibrary(folder));
        QTRY_VERIFY(stored(id).contains("Typed"));
    }

    // A copy of the library has the same song, with the same id and lyrics.
    void aCopyOfTheLibraryDoesNotGetTheTyping()
    {
        QVERIFY(m_services->goLive(0));
        const QString id = song(0), folder = m_songs->folder(), copy = m_dir.filePath("copy");
        type(id, "Amazing grace", "Typed");
        m_songs->closeLibrary();
        QVERIFY(QDir().mkpath(copy));
        QVERIFY(QFile::copy(folder + "/library.sqlite", copy + "/library.sqlite"));
        QVERIFY(m_songs->openLibrary(copy));
        QVERIFY(!stored(id).isEmpty());
        m_songs->select(song(1));
        QVERIFY(m_songs->goLive(0));   // so the held song isn't live from the service
        m_editor->setSongId(id);
        settleEvents();
        QVERIFY(!m_typing->held());
        QVERIFY(!stored(id).contains("Typed"));
        QVERIFY(!m_typing->text().contains("Typed"));

        QVERIFY(m_songs->openLibrary(folder));
        QTRY_VERIFY(stored(id).contains("Typed"));
    }

    // A library switch and a restore ask first (saveHeldEditsReport). They don't save the typing while the
    // save would change what's live, so the report names the song.
    void aRestoreIsToldAboutHeldTyping()
    {
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        QCOMPARE(m_songs->saveHeldEditsReport(),
                 QStringLiteral("Typing in Reflow waits in \"Song 1\". Apply or discard it first."));
        QVERIFY(m_typing->held());
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(m_held->apply(song(0), m_held->changeFor(song(0))));
        QCOMPARE(m_songs->saveHeldEditsReport(), QString());
    }

    // Another program blocks the save. The session names the song too, but the report names it only once.
    void aRestoreIsToldAboutTypingInABusyLibrary()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(m_services->goLive(1));
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        QCOMPARE(m_songs->saveHeldEditsReport(),
                 QStringLiteral("Another program is using the library, so edits to \"Song 1\" aren't saved yet."));
        QVERIFY(other.releaseLock());
        QTRY_VERIFY(stored(song(0)).contains("Typed"));
    }

    // The song stopped being live, but the save hasn't run yet.
    void aRestoreGetsTypingThatCanBeSaved()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        m_editor->setSongId(song(1));
        QVERIFY(m_services->goLive(3));
        QCOMPARE(m_songs->saveHeldEditsReport(), QString());
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    // The library's folder was renamed after a crash. The song is in the library that opens, so its typing is
    // too, but it waits for Apply.
    void typingFollowsARenamedLibrary()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        moveLibrary();
        m_held->start(path);
        settleEvents();
        QVERIFY(m_held->holds(id));
        QVERIFY(!stored(id).contains("Typed"));
        QCOMPARE(m_held->deletedMessage(), QString());
        QVERIFY(m_held->apply(id, m_held->changeFor(id)));
        QVERIFY(stored(id).contains("Typed"));
    }

    // Reflow has the song open already when the renamed library opens. The field shows the typing too, or the
    // next key would replace it.
    void typingFromARenamedLibraryReachesTheOpenField()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        moveLibrary();
        QSignalSpy reset(m_typing.get(), &ReflowTyping::textReset);
        settleEvents();
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(reset.count() > 0);
        QVERIFY(m_typing->canUndo());
    }

    // The same, but the library that opens doesn't have the song.
    void typingWithoutALibraryCanBeCopied()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        moveLibrary();
        QVERIFY(m_songs->openLibrary(m_dir.filePath("unrelated")));
        m_held->start(path);
        QTRY_VERIFY(m_held->deletedMessage().contains("Song 1"));
        QVERIFY(!m_held->deletedMessage().contains("deleted"));   // nobody deleted the song
        m_held->dismissDeleted();
        QCOMPARE(m_held->deletedMessage(), QString());
        QVERIFY(!QFile::exists(path));
    }

    void aDamagedFileIsKeptAside()
    {
        const QString path = m_dir.filePath("damaged.json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"songs\": [");
        file.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("held typing"));
        m_held->start(path);
        QVERIFY(!m_typing->held());
        QVERIFY(QFile::exists(path + ".unreadable"));
        QVERIFY(!QFile::exists(path));   // or each start would copy it again
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        QVERIFY(QFile::exists(path));
    }

private:
    void openSession()
    {
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        m_editor.reset(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(m_editor, qPrintable(component.errorString()));
        m_held = m_engine->singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping");
        QVERIFY(m_held);
        m_typing = std::make_unique<ReflowTyping>(m_held, m_editor.get());
        m_editor->setSongId(song(0));
    }

    // The id of Song `index` + 1.
    QString song(int index) const
    {
        for (const QVariant &s : m_songs->songs()) {
            const QVariantMap map = s.toMap();
            if (map.value("title").toString() == QStringLiteral("Song %1").arg(index + 1))
                return map.value("id").toString();
        }
        return {};
    }

    // Exports song `id` and returns the lyrics in the export.
    static QString exportedSong(LibraryExporter &exporter, const QString &id)
    {
        QTemporaryDir out;
        if (!exporter.exportItem(ExportItem::Kind::Song, id, "a song", QUrl::fromLocalFile(out.path()))
            || !QTest::qWaitFor([&] { return !exporter.running(); }, 20'000))
            return "the export didn't run";
        const QFileInfoList files = songFiles(exporter.folder() + "/songs");
        const ImportFile file = files.isEmpty() ? ImportFile{} : readSongFile(files.first());
        return file.song ? lyricsText(*file.song) : "no song";
    }

    QString stored(const QString &id) const
    {
        const std::optional<Song> s = m_songs->loadSong(QUuid::fromString(id));
        return s ? lyricsText(*s) : QString();
    }

    // Types in the field, which has the song open, and then settles as the pause does.
    void type(const QString &id, const QString &before, const QString &after)
    {
        typeOnly(id, before, after);
        m_typing->settle();
    }
    void typeOnly(const QString &id, const QString &before, const QString &after)
    {
        if (m_editor->songId() != id)
            m_editor->setSongId(id);
        QString text = m_typing->text();
        if (!text.contains(before))
            qFatal("no \"%s\" in: %s", qPrintable(before), qPrintable(text));
        m_typing->typed(text.replace(before, after));
    }

    // Changes the song as an import does. The library is told, but the session isn't.
    void saveElsewhere(const QString &id, const QString &before, const QString &after)
    {
        const Song s = *m_songs->loadSong(QUuid::fromString(id));
        Song edited = applyLyricsText(s, lyricsText(s).replace(before, after), {}).song;
        if (!m_songs->saveSong(edited).ok)
            qFatal("the outside edit didn't save");
    }

    void refuseSaves(bool refuse)
    {
        QSqlQuery q(m_songs->library()->database());
        if (!q.exec(refuse ? "CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"
                           : "DROP TRIGGER refuse"))
            qFatal("%s", qPrintable(q.lastError().text()));
    }

    // Runs the queued events.
    static void settleEvents()
    {
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents();
    }

    // Renames the open library's folder and opens it there.
    void moveLibrary()
    {
        const QString folder = m_songs->folder(), moved = folder + "-renamed";
        m_songs->closeLibrary();
        QVERIFY(QDir().rename(folder, moved));
        QVERIFY(m_songs->openLibrary(moved));
    }

    // Holds typing in Song 1, then starts the app again on the same library as after a crash. Nothing is
    // live then. Returns the file.
    QString crashWhileTyping()
    {
        const QString path = m_dir.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
        const QString folder = m_songs->folder(), service = m_services->openId();
        m_held->start(path);
        if (!m_services->goLive(0))
            qFatal("couldn't go live");
        type(song(0), "Amazing grace", "Typed");
        QFile::copy(path, path + ".crash");
        m_typing.reset();
        m_editor.reset();
        m_engine.reset();
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        if (!m_songs->openLibrary(folder) || !m_services->openService(service))
            qFatal("couldn't open the library again");
        openSession();
        QFile::remove(path);
        QFile::rename(path + ".crash", path);
        return path;
    }

    HeldTyping *m_held = nullptr;
    std::unique_ptr<SongEditor> m_editor;
    std::unique_ptr<ReflowTyping> m_typing;
};

QTEST_MAIN(HeldTypingTest)
#include "tst_heldtyping.moc"
