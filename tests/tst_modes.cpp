#include "library/songeditor.h"
#include "library/templatelibrary.h"
#include "operatorharness.h"
#include "song/songtext.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The operator window's modes (#154): Show, Edit, Reflow and Theme. Only Show drives the
// live output from the keyboard; a mode whose view isn't ready can't be chosen.
class ModesTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void disabledModesCantBeChosen()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(makeAvailable(window, {"editView"}, false));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QQuickItem *editButton = item(window, "modeEditButton");
        QVERIFY(!editButton->isEnabled());
        click(window, editButton);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(setMode(window, "edit"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

    void anAvailableModeIsChosenByItsButtonOrCommandNumber()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(makeAvailable(window, {"editView", "themeView"}));
        QVERIFY(makeAvailable(window, {"reflowView"}, false));
        click(window, item(window, "modeEditButton"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QTest::keyClick(window, Qt::Key_4, Qt::ControlModifier);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);   // Reflow isn't ready
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

    // No key drives the live output outside Show, the clicker's Page keys and Esc included.
    void liveKeysAreInertOutsideShow()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(makeAvailable(window, {"editView"}));
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(setMode(window, "edit"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        for (const Qt::Key key : {Qt::Key_Right, Qt::Key_Down, Qt::Key_Space, Qt::Key_PageDown,
                                  Qt::Key_Left, Qt::Key_Up, Qt::Key_PageUp, Qt::Key_Return,
                                  Qt::Key_C, Qt::Key_B, Qt::Key_Escape})
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_C, Qt::ShiftModifier);   // the next Chorus
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_live->textCleared() && !m_live->backgroundCleared());

        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // On macOS a colour picker is a panel the operator can leave open (#442). Changing mode cancels
    // the picker, so it doesn't keep blocking the output keys in Show.
    void changingModeCancelsAColorPicker()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(makeAvailable(window, {"themeView"}));
        QVERIFY(setMode(window, "theme"));
        auto *dialog = item(window, "themeView")->findChild<QObject *>("styleColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(window->property("dialogOpen").toBool());

        QVERIFY(setMode(window, "show"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // A field focused in one mode mustn't keep the keys after a switch: back in Show, Space
    // drives the slides instead of typing into the search.
    void switchingModesLeavesTextFields()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(makeAvailable(window, {"editView"}));
        QQuickItem *search = item(window, "songSearch");
        click(window, search);
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(!search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(search->property("text").toString(), QString());
    }

    // Typing the song editor hasn't taken yet (a title, group or arrangement name before Return,
    // lyrics before the typing pause) is saved on every way out of Edit and Reflow (#158): another mode, closing the
    // operator window, another song picked in the sidebar.
    void leavingAModeSavesPendingTyping_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("leave");
        for (const char *leave : {"switch", "close", "pick"}) {
            QTest::addRow("edit group label, %s", leave) << "edit" << "groupLabel0" << leave;
            QTest::addRow("edit arrangement name, %s", leave) << "edit" << "arrangementName" << leave;
        }
        // tst_songeditor's leavingASongAppliesEveryFieldTypedInIt opens another song after
        // typing in these three fields.
        for (const char *leave : {"switch", "close"}) {
            QTest::addRow("edit title, %s", leave) << "edit" << "songTitle" << leave;
            QTest::addRow("edit authors, %s", leave) << "edit" << "songAuthors" << leave;
            QTest::addRow("reflow lyrics, %s", leave) << "reflow" << "lyricsText" << leave;
        }
    }

    void leavingAModeSavesPendingTyping()
    {
        QFETCH(QString, mode);
        QFETCH(QString, field);
        QFETCH(QString, leave);
        const QString other = makeSongs({"Other"}).first();
        QQuickWindow *window = liveOperatorWindow();
        const QString song = m_songs->selectedId();
        QQuickItem *typedIn = editIn(window, song, mode, field);
        if (field == "arrangementName")   // the song has none yet
            session(window)->selectArrangement(session(window)->addArrangement("Band"));
        QTRY_VERIFY(typedIn->isVisible());
        typeInto(window, typedIn, " Renamed");

        if (leave == "close") {
            // Closing quits the app; a test has nothing to quit.
            QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
            window->close();
        } else if (leave == "pick") {
            m_songs->select(other);
            QCOMPARE(session(window)->songId(), other);
        } else {
            QVERIFY(setMode(window, "show"));
        }
        const QString saved = savedField(song, field);
        QVERIFY2(saved.contains("Renamed"), qPrintable(saved));
    }

    // Back in Show after typing in Reflow, Space drives the slides again and isn't typed.
    void spaceDrivesTheSlidesAfterReflow()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *lyrics = editIn(window, m_songs->selectedId(), "reflow", "lyricsText");
        typeInto(window, lyrics, "x");
        const QString typed = lyrics->property("text").toString();
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(lyrics->property("text").toString(), typed);
    }

    // With no song picked, Edit asks for one; picking one in the sidebar opens it there.
    void editWithNoSongAsksForOne()
    {
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(setMode(window, "edit"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QQuickItem *ask = findItem(item(window, "editView"), "pickASong");
        QVERIFY(ask && ask->isVisible());
        const QString song = makeSongs({"Amazing Grace"}).first();
        QCOMPARE(session(window)->songId(), song);
        QVERIFY(!ask->isVisible());
        QVERIFY(findItem(item(window, "editView"), "songTitle")->isVisible());
    }

    // A song picked in the sidebar while in Show opens when the operator goes to Edit. A song
    // opened by name (an item's Edit…) becomes the sidebar's pick, so the two never disagree.
    void editOpensTheSongPickedSinceLastTime()
    {
        const QString first = makeSongs({"First"}).first();
        QQuickWindow *window = liveOperatorWindow();
        const QString picked = m_songs->selectedId();
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, first)));
        QCOMPARE(session(window)->songId(), first);
        QCOMPARE(m_songs->selectedId(), first);
        QVERIFY(setMode(window, "show"));
        QVERIFY(setMode(window, "edit"));
        QCOMPARE(session(window)->songId(), first);

        QVERIFY(setMode(window, "show"));
        m_songs->select(picked);
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QCOMPARE(session(window)->songId(), picked);
    }

    // Reordering the service doesn't change the live output, so Option+Up/Down also works in Reflow.
    // It's off in Edit and Theme, which hide the service (#554, #557).
    void serviceReorderKeysWorkOnlyWhereTheServiceShows()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(makeAvailable(window, {"editView", "reflowView", "themeView"}));
        const auto titleAt = [&](int index) {
            return m_services->items().value(index).toMap().value("title").toString();
        };
        QVERIFY(setMode(window, "reflow"));
        QTest::keyClick(window, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(m_services->selectedIndex(), 1);
        QCOMPARE(titleAt(1), QStringLiteral("Song 1"));

        for (const char *mode : {"edit", "theme"}) {
            QVERIFY(setMode(window, mode));
            for (const Qt::Key key : {Qt::Key_Up, Qt::Key_Down}) {
                QTest::keyClick(window, key, Qt::AltModifier);
                QVERIFY2(m_services->selectedIndex() == 1 && titleAt(1) == "Song 1", mode);
            }
        }

        QVERIFY(setMode(window, "show"));   // on again once the service is back
        QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(m_services->selectedIndex(), 0);
        QCOMPARE(titleAt(0), QStringLiteral("Song 1"));
    }

    // #558. The File menu's keys open their dialogs, from any mode. They do nothing while a dialog is
    // open or Settings is in front. The menu items still work from Settings, as Import always has.
    void theFileMenusKeysOpenTheirDialogs()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        struct Item { const char *action; const char *dialog; Qt::Key key; Qt::KeyboardModifiers mods; };
        const Qt::KeyboardModifiers cmd = Qt::ControlModifier;
        const Item items[] = {
            {"newServiceAction", "serviceNameDialog", Qt::Key_N, cmd},
            {"newSongAction", "libraryPasteDialog", Qt::Key_N, cmd | Qt::ShiftModifier},
            {"importPowerPointAction", "converterDialog", Qt::Key_I, cmd},
            {"importFromPlanningCenterAction", "signInFirstDialog", Qt::Key_I, cmd | Qt::ShiftModifier},
        };
        const auto dialogOf = [&](const Item &i) { return window->findChild<QObject *>(i.dialog); };
        const auto isOpen = [&](const Item &i) { return dialogOf(i)->property("visible").toBool(); };
        const auto close = [&](const Item &i) {
            return QMetaObject::invokeMethod(dialogOf(i), "close")
                   && QTest::qWaitFor([&] { return !isOpen(i); });
        };
        for (const QString mode : {"show", "theme"}) {   // Theme mode hides the sidebar
            QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode)));
            for (const Item &i : items) {
                QVERIFY2(dialogOf(i) && !isOpen(i), i.dialog);
                QTest::keyClick(window, i.key, i.mods);
                QTRY_VERIFY2(dialogOf(i)->property("opened").toBool(), i.dialog);
                for (const Item &other : items) {
                    QTest::keyClick(window, other.key, other.mods);
                    QCOMPARE(isOpen(other), other.dialog == i.dialog);
                }
                QVERIFY(close(i));
            }
        }

        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "")));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        for (const Item &i : items) {
            QTest::keyClick(settings, i.key, i.mods);
            QVERIFY2(!isOpen(i), i.dialog);
        }
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("newSongAction"), "trigger"));
        QTRY_VERIFY(isOpen(items[1]));
    }

    // #558. Edit mode hides the sidebar, so a song made there opens in Edit.
    void aNewSongMadeInEditOpensThere()
    {
        QVERIFY(m_songs->createFromPaste("Before", "Verse 1\nZero\n"));
        const QString before = m_songs->selectedId();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, before)));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QCOMPARE(session(window)->songId(), before);

        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        auto *dialog = window->findChild<QObject *>("libraryPasteDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        dialog->findChild<QObject *>("pasteTitle")->setProperty("text", "Fresh");
        dialog->findChild<QObject *>("pasteLyrics")->setProperty("text", "Verse 1\nOne\n");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(session(window)->title(), QStringLiteral("Fresh"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
    }

    // #558. In Edit, the keys act on the slide clicked, while it's the only one selected. Paste and
    // Duplicate select the new slide, so repeats go in order. After a Cut, nothing is picked, as after
    // Delete (#557).
    void theSlideKeysActOnTheSlideClickedInEdit()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n\nThree\n");
        SongEditor *editor = session(window);
        const auto slides = [&] { return texts(editor); };
        const QStringList all{"One", "Two", "Three"};
        QCOMPARE(slides(), all);
        for (const Qt::Key key : {Qt::Key_D, Qt::Key_C, Qt::Key_X})
            press(window, key);   // the slide open in the editor wasn't clicked
        QCOMPARE(slides(), all);
        QVERIFY(!editor->hasCopiedSlide());

        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_C);
        press(window, Qt::Key_V);
        QCOMPARE(slides(), (QStringList{"One", "Two", "Two", "Three"}));
        QTRY_VERIFY(slideShown(window, 2));
        press(window, Qt::Key_V);
        QCOMPARE(slides(), (QStringList{"One", "Two", "Two", "Two", "Three"}));
        QCOMPARE(editor->selectedKeys(), QStringList{slideKey(editor, 3)});
        press(window, Qt::Key_Z);
        press(window, Qt::Key_Z);
        QCOMPARE(slides(), all);
        press(window, Qt::Key_V);   // an undo can put another slide in the picked one's place
        QCOMPARE(slides(), all);

        QVERIFY(clickSlide(window, 0));
        press(window, Qt::Key_X);
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
        press(window, Qt::Key_X);
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_V);
        QCOMPARE(slides(), (QStringList{"Two", "Three", "One"}));

        // With several slides selected, "the selected slide" isn't one slide.
        QVERIFY(clickSlide(window, 0));
        QVERIFY(clickSlide(window, 1, Qt::ShiftModifier));
        QCOMPARE(editor->selectedKeys().size(), 2);
        for (const char *action : {"cutAction", "copyAction", "pasteAction", "duplicateAction"})
            QVERIFY2(!allows(window, action), action);
    }

    // A repeated Duplicate goes on past the end of what the strip shows.
    void duplicateFollowsTheNewSlideDownTheStrip()
    {
        QStringList stanzas;
        for (int i = 0; i < 12; ++i)
            stanzas << QStringLiteral("Slide %1").arg(i);
        QQuickWindow *window = editSong("Verse 1\n" + stanzas.join("\n\n"));
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 2));
        for (int i = 1; i <= 8; ++i) {
            press(window, Qt::Key_D);
            QCOMPARE(texts(editor).count("Slide 2"), i + 1);
            QTRY_VERIFY(slideShown(window, 2 + i));
        }
    }

    // #558. No key changes the outputs by itself. In Edit, Cut is off for a slide whose removal would
    // change what's on air, and Paste and Duplicate are off where the new slide would.
    void theSlideKeysLeaveTheSlideOnAirAlone()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n\nThree\n");
        SongEditor *editor = session(window);
        QVERIFY(editor->copySlide(slideKey(editor, 2)));
        QVERIFY(m_songs->goLive(1));
        const auto allowed = [&](int slide) {
            QStringList on;
            if (!clickSlide(window, slide))
                return QStringList{"no slide"};
            for (const char *action : {"cutAction", "copyAction", "pasteAction", "duplicateAction"}) {
                if (allows(window, action))
                    on << action;
            }
            return on;
        };
        QCOMPARE(allowed(0), QStringList{"copyAction"});
        QCOMPARE(allowed(1), (QStringList{"copyAction", "pasteAction", "duplicateAction"}));
        QCOMPARE(allowed(2), (QStringList{"cutAction", "copyAction", "pasteAction", "duplicateAction"}));
        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_X);
        QCOMPARE(texts(editor), (QStringList{"One", "Two", "Three"}));
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #558. While the operator types, the text keys act on the text, even with a slide picked before.
    void theTextKeysActOnTheTextWhileTyping()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n");
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 0));
        press(window, Qt::Key_F);
        for (const char ch : QByteArray("abc"))
            QTest::keyClick(window, ch);
        QQuickItem *field = window->activeFocusItem();
        QVERIFY(field);
        QCOMPARE(field->property("text").toString(), QStringLiteral("abc"));
        press(window, Qt::Key_D);
        press(window, Qt::Key_A);
        press(window, Qt::Key_X);
        QCOMPARE(field->property("text").toString(), QString());
        press(window, Qt::Key_V);
        press(window, Qt::Key_V);
        QCOMPARE(field->property("text").toString(), QStringLiteral("abcabc"));
        QCOMPARE(texts(editor), (QStringList{"One", "Two"}));
        QCOMPARE(editor->selectedKeys().size(), 1);
        QVERIFY(!editor->hasCopiedSlide());
    }

    // #558. Select All selects the song's slides only in Edit. No key acts on one of them afterwards.
    void selectAllSelectsTheSlidesInEdit()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n\nThree\n");
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_A);
        QCOMPARE(editor->selectedKeys().size(), 3);
        press(window, Qt::Key_X);
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(texts(editor).size(), 3);

        QVERIFY(clickSlide(window, 1));
        QVERIFY(setMode(window, "show"));
        press(window, Qt::Key_A);
        QCOMPARE(editor->selectedKeys().size(), 1);
    }

    // #558. In Show, the keys act on a tile picked without going live, through its menu's checks and
    // its Cut dialog.
    void theSlideKeysActOnTheTilePickedInShow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *cutDialog = window->findChild<QObject *>("showSlideCutDialog");
        QVERIFY(menu && cutDialog);
        const auto pick = [&](int itemIndex, int slide) {
            return clickCentre(window, serviceTile(window, itemIndex, slide), Qt::RightButton)
                   && QTest::qWaitFor([&] { return menu->property("opened").toBool(); })
                   && QMetaObject::invokeMethod(menu, "close")
                   && QTest::qWaitFor([&] { return !menu->property("visible").toBool(); });
        };
        const auto slides = [&](int itemIndex) {
            QStringList out;
            for (const QVariant &s : m_services->slidesFor(itemIndex))
                out << s.toMap().value("text").toString();
            return out;
        };
        const QStringList first = slides(0);
        const QStringList second = slides(1);
        click(window, serviceTile(window, 0, 0));   // goes live, so it isn't picked
        QTRY_COMPARE(m_live->slideIndex(), 0);
        QVERIFY(!allows(window, "copyAction"));
        QVERIFY(pick(0, 0));
        QVERIFY(allows(window, "copyAction"));
        QVERIFY(!allows(window, "cutAction"));   // it's on air

        QVERIFY(pick(1, 0));
        press(window, Qt::Key_C);
        press(window, Qt::Key_V);
        press(window, Qt::Key_D);
        QVERIFY(session(window)->flush());
        QTRY_COMPARE(slides(1).count(second[0]), 3 * second.count(second[0]));

        QVERIFY(pick(1, 0));
        press(window, Qt::Key_X);
        QTRY_VERIFY(cutDialog->property("opened").toBool());
        QVERIFY2(cutDialog->property("message").toString().contains(second[0].section('\n', 0, 0)),
                 qPrintable(cutDialog->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(cutDialog, "accept"));
        QVERIFY(session(window)->flush());
        QTRY_COMPARE(slides(1).count(second[0]), 2 * second.count(second[0]));
        QCOMPARE(slides(0), first);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // #558. In Theme, the key duplicates the selected template, also a built-in one.
    void duplicateDuplicatesTheSelectedTemplate()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const qsizetype before = templates->entries().size();
        press(window, Qt::Key_D);
        QCOMPARE(templates->entries().size(), before + 1);
    }

private:
    // Command and a key.
    static void press(QQuickWindow *window, Qt::Key key) { QTest::keyClick(window, key, Qt::ControlModifier); }

    static bool allows(QQuickWindow *window, const char *action)
    {
        const auto *found = window->findChild<QObject *>(action);
        return found && found->property("enabled").toBool();
    }

    // The active operator window in Edit mode, on a new song with these lyrics.
    QQuickWindow *editSong(const QString &lyrics)
    {
        if (!m_songs->createFromPaste("Short", lyrics))
            qFatal("no song");
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("the window isn't active");
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songs->selectedId()));
        QQuickItem *edit = item(window, "editView");
        if (!QTest::qWaitFor([&] {
                return edit->mapToScene(QPointF(0, 0)).x() <= 1 && edit->width() >= window->width() - 1;
            }))
            qFatal("edit view didn't settle to full width");
        return window;
    }

    static QStringList texts(const SongEditor *editor)
    {
        QStringList out;
        for (const QVariant &s : editor->previewSlides())
            out << s.toMap().value("text").toString();
        return out;
    }

    static QString slideKey(const SongEditor *editor, int index)
    {
        return editor->previewSlides().value(index).toMap().value("key").toString();
    }

    // Edit's tile for a slide, if the strip shows it.
    static QQuickItem *slideShown(QQuickWindow *window, int index)
    {
        QQuickItem *list = findItem(item(window, "editView"), "editSlideList");
        QQuickItem *row = list ? placedItem(list, index) : nullptr;
        QQuickItem *tile = row ? findItem(row, QStringLiteral("previewTile%1").arg(index)) : nullptr;
        if (!tile || !tile->isVisible())
            return nullptr;
        const qreal centre = tile->mapToItem(list, QPointF(0, tile->height() / 2)).y();
        return centre > 0 && centre < list->height() ? tile : nullptr;
    }

    [[nodiscard]] static bool clickSlide(QQuickWindow *window, int index, Qt::KeyboardModifiers mods = {})
    {
        if (!QTest::qWaitFor([&] { return slideShown(window, index) != nullptr; }))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, mods, centreOf(*slideShown(window, index)));
        return true;
    }

    // `songId` open through Main's editSong, in `mode`, and its `field` there.
    static QQuickItem *editIn(QQuickWindow *window, const QString &songId, const QString &mode, const QString &field)
    {
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, songId));
        if (!setMode(window, mode))
            qFatal("no mode %s", qPrintable(mode));
        return findItem(item(window, mode + "View"), field);
    }

    static void typeInto(QQuickWindow *window, QQuickItem *field, const QByteArray &text)
    {
        field->forceActiveFocus();
        for (const char ch : text)
            QTest::keyClick(window, ch);
    }

    static SongEditor *session(QQuickWindow *window)
    {
        return item(window, "editView")->property("session").value<SongEditor *>();
    }

    // What the library has for the song's title, authors, first group's label, first
    // arrangement's name, or lyrics.
    QString savedField(const QString &songId, const QString &field) const
    {
        const visualis::Song song = *m_songs->loadSong(QUuid::fromString(songId));
        if (field == "songTitle")
            return song.title;
        if (field == "songAuthors")
            return song.credits.authors;
        if (field == "groupLabel0")
            return song.groups.value(0).label;
        if (field == "arrangementName")
            return song.arrangements.value(0).name;
        return lyricsText(song);
    }

    [[nodiscard]] static bool setMode(QQuickWindow *window, const QString &mode)
    {
        return QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode));
    }

    // Views that are stubs until their issues land, or one made unavailable to see a mode
    // that isn't ready can't be chosen.
    [[nodiscard]] static bool makeAvailable(QQuickWindow *window, const QStringList &views, bool available = true)
    {
        for (const QString &name : views) {
            if (!item(window, name)->setProperty("available", available))
                return false;
        }
        return true;
    }
};

QTEST_MAIN(ModesTest)
#include "tst_modes.moc"
