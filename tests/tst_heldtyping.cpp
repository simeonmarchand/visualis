#include "library/heldtyping.h"
#include "library/songeditor.h"
#include "operatorharness.h"
#include "song/songtext.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QSignalSpy>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Typing in Reflow while its song is live (#581), with no window. Songs come from makeSundayService: items
// 0, 1, 3 and 4 are Songs 1 to 4. settle() is what the typing pause does, so no test waits for the pause.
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
        QVERIFY(m_typing->holds(song(0)));
        QCOMPARE(m_typing->summary(), QStringLiteral("Changes not on screen"));
        QCOMPARE(m_typing->message(), QStringLiteral("The audience doesn't see your changes yet."));
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(!stored(song(0)).contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
        QVERIFY(!m_editor->lyrics().contains("Typed"));   // the preview shows what the audience sees
    }

    // Its live copy doesn't take edits (#44).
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
        QVERIFY(m_typing->apply(song(0)));
        QVERIFY(!m_typing->held());
        QVERIFY(stored(song(0)).contains("Typed"));
        QTRY_VERIFY(m_live->currentText().contains("Typed"));
        QVERIFY(m_typing->text().contains("Typed"));
    }

    // Cmd+Return right after a key, before the pause.
    void applyTakesTypingThatHasNotPausedYet()
    {
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(m_typing->apply(song(0)));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    void discardGoesBackToTheSavedText()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "Typed");
        QSignalSpy reset(m_typing, &HeldTyping::textReset);
        m_typing->discard(song(0));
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
        QVERIFY(m_typing->holds(song(0)));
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
        QTRY_VERIFY(!m_typing->holds(song(0)));
        QVERIFY(stored(song(0)).contains("Typed"));
        QCOMPARE(m_editor->songId(), song(1));
    }

    // Another slide, a clear or black doesn't stop the song from being live.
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

    // --- The song changed underneath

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

        QVERIFY(m_typing->apply(song(0)));   // the operator has read the message
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(!stored(song(0)).contains("Newer"));
    }

    // Apply finds the change before the app has shown it: it says so first.
    void applyStopsAtAChangeItHasNotShown()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        saveElsewhere(song(0), "My chains are gone", "Newer");
        QVERIFY(!m_typing->apply(song(0)));
        QVERIFY(m_typing->message().contains("changed"));
        QVERIFY(stored(song(0)).contains("Newer"));
        m_typing->discard(song(0));
        QVERIFY(m_typing->text().contains("Newer"));
    }

    void aChangeToTheRestOfTheSongIsKept()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        Song edited = *m_songs->loadSong(QUuid::fromString(song(0)));
        edited.credits.authors = "Newton";
        QVERIFY(m_songs->saveSong(edited).ok);
        QVERIFY(m_typing->apply(song(0)));
        const Song now = *m_songs->loadSong(QUuid::fromString(song(0)));
        QVERIFY(lyricsText(now).contains("Typed"));
        QCOMPARE(now.credits.authors, QStringLiteral("Newton"));
    }

    // An edit in Edit mode or Quick Edit, through the same session, during the typing pause.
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
        QTRY_VERIFY(m_typing->deletedMessage().contains("Song 1"));
        QVERIFY(!m_typing->held());
        m_typing->copyDeleted();
        QVERIFY(QGuiApplication::clipboard()->text().contains("Typed"));
        QVERIFY(!m_typing->deletedMessage().isEmpty());   // until it's dismissed
        m_typing->dismissDeleted();
        QCOMPARE(m_typing->deletedMessage(), QString());
        QVERIFY(!m_typing->holds(deleted));
    }

    void typingInThePauseSurvivesADelete()
    {
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(m_editor->deleteSong());
        QTRY_VERIFY(m_typing->deletedMessage().contains("Song 1"));
    }

    // --- A library that can't save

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
            QVERIFY(m_typing->holds(song(0)));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY(!m_typing->holds(song(0)));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    // The session has the text then, and saves it as it does any edit. The file keeps it until that's done.
    void applyInABusyLibraryKeepsTheFileUntilItIsSaved()
    {
        const QString path = m_dir.filePath("busy.json");
        m_typing->start(path);
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        {
            OtherProgram other(m_songs->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(m_typing->apply(song(0)));
            QVERIFY(!m_typing->held());
            QVERIFY2(m_editor->error().startsWith("Not saved yet"), qPrintable(m_editor->error()));
            QVERIFY(QFile::exists(path));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY(!QFile::exists(path));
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
        QVERIFY(m_typing->holds(song(0)));
        QVERIFY(m_live->goToSlide(1));   // and isn't tried again at each slide, or this would log it again
        settleEvents();
        refuseSaves(false);
        m_editor->setSongId(song(0));
        QCOMPARE(m_typing->message(), QStringLiteral("Your changes aren't saved yet."));
        QVERIFY(m_typing->apply(song(0)));
        QVERIFY(stored(song(0)).contains("Typed"));
    }

    // The session drops an edit that the library refused when it opens another song. The typing is held again.
    void aRefusedApplyIsStillThereAfterLeaving()
    {
        QVERIFY(m_services->goLive(0));
        type(song(0), "Amazing grace", "Typed");
        refuseSaves(true);
        m_typing->apply(song(0));
        QVERIFY2(m_editor->error().startsWith("Couldn't save"), qPrintable(m_editor->error()));
        m_editor->setSongId(song(1));
        QVERIFY(m_typing->holds(song(0)));
        refuseSaves(false);
        m_editor->setSongId(song(0));
        QVERIFY(m_typing->text().contains("Typed"));
        QVERIFY(m_typing->apply(song(0)));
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
        m_typing->discard(song(0));
        QVERIFY(m_typing->canUndo());
        m_typing->undo();
        QVERIFY(m_typing->held());
        QVERIFY(m_typing->text().contains("Typed"));
    }

    void oneApplyIsOneUndoStep()
    {
        QVERIFY(m_services->goLive(0));
        const QString before = m_typing->text();
        type(song(0), "Amazing grace", "First");
        QVERIFY(m_typing->apply(song(0)));
        type(song(0), "how sweet", "Second");
        m_typing->endTypingStep();
        type(song(0), "the sound", "Third");
        QVERIFY(m_typing->apply(song(0)));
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
        m_typing->finish();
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
        m_typing->finish();
        QVERIFY(stored(song(0)).contains("Typed"));
        QVERIFY(!m_live->currentText().contains("Typed"));
    }

    // --- The file that survives a crash

    void theFileFollowsTheHeldTyping()
    {
        const QString path = m_dir.filePath("held.json");
        m_typing->start(path);
        QVERIFY(m_services->goLive(0));
        typeOnly(song(0), "Amazing grace", "Typed");
        QVERIFY(!QFile::exists(path));
        m_typing->settle();
        QVERIFY(QFile::exists(path));
        QVERIFY(m_typing->apply(song(0)));
        QVERIFY(!QFile::exists(path));
        type(song(0), "how sweet", "Again");
        QVERIFY(QFile::exists(path));
        m_typing->discard(song(0));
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
        m_typing->start(path);
        settleEvents();
        QVERIFY(m_typing->holds(id));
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

    // The operator never saw it, so quitting doesn't save it.
    void typingFromACrashNobodyLookedAtStaysInTheFile()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        m_typing->start(path);
        settleEvents();
        m_typing->finish();
        QVERIFY(!stored(id).contains("Typed"));
        QVERIFY(QFile::exists(path));
    }

    // The crash came between saving the song and removing the file.
    void typingTheSongAlreadyHasIsDropped()
    {
        const QString id = song(0);
        const QString path = crashWhileTyping();
        saveElsewhere(id, "Amazing grace", "Typed");
        m_typing->start(path);
        QTRY_VERIFY(!m_typing->holds(id));
        QVERIFY(!QFile::exists(path));
    }

    void anotherLibraryLeavesItInTheFile()
    {
        const QString id = song(0), folder = m_songs->folder();
        const QString path = crashWhileTyping();
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        m_typing->start(path);
        settleEvents();
        QCOMPARE(m_typing->deletedMessage(), QString());
        QVERIFY(QFile::exists(path));
        QVERIFY(m_songs->openLibrary(folder));
        m_editor->setSongId(id);
        QVERIFY(m_typing->held());
    }

    void aDamagedFileIsKeptAside()
    {
        const QString path = m_dir.filePath("damaged.json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"songs\": [");
        file.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("held typing"));
        m_typing->start(path);
        QVERIFY(!m_typing->held());
        QVERIFY(QFile::exists(path + ".unreadable"));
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
        m_typing = m_engine->singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping");
        QVERIFY(m_typing);
        m_typing->setSession(m_editor.get());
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

    QString stored(const QString &id) const
    {
        const std::optional<Song> s = m_songs->loadSong(QUuid::fromString(id));
        return s ? lyricsText(*s) : QString();
    }

    // Types in the field, which has the song open. Then the pause.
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

    // As an import does: the library is told, but not the session.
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

    // Runs what's queued.
    static void settleEvents()
    {
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents();
    }

    // Holds typing in Song 1, then starts the app again on the same library as after a crash. Nothing is
    // live then. Returns the file.
    QString crashWhileTyping()
    {
        const QString path = m_dir.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
        const QString folder = m_songs->folder(), service = m_services->openId();
        m_typing->start(path);
        if (!m_services->goLive(0))
            qFatal("couldn't go live");
        type(song(0), "Amazing grace", "Typed");
        QFile::copy(path, path + ".crash");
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

    HeldTyping *m_typing = nullptr;
    std::unique_ptr<SongEditor> m_editor;
};

QTEST_MAIN(HeldTypingTest)
#include "tst_heldtyping.moc"
