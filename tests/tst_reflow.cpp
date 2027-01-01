#include "library/heldtyping.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"
#include "library/songeditor.h"
#include "operatorharness.h"
#include "song/songtext.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Reflow mode (#158, #185): the song's text, each group once in the song's group order, beside
// a preview of those slides that follows the text cursor. Nothing in it goes live.
class ReflowTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void theCursorPicksItsGroupsSlide_data()
    {
        QTest::addColumn<QString>("at");
        QTest::addColumn<int>("tile");
        QTest::newRow("Chorus") << "[Chorus]" << 1;
        // The tile is 4 only while the preview shows each group once. The arrangement would put it at 5.
        QTest::newRow("Verse 3's second slide") << "its second slide" << 4;
    }
    void theCursorPicksItsGroupsSlide()
    {
        QFETCH(QString, at);
        QFETCH(int, tile);
        QQuickWindow *window = reflowWindow();
        putCursorAt(window, at);
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), tile);
        QTRY_VERIFY(tileInView(window, tile));
        QQuickItem *picked = placedItem(preview(window), tile);
        QVERIFY(picked);
        QTRY_VERIFY(picked->property("isSelected").toBool());
        for (int i = 0; i < labels(window).size(); ++i) {
            const QQuickItem *other = placedItem(preview(window), i);
            if (i != tile && other)   // a tile scrolled out of view may not exist
                QVERIFY(!other->property("isSelected").toBool());
        }
    }

    // Following the cursor is the preview's own: Edit's selected slides stay as they were.
    void theCursorLeavesEditsSelectionAlone()
    {
        QQuickWindow *window = reflowWindow();
        const QStringList before = session(window)->selectedKeys();
        putCursorAt(window, "third verse");
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), 3);
        QCOMPARE(session(window)->selectedKeys(), before);
    }

    // The save after a typing pause rebuilds the preview; it stays on the slide being edited.
    void theSlideStaysInViewAfterATypingPause()
    {
        QQuickWindow *window = reflowWindow();
        QVERIFY(!tileInView(window, 4));   // below the fold until the cursor goes there
        putCursorAt(window, "its second slide");
        QTRY_VERIFY(tileInView(window, 4));
        QTest::keyClick(window, 'x');
        QTRY_VERIFY(session(window)->lyrics().contains("xits second slide"));
        QTRY_VERIFY(tileInView(window, 4));
        QTest::qWait(100);   // and doesn't jump away a moment later
        QVERIFY(tileInView(window, 4));
    }

    // The text's right-click menu puts the caret where the click was. Text that it pastes counts as typing (#571).
    void theTextsMenuPastesWhereTheClickWas()
    {
        QQuickWindow *window = reflowWindow();
        putCursorAt(window, "The first verse");
        QQuickItem *text = lyricsText(window);
        const int target = int(text->property("text").toString().indexOf("third verse"));
        QRectF r;
        QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, target));
        const QString before = session(window)->lyrics();
        QTest::mouseClick(window, Qt::RightButton, {}, text->mapToScene(r.center() + QPointF(2, 0)).toPoint());
        auto *menu = window->findChild<QObject *>("reflowTextMenu");
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(text->property("cursorPosition").toInt(), target);
        QCOMPARE(session(window)->lyrics(), before);
        QGuiApplication::clipboard()->setText("pasted ");
        QTRY_VERIFY(popupItem(menu, "textMenuPaste")->isEnabled());
        QVERIFY(clickCentre(window, popupItem(menu, "textMenuPaste")));
        QTRY_VERIFY(session(window)->lyrics().contains("The pasted third verse"));
    }

    // A group typed in is followed once the typing pause applies it.
    void aNewGroupIsFollowedOnceApplied()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *text = lyricsText(window);
        text->forceActiveFocus();
        text->setProperty("cursorPosition", text->property("length"));
        for (const char ch : QByteArray("\n\n[Bridge]\nnew")) {
            if (ch == '\n')
                QTest::keyClick(window, Qt::Key_Return);
            else
                QTest::keyClick(window, ch);
        }
        QTRY_COMPARE(labels(window).size(), 6);
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), 5);
    }

    // Typing on one slide, then on another, is two undo steps (#404): the cursor leaving the
    // slide ends the first.
    void typingOnAnotherSlideIsAnotherUndoStep()
    {
        QQuickWindow *window = reflowWindow();
        putCursorAt(window, "third verse");
        QTest::keyClick(window, 'x');
        QTRY_VERIFY(session(window)->lyrics().contains("xthird verse"));
        putCursorAt(window, "its second slide");
        QTest::keyClick(window, 'y');
        QTRY_VERIFY(session(window)->lyrics().contains("yits second slide"));
        window->contentItem()->forceActiveFocus();   // out of the text
        session(window)->undo();
        QVERIFY(!session(window)->lyrics().contains("yits second slide"));
        QVERIFY(session(window)->lyrics().contains("xthird verse"));
    }

    // A new slide being typed waits for the typing pause like any typing: its first key doesn't
    // apply the text at once (#404), so the step doesn't end one key into the slide.
    void typingANewSlideWaitsForThePause()
    {
        QQuickWindow *window = reflowWindow();
        const QString before = session(window)->lyrics();
        QQuickItem *text = lyricsText(window);
        text->forceActiveFocus();
        text->setProperty("cursorPosition", text->property("length"));
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, 'n');
        QCOMPARE(session(window)->lyrics(), before);   // not yet
        QTRY_VERIFY(session(window)->lyrics().endsWith("\n\nn"));
    }

    // Moving through the text never touches what's live, and the live keys stay off.
    void nothingGoesLive()
    {
        QQuickWindow *window = reflowWindow();
        QVERIFY(m_songs->goLive(0));
        const QString liveSong = m_live->songId();
        QVERIFY(!liveSong.isEmpty());
        for (const char *at : {"third verse", "its second slide", "[Chorus]"}) {
            putCursorAt(window, at);
            QTest::keyClick(window, Qt::Key_Down);
            QTest::keyClick(window, Qt::Key_Space);
        }
        QCOMPARE(m_live->songId(), liveSong);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // #578: the live slide's block has the same mark as in Show, in the text and in the preview. Showing,
    // changing or hiding the mark never moves the text, the caret or the scroll position, or interrupts typing.
    void theLiveSlidesBlockIsMarked()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *text = lyricsText(window);
        QQuickItem *mark = findItem(text, "reflowLive");
        QQuickItem *bar = item(window, "reflowOnScreenBar");
        QVERIFY(mark);
        putCursorAt(window, "second verse");
        QQuickItem *flickable = text->parentItem()->parentItem();
        const auto place = [&] {
            return QVariantList{text->mapToScene(QPointF()), text->width(), text->property("contentHeight"),
                                text->property("cursorPosition"), text->property("cursorRectangle"),
                                flickable->property("contentY"), text->hasActiveFocus()};
        };
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), 2);
        const QVariantList before = place();
        QVERIFY(!mark->isVisible());
        QVERIFY(!bar->isVisible());

        // The song plays Verse 1, Chorus, Verse 2, Chorus, Verse 3's two slides, Chorus.
        QVERIFY(m_songs->goLive(5));
        QTRY_VERIFY(mark->isVisible());
        QCOMPARE(mark->property("text").toString(), QStringLiteral("LIVE"));
        QCOMPARE(bar->property("text").toString(), QStringLiteral("On screen now"));
        QVERIFY(bar->isVisible());
        const int at = int(text->property("text").toString().indexOf("And its second slide"));
        QRectF line;
        QVERIFY(QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, line), Q_ARG(int, at)));
        QVERIFY2(qAbs(mark->y() + mark->height() / 2 - line.center().y()) <= 1, "the mark isn't on the slide's first line");
        QCOMPARE(place(), before);
        QCOMPARE(preview(window)->property("liveRow").toInt(), 4);

        m_live->clearText();
        QTRY_COMPARE(mark->property("text").toString(), QStringLiteral("CLEARED"));
        QCOMPARE(bar->property("text").toString(), QStringLiteral("Live, but cleared"));
        QCOMPARE(place(), before);

        QTest::keyClick(window, 'x');
        QVERIFY(text->property("text").toString().contains("xsecond verse"));
        QVERIFY(m_songs->goLive(0));
        QTRY_VERIFY(mark->y() < line.top());
        QVERIFY(text->property("text").toString().contains("xsecond verse"));
        QVERIFY(text->hasActiveFocus());
    }

    // The preview marks a slide whose text the audience output cuts off (#583).
    void aSlideWithCutTextIsMarkedInThePreview()
    {
        QQuickWindow *window = reflowWindow();
        const auto marked = [&](int index) {
            QQuickItem *tile = findItem(preview(window), QStringLiteral("previewTile%1").arg(index));
            QQuickItem *badge = tile ? findItem(tile, "cutTextBadge") : nullptr;
            return badge && badge->property("active").toBool();
        };
        QTRY_VERIFY(findItem(preview(window), "previewTile0"));
        QVERIFY(!marked(0));
        session(window)->applyLyrics("Verse 1\n" + QStringList(60, "far too many words for one slide").join('\n') + "\n\nChorus\nSing it");
        QTRY_VERIFY(marked(0));
        QVERIFY(!marked(1));
    }

    // Splitting a slide after the live one may hide the mark, but only until the typing pause applies the split.
    void splittingALaterSlideKeepsTheMark()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *mark = findItem(lyricsText(window), "reflowLive");
        QVERIFY(mark);
        QVERIFY(m_songs->goLive(4));   // Verse 3's first slide
        QTRY_VERIFY(mark->isVisible());
        putCursorAt(window, "second slide");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(session(window)->lyrics().contains("And its\n\nsecond slide"));
        QTRY_VERIFY(mark->isVisible());
    }

    // A song live from the library stays as it went live (#44). Splitting a slide before the live one gives
    // the live slide's key to a different slide. That slide must not say LIVE, before or after the typing pause.
    void splittingAnEarlierSlideMarksNoOtherSlide()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *text = lyricsText(window);
        QQuickItem *mark = findItem(text, "reflowLive");
        QVERIFY(mark);
        QVERIFY(m_songs->goLive(5));   // Verse 3's second slide
        QTRY_VERIFY(mark->isVisible());
        putCursorAt(window, "third verse");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(!mark->isVisible());
        QTRY_VERIFY2(session(window)->lyrics().contains("The\n\nthird verse"), qPrintable(session(window)->lyrics()));
        QTRY_COMPARE(preview(window)->property("liveRow").toInt(), -1);
        QVERIFY(!mark->isVisible());
        QVERIFY(item(window, "reflowOnScreenBar")->isVisible());   // the song is still on screen
    }

    // Typing in a song that is live from the service waits for Apply (#581). HeldTyping's own tests cover the
    // rules. Nothing below the bar moves when the bar shows.
    void typingOnALiveSongWaitsForApply()
    {
        QQuickWindow *window = liveReflowWindow();
        QQuickItem *text = lyricsText(window);
        const QPointF textAt = text->mapToScene(QPointF());
        const QString live = m_live->currentText();
        const QVariant tiles = preview(window)->property("model");
        typeWord(window);
        QCOMPARE(text->mapToScene(QPointF()), textAt);
        QVERIFY(text->hasActiveFocus());
        QCOMPARE(m_live->currentText(), live);
        QCOMPARE(preview(window)->property("model"), tiles);   // what the audience sees
        snapshot(window, "reflow-held");
        QCOMPARE(item(window, "reflowOnScreenBar")->property("text").toString(), QStringLiteral("Changes not on screen"));

        clickPlaced(window, "applyTyping");
        QTRY_VERIFY(m_live->currentText().contains("xAmazing"));
        QTRY_VERIFY(!item(window, "applyTyping")->isVisible());
        QCOMPARE(item(window, "reflowOnScreenBar")->property("text").toString(), QStringLiteral("On screen now"));
        QCOMPARE(text->mapToScene(QPointF()), textAt);
        QVERIFY(!text->property("canUndo").toBool());   // Undo takes back the whole Apply
        undo(window);
        QTRY_COMPARE(m_live->currentText(), live);
    }

    void cmdReturnAppliesTheTyping()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(m_live->currentText().contains("xAmazing"));
        QVERIFY(lyricsText(window)->property("text").toString().contains("xAmazing"));   // no line break typed
    }

    void discardPutsTheSavedTextBack()
    {
        QQuickWindow *window = liveReflowWindow();
        const QString before = lyricsText(window)->property("text").toString();
        typeWord(window);
        clickPlaced(window, "discardTyping");
        QTRY_COMPARE(lyricsText(window)->property("text").toString(), before);
        QVERIFY(!item(window, "discardTyping")->isVisible());
        undo(window);
        QTRY_VERIFY(lyricsText(window)->property("text").toString().contains("xAmazing"));
        QVERIFY(item(window, "discardTyping")->isVisible());
    }

    // This also covers leaving before the typing pause.
    void leavingAndComingBackKeepsTheTyping()
    {
        QQuickWindow *window = liveReflowWindow();
        const QString live = m_live->currentText();
        putCursorAt(window, "Amazing");
        QTest::keyClick(window, 'x');
        for (const Qt::Key mode : {Qt::Key_1, Qt::Key_4}) {   // Show and Theme
            QTest::keyClick(window, mode, Qt::ControlModifier);
            QTRY_VERIFY(!lyricsText(window)->isVisible());
            QVERIFY(!dialogOpen(window));
            QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
            QTRY_VERIFY(lyricsText(window)->isVisible());
            QVERIFY(lyricsText(window)->property("text").toString().contains("xAmazing"));
            QVERIFY(item(window, "applyTyping")->isVisible());
        }
        QCOMPARE(m_live->currentText(), live);
    }

    void editAsksAboutHeldTyping_data()
    {
        QTest::addColumn<QString>("button");
        QTest::addColumn<QString>("mode");
        QTest::addColumn<bool>("held");
        QTest::addColumn<bool>("saved");
        QTest::newRow("Apply") << "dialogAccept" << "edit" << false << true;
        QTest::newRow("Discard") << "dialogAlternate" << "edit" << false << false;
        QTest::newRow("Cancel") << "" << "reflow" << true << false;
    }
    void editAsksAboutHeldTyping()
    {
        QFETCH(QString, button);
        QFETCH(QString, mode);
        QFETCH(bool, held);
        QFETCH(bool, saved);
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(dialogOpen(window));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("reflow"));
        auto *dialog = window->findChild<QObject *>("heldTypingDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        snapshot(window, "reflow-edit-asks");
        if (button.isEmpty())
            QTest::keyClick(window, Qt::Key_Escape);
        else
            clickPlaced(window, button);
        QTRY_VERIFY(!dialogOpen(window));
        QTRY_COMPARE(window->property("mode").toString(), mode);
        QCOMPARE(heldTyping()->holds(session(window)->songId()), held);
        QCOMPARE(session(window)->lyrics().contains("xAmazing"), saved);
    }

    // Edit asks before anything switches, so Cancel leaves the other song open. A second try asks again
    // about the picked song. Apply opens the song first, so that Undo in Edit can take it back.
    void editAsksBeforeItSwitchesSongs()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        const QString live = session(window)->songId();
        QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, songNamed("Song 2")), Q_ARG(QString, "reflow"));
        QTRY_VERIFY(session(window)->title() == "Song 2");
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        m_services->pick(0);   // the live song
        for (int i = 0; i < 2; ++i) {
            QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
            auto *dialog = window->findChild<QObject *>("heldTypingDialog");
            QTRY_VERIFY(dialog->property("opened").toBool());
            QCOMPARE(session(window)->title(), QStringLiteral("Song 2"));
            if (i == 0)
                QTest::keyClick(window, Qt::Key_Escape);
            else
                clickPlaced(window, "dialogAccept");
            QTRY_VERIFY(!dialogOpen(window));
        }
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QCOMPARE(session(window)->songId(), live);
        QVERIFY(session(window)->lyrics().contains("xAmazing"));
        QVERIFY(session(window)->canUndo());
    }

    // A click in the Songs list picks the song that Edit opens next, whichever song Reflow had open.
    void editAsksAboutTheSongItOpens_data()
    {
        QTest::addColumn<bool>("heldPicked");
        QTest::newRow("another song is picked") << false;
        QTest::newRow("the held song is picked, and another was open") << true;
    }
    void editAsksAboutTheSongItOpens()
    {
        QFETCH(bool, heldPicked);
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        if (heldPicked) {
            QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, songNamed("Song 2")), Q_ARG(QString, "reflow"));
            QTRY_COMPARE(session(window)->title(), QStringLiteral("Song 2"));
        }
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        const QString picked = songNamed(heldPicked ? "Song 1" : "Song 3");
        m_songs->select(picked);   // what a click in the Songs list does
        m_services->showLibrarySong();
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        if (heldPicked) {
            QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
            QCOMPARE(heldDialog(window)->property("songId").toString(), picked);
            return;
        }
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QVERIFY(!dialogOpen(window));
        QCOMPARE(session(window)->songId(), picked);
    }

    // The song changes while Edit asks. Apply doesn't replace words that the question didn't mention.
    void editsQuestionFollowsTheSong()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        changeLyrics(session(window)->songId(), "Newer");
        QTRY_VERIFY(heldDialog(window)->property("message").toString().contains("changed"));
        // Another change, and Apply before the question can show it.
        changeLyrics(session(window)->songId(), "Newest");
        clickPlaced(window, "dialogAccept", /*draw=*/false);
        QTest::qWait(300);
        QVERIFY(lyricsText(window)->isVisible() || dialogOpen(window));
        QVERIFY(visualis::lyricsText(*m_songs->loadSong(QUuid::fromString(session(window)->songId()))).contains("Newest"));
    }

    // Discard in the question can be undone too, so it opens the song first.
    void editsDiscardCanBeUndone()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        const QString live = session(window)->songId();
        QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, songNamed("Song 2")), Q_ARG(QString, "reflow"));
        QTRY_COMPARE(session(window)->title(), QStringLiteral("Song 2"));
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, live));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        clickPlaced(window, "dialogAlternate");
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QTRY_VERIFY(lyricsText(window)->isVisible());
        undo(window);
        QTRY_VERIFY(lyricsText(window)->property("text").toString().contains("xAmazing"));
    }

    // Edit's question can come up in Show during a service, so the live keys keep working. Return and Esc cancel.
    void theLiveKeysWorkWhileEditAsks()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_live->songId()));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        const int slide = m_live->slideIndex();
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), slide + 1);
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(m_live->textCleared());
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QVERIFY(heldDialog(window)->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!dialogOpen(window));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QVERIFY(heldTyping()->holds(m_live->songId()));
    }

    // The slide keys can go past the end of the song while Edit asks in Show. Its typing is saved, and the
    // question only closes: in Edit, the live keys would stop.
    void editsQuestionNeverLeavesShowByItself()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        const QString songId = m_live->songId();
        m_services->pick(0);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        QCOMPARE(heldDialog(window)->property("songId").toString(), songId);
        while (m_live->songId() == songId && m_live->slideIndex() < 10)
            QTest::keyClick(window, Qt::Key_Right);
        QVERIFY(m_live->songId() != songId);
        QTRY_VERIFY(!dialogOpen(window));
        QTRY_VERIFY(!heldTyping()->holds(songId));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        const int slide = m_live->slideIndex();
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), slide + 1);
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(m_live->textCleared());
        // The selection followed the live item, which the operator didn't pick.
        QCOMPARE(m_services->takeEditTarget("edit", "show", true, true).value("kind").toString(), QString());
    }

    // A busy library takes the Apply while the question is open in Show. The song stays open, so Undo can
    // take the Apply back.
    void aBusyApplyInShowCanBeUndone()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        const QString songId = m_live->songId(), live = m_live->currentText();
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, songId));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        clickPlaced(window, "dialogAccept");
        QTRY_VERIFY(heldDialog(window)->property("message").toString().contains("Trying again"));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        QVERIFY(other.releaseLock());
        QTRY_VERIFY(m_live->currentText().contains("xAmazing"));
        QTRY_VERIFY(!dialogOpen(window));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QCOMPARE(session(window)->songId(), songId);
        QVERIFY(session(window)->canUndo());
        session(window)->undo();
        QTRY_COMPARE(m_live->currentText(), live);
    }

    // Cancel after an Apply that a busy library didn't take withdraws the Apply, or it would still go on screen.
    void cancelAfterABusyApplyWithdrawsIt()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        const QString songId = m_live->songId(), live = m_live->currentText();
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        clickPlaced(window, "dialogAccept");
        QTRY_VERIFY(heldDialog(window)->property("message").toString().contains("Trying again"));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!dialogOpen(window));
        QVERIFY(other.releaseLock());
        QTest::qWait(HeldTyping::kRetryMs + 500);   // past the retry
        QCOMPARE(m_live->currentText(), live);
        QVERIFY(heldTyping()->holds(songId));
    }

    // Apply opens the song before it saves. If the library refuses the save, the question stays, and Cancel
    // puts back the song that was open.
    void cancelAfterAFailedApplyPutsTheOpenSongBack()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        const QString live = session(window)->songId(), other = songNamed("Song 2");
        QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, other), Q_ARG(QString, "reflow"));
        QTRY_COMPARE(session(window)->songId(), other);
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON song BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, live));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        clickPlaced(window, "dialogAccept");
        QTRY_VERIFY(heldDialog(window)->property("message").toString().contains("Couldn't save"));
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialogOpen(window));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("reflow"));
        QCOMPARE(session(window)->songId(), other);
        QCOMPARE(m_songs->selectedId(), other);
        QVERIFY(heldTyping()->holds(live));
    }

    // The song stops being live while Edit asks, so its typing is saved and nothing is left to ask.
    void editOpensOnceNothingIsLeftToAsk()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(heldDialog(window)->property("opened").toBool());
        QVERIFY(m_services->goLive(1));
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QTRY_VERIFY(!dialogOpen(window));
        QVERIFY(session(window)->lyrics().contains("xAmazing"));
    }

    void aDeletedSongsTypingHasABanner()
    {
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QVERIFY(session(window)->deleteSong());
        QTRY_VERIFY(item(window, "deletedTyping")->isVisible());
        clickPlaced(window, "copyDeletedTyping");
        QTRY_VERIFY(QGuiApplication::clipboard()->text().contains("xAmazing"));
        clickPlaced(window, "dismissDeletedTyping");
        QTRY_VERIFY(!item(window, "deletedTyping")->isVisible());
    }

    // The banner for a file that a playlist skipped (#574) doesn't take the place of the typing's banner.
    void theTypingsBannerShowsBesideASkippedFiles()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        QVERIFY(media()->setStillMs({cross, dove}, 60'000));
        const MediaSnapshot files = media()->snapshot();
        QVERIFY(QFile::remove(files.folder + u'/' + files.assets.value(QUuid::fromString(dove)).file));
        const QString announcements = playlists()->add("Announcements", {cross, dove});
        QQuickWindow *window = liveReflowWindow();
        typeWord(window);
        QVERIFY(session(window)->deleteSong());
        QTRY_VERIFY(item(window, "deletedTyping")->isVisible());

        QVERIFY(m_live->pickBackground(cross, announcements));
        QQuickItem *skipped = item(window, "backgroundAlert");
        QTRY_VERIFY(skipped->isVisible());
        QVERIFY2(skipped->property("text").toString().contains("Dove.png"), qPrintable(skipped->property("text").toString()));
        QQuickItem *typing = item(window, "deletedTyping");
        QVERIFY(typing->isVisible());
        QTRY_VERIFY(skipped->y() >= typing->y() + typing->height());
        snapshot(window, "banners-together");
    }

    // With no typing to take back, Undo in Reflow takes back the song's last edit, so it asks as Edit does (#594).
    void undoAsksBeforeTheLiveSlideLeaves()
    {
        QQuickWindow *window = liveReflowWindow();
        auto *question = window->findChild<QObject *>("undoDialog");
        QVERIFY(question);
        QVERIFY(!session(window)->addGroup("Tag").isEmpty());
        QVERIFY(m_services->goLive(0, int(session(window)->previewSlides().size()) - 1));
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Tag"));
        undo(window);
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Tag"));
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QVERIFY(m_live->groupLabel() != QStringLiteral("Tag"));
    }

    // The first Undo takes the typing back in the text field. The second comes before Reflow has read that change,
    // so Reflow must catch up before it decides whether to ask (#594).
    void aQuickSecondUndoAsksToo()
    {
        QQuickWindow *window = liveReflowWindow();
        auto *question = window->findChild<QObject *>("undoDialog");
        QVERIFY(question);
        QVERIFY(!session(window)->addGroup("Tag").isEmpty());
        QVERIFY(m_services->goLive(0, int(session(window)->previewSlides().size()) - 1));
        typeWord(window);
        undo(window);
        QVERIFY(!lyricsText(window)->property("canUndo").toBool());
        undo(window);
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Tag"));
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QVERIFY(m_live->groupLabel() != QStringLiteral("Tag"));
    }

private:
    // Song 1 of the Sunday service is live at its first slide and open in Reflow.
    QQuickWindow *liveReflowWindow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        if (!m_services->goLive(0))
            qFatal("couldn't go live");
        QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, m_live->songId()), Q_ARG(QString, "reflow"));
        if (!QTest::qWaitFor([&] { return lyricsText(window)->isVisible() && item(window, "reflowOnScreenBar")->isVisible(); }))
            qFatal("Reflow didn't open the live song: mode %s, song \"%s\"", qPrintable(window->property("mode").toString()),
                   qPrintable(session(window)->title()));
        window->grabWindow();   // lays the view out
        return window;
    }

    // Triggers Edit > Undo, which takes Cmd+Z in the app.
    static void undo(QQuickWindow *window)
    {
        auto *action = window->findChild<QObject *>("undoAction");
        if (!action || !action->property("enabled").toBool() || !QMetaObject::invokeMethod(action, "trigger"))
            qFatal("Undo isn't enabled");
    }

    static QObject *heldDialog(QQuickWindow *window) { return window->findChild<QObject *>("heldTypingDialog"); }

    // Changes the last line of song `id` as an import does. The library is told, but the session isn't.
    void changeLyrics(const QString &id, const QString &line)
    {
        Song song = *m_songs->loadSong(QUuid::fromString(id));
        song.groups.last().slides.last() = line;
        if (!m_songs->saveSong(song).ok)
            qFatal("the outside edit didn't save");
    }

    // Clicks an item that has just appeared. It draws a frame first, which puts the item in its place.
    static void clickPlaced(QQuickWindow *window, const QString &name, bool draw = true)
    {
        if (draw)
            window->grabWindow();
        click(window, name);
    }

    // Types an x before "Amazing", and waits until the typing is held.
    void typeWord(QQuickWindow *window)
    {
        putCursorAt(window, "Amazing");
        QTest::keyClick(window, 'x');
        if (!QTest::qWaitFor([&] { return item(window, "applyTyping")->isVisible(); }))
            qFatal("the typing isn't held");
    }
    QString songNamed(const QString &title) const
    {
        for (const QVariant &song : m_songs->songs()) {
            if (song.toMap().value("title").toString() == title)
                return song.toMap().value("id").toString();
        }
        qFatal("no song %s", qPrintable(title));
    }
    HeldTyping *heldTyping() const { return m_engine->singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping"); }

    // A song with Chorus played three times; Verse 3 has two slides. Open in Reflow.
    QQuickWindow *reflowWindow()
    {
        if (!m_songs->createFromPaste("Repeats",
                                      "Verse 1\nThe first verse\n\nChorus\nSing it\n\nVerse 2\nThe second verse\n\nChorus\n\n"
                                      "Verse 3\nThe third verse\n\nAnd its second slide\n\nChorus\n"))
            qFatal("couldn't create the test song");
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        if (!QTest::qWaitFor([&] { return window->property("mode").toString() == "reflow" && session(window)->loaded(); }))
            qFatal("Reflow didn't open the song");
        // Laid out, as when the operator clicks into the text.
        if (!QTest::qWaitFor([&] { return preview(window)->height() > 0 && preview(window)->property("contentHeight").toReal() > preview(window)->height(); }))
            qFatal("the preview wasn't laid out");
        return window;
    }

    static QQuickItem *lyricsText(QQuickWindow *window) { return findItem(item(window, "reflowView"), "lyricsText"); }
    static QQuickItem *preview(QQuickWindow *window) { return item(window, "reflowPreview"); }
    static SongEditor *session(QQuickWindow *window)
    {
        return item(window, "reflowView")->property("session").value<SongEditor *>();
    }

    // Tile `index` exists and lies wholly within the preview's visible area.
    static bool tileInView(QQuickWindow *window, int index)
    {
        QQuickItem *view = preview(window);
        const QQuickItem *tile = placedItem(view, index);
        const qreal top = view->property("contentY").toReal();
        return tile && tile->isVisible() && tile->y() >= top && tile->y() + tile->height() <= top + view->height();
    }

    // The preview's group labels, tile by tile.
    static QStringList labels(QQuickWindow *window)
    {
        QStringList out;
        const QVariantList slides = preview(window)->property("model").toList();
        for (const QVariant &s : slides)
            out << s.toMap().value("groupLabel").toString();
        return out;
    }

    // As a click there would: the text has focus and the cursor is just before `before`.
    static void putCursorAt(QQuickWindow *window, const QString &before)
    {
        QQuickItem *text = lyricsText(window);
        const qsizetype at = text->property("text").toString().indexOf(before);
        if (at < 0)
            qFatal("no \"%s\" in the text: %s", qPrintable(before), qPrintable(text->property("text").toString()));
        text->forceActiveFocus();
        text->setProperty("cursorPosition", int(at));
    }
};

QTEST_MAIN(ReflowTest)
#include "tst_reflow.moc"
