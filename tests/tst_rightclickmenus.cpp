#include "operatorharness.h"
#include "testbibles.h"
#include "testbuild.h"
#include "input/inputmappings.h"
#include "library/churchlogo.h"
#include "library/showselection.h"
#include "library/songeditor.h"
#include "library/templatelibrary.h"
#include "live/props.h"
#include "live/stagemessages.h"
#include "live/stagetimers.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"
#include "scripture/biblelibrary.h"
#include "template/template.h"

#include <QQmlProperty>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests that each tile, row and empty space with a right-click menu opens its own menu through MenuTarget (#570).
// tst_menutarget tests the behavior they share.
class RightClickMenusTest : public OperatorHarness
{
    Q_OBJECT

private:
    // The parts of what the audience sees that an operator's click can change.
    QVariantList onScreen() const
    {
        return {m_live->itemId(), m_live->itemIndex(), m_live->slideIndex(), m_live->textCleared(),
                m_live->property("backgroundId"), m_live->property("backgroundCleared"),
                m_live->property("backgroundPaused"), m_live->lowerThirdCleared(), m_live->property("cover"),
                m_live->props()->count(), m_live->operatorTransitionsMap(), outputs()->turnedOff(),
                m_live->stageMessage()->text(), m_live->stageTimer()->name(), m_live->stageTimer()->isPaused(),
                m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout")->drawnId(),
                m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings")->midiEnabled()};
    }
    OutputController *outputs() const
    {
        return m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    }

    // Adds a reading to service `service`. Returns whether the library could read it.
    bool addReading(const QString &service)
    {
        const QString usfx = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?><usfx><book id=\"JHN\"><id id=\"JHN\">- Test Bible</id><c id=\"11\" />"
            "<p style=\"p\"><v id=\"35\" bcv=\"JHN.11.35\" />Jesus wept.<ve /></p></book></usfx>");
        QFile file(m_dir.filePath("bible.xml"));
        const QString path = m_dir.filePath("bibles.sqlite");
        if (!file.open(QIODevice::WriteOnly) || file.write(usfx.toUtf8()) < 0)
            return false;
        file.close();
        if (writeTestBiblesFrom(path, file.fileName(), {"KJV"}).isEmpty())
            return false;
        m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary")->setBiblesPath(path);
        return m_services->addScripture(service, "John 11:35");
    }

    // Presses the right button on `item` and lets go. Returns an empty string if all of this is true: the menu
    // named `menu` opened as soon as the button was down and stayed open, the target was marked, nothing on screen
    // changed, and Show didn't scroll.
    [[nodiscard]] QString opens(QQuickWindow *window, QQuickItem *item, const QString &menuName)
    {
        return item ? opensAt(window, centreOf(*item), menuName) : QStringLiteral("no such item");
    }
    [[nodiscard]] QString opensAt(QQuickWindow *window, QPoint at, const QString &menuName)
    {
        const QVariantList before = onScreen();
        const auto scrolledTo = [&] { return item(window, "serviceGrid")->property("contentY").toDouble(); };
        const double place = scrolledTo();
        QTest::mousePress(window, Qt::RightButton, {}, at);
        auto *menu = window->findChild<QObject *>(menuName);
        const bool onPress = menu && menu->property("visible").toBool();
        const QStringList marked = marks(window);
        QTest::mouseRelease(window, Qt::RightButton, {}, at);
        if (!onPress)
            return menuName + QStringLiteral(" wasn't open when the button went down");
        if (marked.size() != 1)
            return QStringLiteral("marked: ") + marked.join(", ");
        if (!QTest::qWaitFor([menu] { return menu->property("opened").toBool(); }))
            return QStringLiteral("letting go closed it");
        if (onScreen() != before)
            return QStringLiteral("it changed what's on screen");
        if (scrolledTo() != place)
            return QStringLiteral("it scrolled Show");
        snapshot(window, menuName);
        return {};
    }

    // What the open menu lists, in order. A separator is "-", and a disabled item is in parentheses.
    static QStringList listed(QQuickWindow *window, const QString &menuName)
    {
        auto *menu = window->findChild<QObject *>(menuName);
        QStringList texts;
        for (int i = 0; i < menu->property("count").toInt(); ++i) {
            QQuickItem *entry = nullptr;
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i));
            if (!entry->isVisible() || entry->height() <= 0)
                continue;
            const QString text = entry->property("text").toString();
            texts << (text.isEmpty() ? QStringLiteral("-") : entry->isEnabled() ? text : u'(' + text + u')');
        }
        return texts;
    }

    bool choose(QQuickWindow *window, const QString &menuName, const QString &itemName)
    {
        auto *menu = window->findChild<QObject *>(menuName);
        return clickCentre(window, popupItem(menu, itemName))
               && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
    }

    // The marked targets, each as its key and its place in the window. While a list is still building a row, the
    // row's mark is visible but its target isn't marked. Qt doesn't draw such a row.
    static QStringList marks(QQuickWindow *window)
    {
        QStringList found;
        forEachItem(window->contentItem(), [&](QQuickItem *i) {
            if (i->objectName() != QLatin1String("menuMark") || !i->isVisible() || !i->parentItem()->property("marked").toBool())
                return;
            const QPoint at = i->mapToScene(QPointF()).toPoint();
            found << QStringLiteral("%1 at %2,%3").arg(i->parentItem()->property("key").toString()).arg(at.x()).arg(at.y());
        });
        return found;
    }

    // Whether `item` is where it was at the last call. `last` stores that place.
    static bool settled(const QQuickItem *item, QPoint &last)
    {
        const QPoint before = std::exchange(last, centreOf(*item));
        return !last.isNull() && last == before;
    }

    // A point on the heading of `card` in the right rail.
    static QPoint heading(const QQuickItem *card) { return card->mapToScene(QPointF(card->width() / 3, 6)).toPoint(); }

    // A point near the bottom of `list`, below its rows.
    static QPoint below(const QQuickItem *list)
    {
        return list->mapToScene(QPointF(list->width() / 2, list->height() - 6)).toPoint();
    }

    static bool closeMenu(QQuickWindow *window, const QString &menuName)
    {
        QTest::keyClick(window, Qt::Key_Escape);
        auto *menu = window->findChild<QObject *>(menuName);
        return QTest::qWaitFor([&] { return !menu->property("visible").toBool() && marks(window).isEmpty(); })
               && !dialogOpen(window);   // so the live keys work
    }

    // Opens the menu of `target` and clicks `outside`, which would change what's live without the menu. Returns whether
    // the click only closed the menu.
    [[nodiscard]] bool clickOutsideOnlyCloses(QQuickWindow *window, QQuickItem *target, const QString &menuName,
                                              QQuickItem *outside)
    {
        const QVariantList before = onScreen();
        const QString problem = opens(window, target, menuName);
        if (!problem.isEmpty())
            qWarning("%s", qPrintable(problem));
        click(window, outside);
        auto *menu = window->findChild<QObject *>(menuName);
        return problem.isEmpty() && onScreen() == before
               && QTest::qWaitFor([&] { return !menu->property("visible").toBool() && marks(window).isEmpty(); })
               && !dialogOpen(window);   // so the live keys work
    }

    // The window from serviceOperatorWindow() with slide 2 of Song 1, a background and a prop live. The window is tall
    // enough to show all of the right rail.
    QQuickWindow *liveRailWindow()
    {
        const QString background = importImage("Sunrise");
        auto *props = m_engine->singletonInstance<Props *>("Visualis.Ui", "Props");
        if (!m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(importImage("Logo"))
            || !props->add({{"name", "Giving"}, {"text", "Give"}, {"color", "#ffcc00"}, {"place", 1}}))
            qFatal("couldn't store the test logo and prop");
        QQuickWindow *window = serviceOperatorWindow();
        window->resize(1500, 1800);
        click(window, serviceTile(window, 0, 1));
        if (!m_live->pickBackground(background) || !m_live->props()->toggle(QUuid::fromString(props->data(props->index(0), Props::IdRole).toString())))
            qFatal("couldn't put the test background and prop up");
        QPoint placed;
        if (!QTest::qWaitFor([&] { return settled(item(window, "templatesButton"), placed); }))
            qFatal("the rail didn't settle");
        return window;
    }

    void putAMessageAndATimerUp()
    {
        auto *messages = m_engine->singletonInstance<StageMessages *>("Visualis.Ui", "StageMessages");
        auto *timers = m_engine->singletonInstance<StageTimers *>("Visualis.Ui", "StageTimers");
        const auto idOf = [](const SavedListModel *list, int role) {
            return QUuid::fromString(list->data(list->index(0), role).toString());
        };
        if (!messages->add("Wrap up", 0) || !timers->add("Sermon", "countdown", 1800, -1)
            || !m_live->stageMessage()->show(idOf(messages, StageMessages::IdRole))
            || !m_live->stageTimer()->start(idOf(timers, StageTimers::IdRole)))
            qFatal("couldn't put the test message and timer up");
    }

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QSettings().remove("show");
        QVERIFY(initHarness());
    }
    void cleanup() { m_engine.reset(); }

    void theSidebarAndTheRailOpenTheirMenus()
    {
        importImage("Sunrise");
        storeDeck("Announcements");
        auto *messages = m_engine->singletonInstance<StageMessages *>("Visualis.Ui", "StageMessages");
        QVERIFY(messages->add("Wrap up", 0));
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 1));
        QCOMPARE(m_live->slideIndex(), 1);

        // The right-click selects the item, so the Delete key acts on the item the menu is for. Show doesn't scroll to it.
        click(window, "serviceItem1");
        QTRY_VERIFY(serviceTile(window, 1, 0)->property("isSelected").toBool());
        QQuickItem *grid = item(window, "serviceGrid");
        QCOMPARE(opens(window, item(window, "serviceItem4"), "itemMenu"), QString());
        QCOMPARE(m_services->selectedIndex(), 4);
        QCOMPARE(grid->property("pickedItemId").toString(), QString());   // Return takes item 4 live now, not item 1
        QVERIFY(closeMenu(window, "itemMenu"));
        click(window, "drillBack");
        QCOMPARE(opens(window, item(window, "serviceRow0"), "serviceMenu"), QString());
        QVERIFY(closeMenu(window, "serviceMenu"));
        click(window, "songsTab");
        QCOMPARE(opens(window, item(window, "librarySong0"), "songRowMenu"), QString());
        QVERIFY(closeMenu(window, "songRowMenu"));
        click(window, "mediaTab");
        QCOMPARE(opens(window, item(window, "mediaTile0"), "mediaTileMenu"), QString());
        QVERIFY(closeMenu(window, "mediaTileMenu"));
        click(window, "mediaKindPresentations");
        QCOMPARE(opens(window, item(window, "presentationTile0"), "presentationTileMenu"), QString());
        QVERIFY(closeMenu(window, "presentationTileMenu"));
        window->resize(1500, 1800);   // tall enough to show the rail's messages
        QPoint placed;
        QTRY_VERIFY(settled(item(window, "stageMessage0"), placed) && placed.y() < window->height());
        QCOMPARE(opens(window, item(window, "stageMessage0"), "stageMessageMenu"), QString());
        QVERIFY(closeMenu(window, "stageMessageMenu"));
    }

    void aSlideInShowOpensItsMenuInEachView_data()
    {
        QTest::addColumn<QString>("viewButton");
        QTest::addColumn<QString>("name");
        QTest::newRow("grid") << "serviceViewGrid" << "serviceTile";
        QTest::newRow("list") << "serviceViewList" << "serviceListRow";
        QTest::newRow("text") << "serviceViewText" << "serviceTextRow";
    }
    void aSlideInShowOpensItsMenuInEachView()
    {
        QFETCH(QString, viewButton);
        QFETCH(QString, name);
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 0));
        click(window, viewButton);
        QCOMPARE(opens(window, serviceTile(window, 0, 2, name), "showSlideMenu"), QString());
        QVERIFY(closeMenu(window, "showSlideMenu"));
    }

    // A right-click on one of several selected slides opens a menu for all of them, and they stay selected.
    void theMenuOfASelectionMarksAllOfIt()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 0));
        for (int slide = 0; slide < 3; ++slide)
            QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centreOf(*serviceTile(window, 0, slide)));
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(selection);
        const QVariantMap selected = selection->keysBySong();
        QCOMPARE(selection->count(), 3);
        const QVariantList before = onScreen();

        QTest::mousePress(window, Qt::RightButton, {}, centreOf(*serviceTile(window, 0, 1)));
        QVERIFY(window->findChild<QObject *>("showSlideMenu")->property("visible").toBool());
        QCOMPARE(marks(window).size(), 3);
        QTest::mouseRelease(window, Qt::RightButton, {}, centreOf(*serviceTile(window, 0, 1)));
        QCOMPARE(selection->keysBySong(), selected);
        QCOMPARE(onScreen(), before);
        QVERIFY(closeMenu(window, "showSlideMenu"));
        QCOMPARE(selection->keysBySong(), selected);
    }

    // As in Finder, a right-click outside the selection is for that slide alone, and the selection stays. It ends only
    // when the chosen item renumbers a selected slide, because its key then names another slide.
    void aRightClickOutsideTheSelectionKeepsIt()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_songs->createFromPaste("Long", "Verse 1\nOne\n\nTwo\n\nThree\n\nFour\n\nChorus\nFive\n\nSix\n"));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nSeven\n"));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        m_services->select(0);
        QQuickWindow *window = activeOperatorWindow();
        const auto tile = [&](int slide) { return serviceTile(window, 0, slide); };
        for (int slide : {2, 3})
            QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centreOf(*tile(slide)));
        auto *selection = window->findChild<ShowSelection *>();
        const QVariantMap selected = selection->keysBySong();
        QCOMPARE(selection->count(), 2);

        QCOMPARE(opens(window, tile(4), "showSlideMenu"), QString());   // it marks one slide
        QCOMPARE(selection->keysBySong(), selected);
        // The Delete key still has nothing to act on, so the menu doesn't show it.
        QCOMPARE(menuEntry(window, "showSlideMenu", "showSlideMenuDelete")->property("shortcutText").toString(), QString());
        QVERIFY(closeMenu(window, "showSlideMenu"));
        QCOMPARE(selection->keysBySong(), selected);

        QCOMPARE(opens(window, tile(4), "showSlideMenu"), QString());
        QVERIFY(choose(window, "showSlideMenu", "showSlideMenuDisable"));
        QTRY_COMPARE(m_services->slidesFor(0)[4].toMap()["liveIndex"].toInt(), -1);
        QCOMPARE(selection->keysBySong(), selected);

        const auto deletes = [&](int slide) {
            auto *dialog = window->findChild<QObject *>("showSlideDeleteDialog");
            const qsizetype slides = m_services->slidesFor(0).size();
            return opens(window, tile(slide), "showSlideMenu").isEmpty()
                   && choose(window, "showSlideMenu", "showSlideMenuDelete")
                   && QTest::qWaitFor([&] { return dialog->property("opened").toBool(); })
                   && selection->keysBySong() == selected   // the operator can still cancel
                   && QMetaObject::invokeMethod(dialog, "accept")
                   && QTest::qWaitFor([&] { return m_services->slidesFor(0).size() == slides - 1; })
                   && QTest::qWaitFor([&] { return !dialog->property("visible").toBool(); });
        };
        QVERIFY(deletes(4));   // in the chorus, so the verse's slides keep their keys
        QCOMPARE(selection->keysBySong(), selected);
        QVERIFY(deletes(0));
        QCOMPARE(selection->count(), 0);
    }

    // With nothing selected, a right-click picks the slide for the keys, and the menu shows them.
    void theMenuShowsAKeyOnlyWhereItDoesTheSame()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const auto hint = [&](const QString &menu, const QString &entry) {
            return menuEntry(window, menu, entry)->property("shortcutText").toString();
        };
        const QString deleteKey = QStringLiteral("\u232B");
        QCOMPARE(opens(window, serviceTile(window, 0, 0), "showSlideMenu"), QString());
        QCOMPARE(hint("showSlideMenu", "showSlideMenuDelete"), deleteKey);
        QVERIFY(closeMenu(window, "showSlideMenu"));
        QCOMPARE(opens(window, item(window, "serviceItem2"), "headerMenu"), QString());
        QCOMPARE(hint("headerMenu", "headerRemove"), deleteKey);
        QVERIFY(closeMenu(window, "headerMenu"));

        // A right-click doesn't pick a service for the keys.
        click(window, "drillBack");
        QCOMPARE(opens(window, item(window, "serviceRow0"), "serviceMenu"), QString());
        QCOMPARE(hint("serviceMenu", "deleteService"), QString());
    }

    // The operator types in the sidebar's filter and then right-clicks in Show. After that, the keys drive slides.
    void aRightClickInShowLeavesTheFilter()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const auto typing = [&] { return window->property("editingText").toBool(); };
        item(window, "songSearch")->forceActiveFocus();
        QVERIFY(typing());
        QCOMPARE(opens(window, serviceTile(window, 0, 0), "showSlideMenu"), QString());
        QVERIFY(closeMenu(window, "showSlideMenu"));
        QVERIFY(!typing());

        item(window, "songSearch")->forceActiveFocus();
        QVERIFY(typing());
        QCOMPARE(opens(window, item(window, "gridHeaderTitle0"), "gridItemMenu"), QString());
        QVERIFY(closeMenu(window, "gridItemMenu"));
        QVERIFY(!typing());
    }

    // The menu of an item's header in Show has what the item's sidebar menu has, and the commands of the header's
    // buttons. The right-click doesn't select the item, because that scrolls the grid.
    void anItemsHeaderInShowOpensTheItemsMenu()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 1));
        QCOMPARE(m_services->selectedIndex(), 0);
        QCOMPARE(opens(window, item(window, "gridHeaderTitle0"), "gridItemMenu"), QString());
        snapshot(window, "song-header");
        QVERIFY(closeMenu(window, "gridItemMenu"));
        QCOMPARE(opens(window, item(window, "gridHeaderTitle1"), "gridItemMenu"), QString());
        QCOMPARE(window->findChild<QObject *>("gridItemMenu")->property("itemId").toString(), itemField(1, "id"));
        QCOMPARE(m_services->selectedIndex(), 0);
        QCOMPARE(listed(window, "gridItemMenu"),
                 (QStringList{"Edit…", "Arrangements", "Hide its slides", "-", "Template", "Background…", "Planned length…",
                              "Slide timer…", "-", "(Relink media…)", "(Remove missing background)", "-",
                              "Remove from service"}));

        QVERIFY(choose(window, "gridItemMenu", "itemArrangements"));
        QTRY_VERIFY(item(window, "serviceArrangementBar1")->property("open").toBool());
        QCOMPARE(opens(window, item(window, "gridHeaderTitle1"), "gridItemMenu"), QString());
        QVERIFY(choose(window, "gridItemMenu", "itemCollapse"));
        QTRY_VERIFY(m_services->collapsed().contains(itemField(1, "id")));
        QCOMPARE(opens(window, item(window, "gridHeaderTitle1"), "gridItemMenu"), QString());
        QVERIFY(listed(window, "gridItemMenu").contains("Show its slides"));
        QVERIFY(choose(window, "gridItemMenu", "editItem"));
        QTRY_COMPARE(window->property("mode").toString(), "edit");
    }

    void theSidebarsItemMenuHasNoneOfTheGridsItems()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QCOMPARE(opens(window, item(window, "gridHeaderTitle0"), "gridItemMenu"), QString());
        QVERIFY(closeMenu(window, "gridItemMenu"));
        QCOMPARE(opens(window, item(window, "serviceItem1"), "itemMenu"), QString());
        QCOMPARE(window->findChild<QObject *>("itemMenu")->property("itemId").toString(), itemField(1, "id"));
        QCOMPARE(listed(window, "itemMenu"),
                 (QStringList{"Template", "Background…", "Planned length…", "Slide timer…", "-", "(Relink media…)",
                              "(Remove missing background)", "-", "Remove from service"}));
        // The Delete key removes the item that was right-clicked here. In Show it acts on the picked slide or item.
        const auto hint = [&](const QString &menu) {
            return menuEntry(window, menu, "removeServiceItem")->property("shortcutText").toString();
        };
        QCOMPARE(hint("itemMenu"), QStringLiteral("\u232B"));
        QVERIFY(closeMenu(window, "itemMenu"));
        QCOMPARE(opens(window, item(window, "gridHeaderTitle0"), "gridItemMenu"), QString());
        QCOMPARE(hint("gridItemMenu"), QString());
    }

    void aServiceHeaderOpensItsOwnMenu()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const QStringList items{"Color", "Rename…", "-", "Remove from service"};
        QCOMPARE(opens(window, item(window, "serviceItem2"), "headerMenu"), QString());
        QCOMPARE(listed(window, "headerMenu"), items);
        QVERIFY(closeMenu(window, "headerMenu"));
        m_services->select(0);
        click(window, "gridCollapse0");   // so the header is in view
        click(window, "gridCollapse1");
        QQuickItem *title = nullptr;
        QPoint placed;
        QTRY_VERIFY((title = findItem(window->contentItem(), "gridHeaderTitle2")) && settled(title, placed));
        QCOMPARE(opens(window, title, "gridHeaderMenu"), QString());
        QCOMPARE(listed(window, "gridHeaderMenu"), items);
        QCOMPARE(window->findChild<QObject *>("gridHeaderMenu")->property("itemId").toString(), itemField(2, "id"));
    }

    // A slide that isn't a song slide has no settings of its own, so its menu has its item's settings.
    void aSlideThatIsNotASongSlideOffersItsItemsActions_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QStringList>("items");
        const QStringList run{"-", "(Time on Screen…)", "Run Macro"};
        QTest::newRow("reading") << "reading" << QStringList{"Edit…", "-", "Template", "Reference", "Slide timer…"} + run;
        QTest::newRow("text") << "text" << QStringList{"Edit text…", "-", "Template", "Background…", "Slide timer…"} + run;
        QTest::newRow("presentation") << "presentation" << QStringList{"Slide timer…"} + run;
        QTest::newRow("media") << "media" << QStringList{"Choose media…", "Slide timer…"} + run;
    }
    void aSlideThatIsNotASongSlideOffersItsItemsActions()
    {
        QFETCH(QString, kind);
        QFETCH(QStringList, items);
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        if (kind == "reading")
            QVERIFY(addReading(sunday));
        else if (kind == "text")
            QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        else if (kind == "presentation")
            QVERIFY(m_services->addStoredPresentation(sunday, storeDeck("Announcements", 2)));
        else
            QVERIFY(m_services->addMedia(sunday, importImage("Sunrise"), "Sunrise", -1));
        QQuickWindow *window = activeOperatorWindow();
        QCOMPARE(opens(window, serviceTile(window, 0, 0), "slideItemMenu"), QString());
        QCOMPARE(listed(window, "slideItemMenu"), items);
    }

    void emptySpaceInTheSidebarOffersWhatCanBeMadeThere()
    {
        importImage("Sunrise");
        storeDeck("Announcements");
        QQuickWindow *window = serviceOperatorWindow();
        const QStringList add{"Add song", "Header…", "Text…", "Scripture…", "Blank slide", "Presentation…",
                              "Folder of slide images…"};
        QCOMPARE(opensAt(window, below(item(window, "serviceItems")), "serviceSpaceMenu"), QString());
        QCOMPARE(listed(window, "serviceSpaceMenu"), add);
        QCOMPARE(m_services->selectedIndex(), 0);
        QVERIFY(closeMenu(window, "serviceSpaceMenu"));

        click(window, "drillBack");
        QCOMPARE(opensAt(window, below(item(window, "serviceRows")), "newServiceMenu"), QString());
        QCOMPARE(listed(window, "newServiceMenu"), (QStringList{"New service…", "Import from Planning Center…"}));
        QVERIFY(closeMenu(window, "newServiceMenu"));
        click(window, "songsTab");
        QCOMPARE(opensAt(window, below(item(window, "songList")), "songSpaceMenu"), QString());
        QCOMPARE(listed(window, "songSpaceMenu"), (QStringList{"New song…", "Import"}));
        QVERIFY(closeMenu(window, "songSpaceMenu"));
        click(window, "mediaTab");
        QCOMPARE(opensAt(window, below(item(window, "mediaGrid")), "mediaSpaceMenu"), QString());
        QCOMPARE(listed(window, "mediaSpaceMenu"),
                 (QStringList{"Import", "New Playlist…", "-", "Smaller thumbnails", "Larger thumbnails", "View"}));
        QVERIFY(choose(window, "mediaSpaceMenu", "spaceNewPlaylist"));
        QTest::keyClick(window, Qt::Key_Escape);
        click(window, "mediaKindPresentations");
        QCOMPARE(opensAt(window, below(item(window, "presentationGrid")), "presentationSpaceMenu"), QString());
        QCOMPARE(listed(window, "presentationSpaceMenu"),
                 (QStringList{"Presentation…", "Folder of slide images…", "-", "Delete unused (1)…"}));
    }

    // The gap between two slides is empty space too.
    void emptySpaceInShowAddsAnItemOrChangesTheView()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 1));
        const auto gap = [&] {
            const QQuickItem *tile = serviceTile(window, 0, 0);
            return tile->mapToScene(QPointF(tile->width() + 5, tile->height() / 2)).toPoint();
        };
        QCOMPARE(opensAt(window, gap(), "gridSpaceMenu"), QString());
        QCOMPARE(listed(window, "gridSpaceMenu"),
                 (QStringList{"Add song", "Header…", "Text…", "Scripture…", "Blank slide", "Presentation…",
                              "Folder of slide images…", "-", "Smaller thumbnails", "Larger thumbnails", "View"}));
        const qsizetype items = m_services->items().size();
        QVERIFY(choose(window, "gridSpaceMenu", "addBlank"));
        QCOMPARE(m_services->items().size(), items + 1);

        QCOMPARE(opensAt(window, gap(), "gridSpaceMenu"), QString());
        QVERIFY(choose(window, "gridSpaceMenu", "addScripture"));
        auto *reading = window->findChild<QObject *>("addReadingDialog");
        QTRY_VERIFY(reading->property("opened").toBool());
        QCOMPARE(reading->property("serviceId").toString(), m_services->openId());
        QVERIFY(QMetaObject::invokeMethod(reading, "reject"));
        QTRY_VERIFY(!reading->property("visible").toBool());

        const int width = item(window, "serviceGrid")->property("minTileWidth").toInt();
        QCOMPARE(opensAt(window, gap(), "gridSpaceMenu"), QString());
        QVERIFY(choose(window, "gridSpaceMenu", "spaceLarger"));
        QTRY_VERIFY(item(window, "serviceGrid")->property("minTileWidth").toInt() > width);

        QCOMPARE(opensAt(window, gap(), "gridSpaceMenu"), QString());
        auto *views = window->findChild<QObject *>("spaceViewMenu");
        QVERIFY(clickCentre(window, submenuItem(window->findChild<QObject *>("gridSpaceMenu"), views)));
        QTRY_VERIFY(views->property("opened").toBool());
        QVERIFY(popupItem(views, "spaceViewGrid")->property("chosen").toBool());
        QVERIFY(clickCentre(window, popupItem(views, "spaceViewText")));
        QVERIFY(serviceTile(window, 0, 0, "serviceTextRow"));
    }

    // With no service open, Show lists the picked library song, or nothing if the library has no songs.
    void withNoServiceOpenEmptySpaceInShowMakesOrOpensOne_data()
    {
        QTest::addColumn<bool>("hasSong");
        QTest::addColumn<QString>("menuName");
        QTest::addColumn<QStringList>("items");
        QTest::newRow("no songs") << false << "slideGridNewServiceMenu"
                                  << QStringList{"New service…", "Import from Planning Center…", "-", "Open service"};
        QTest::newRow("a library song") << true << "slideGridMenu"
                                        << QStringList{"Edit…", "Arrangements", "(Add to service (open a service first))", "-",
                                                       "New service…", "Open service", "-", "Smaller thumbnails",
                                                       "Larger thumbnails"};
    }
    void withNoServiceOpenEmptySpaceInShowMakesOrOpensOne()
    {
        QFETCH(bool, hasSong);
        QFETCH(QString, menuName);
        QFETCH(QStringList, items);
        if (hasSong)
            makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->createService("Old"));
        m_services->removeService(m_services->openId());
        QCOMPARE(m_services->openId(), QString());
        QQuickWindow *window = activeOperatorWindow();
        QCOMPARE(opensAt(window, below(item(window, "slideGrid")), menuName), QString());
        QCOMPARE(listed(window, menuName), items);

        auto *menu = window->findChild<QObject *>(menuName);
        QQuickItem *open = nullptr;
        QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, open),
                                          Q_ARG(int, menu->property("count").toInt() - (hasSong ? 4 : 1))));
        auto *services = open->property("subMenu").value<QObject *>();
        QVERIFY(services && clickCentre(window, open));
        QTRY_VERIFY(services->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(services, "openService0")));
        QTRY_COMPARE(m_services->openTitle(), "Sunday");
    }

    void aLibrarySongsEmptySpaceIsAboutTheSong()
    {
        makeSundayService();
        m_services->showLibrarySong();
        QQuickWindow *window = activeOperatorWindow();
        QTRY_VERIFY(item(window, "slideTile0")->isVisible());
        QCOMPARE(opensAt(window, below(item(window, "slideGrid")), "slideGridMenu"), QString());
        QCOMPARE(listed(window, "slideGridMenu"),
                 (QStringList{"Edit…", "Arrangements", "Add to service", "-", "Smaller thumbnails", "Larger thumbnails"}));
        const qsizetype items = m_services->items().size();
        QVERIFY(choose(window, "slideGridMenu", "slideGridAdd"));
        QCOMPARE(m_services->items().size(), items + 1);
    }

    void aSlideInEditsStripOpensItsMenu()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nFirst\n\nSecond\n\nChorus\nThird\n"));
        QQuickWindow *window = activeOperatorWindow();
        m_songs->goLive(0);
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songs->selectedId())));
        QQuickItem *tile = nullptr;
        QPoint placed;
        QTRY_VERIFY((tile = findItem(item(window, "slideStrip"), "previewTile1")) && tile->isVisible()
                    && settled(tile, placed) && placed.x() < 300);
        QCOMPARE(opens(window, tile, "slideContextMenu"), QString());
        QVERIFY(closeMenu(window, "slideContextMenu"));
    }

    // In Edit's strip too. An item that works on the selection selects the clicked slide first.
    void aRightClickInTheStripKeepsTheSelection()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nFirst\n\nSecond\n\nThird\n"));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songs->selectedId())));
        const auto tile = [&](int i) { return findItem(item(window, "slideStrip"), QStringLiteral("previewTile%1").arg(i)); };
        QPoint placed;
        QTRY_VERIFY(tile(2) && tile(2)->isVisible() && settled(tile(2), placed) && placed.x() < 300);
        auto *session = window->findChild<SongEditor *>();
        QTest::mouseClick(window, Qt::LeftButton, {}, centreOf(*tile(0)));
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centreOf(*tile(1)));
        const QStringList selected = session->selectedKeys();
        QCOMPARE(selected.size(), 2);
        const auto enabled = [&](const QString &name) {
            return popupItem(window->findChild<QObject *>("slideContextMenu"), name)->isEnabled();
        };

        // On one of them, the menu is for both, and what acts on one slide is off.
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*tile(1)));
        QTRY_VERIFY(window->findChild<QObject *>("slideContextMenu")->property("opened").toBool());
        QCOMPARE(marks(window).size(), 2);
        for (const char *name : {"insertSlideItem", "duplicateSlideItem", "copySlideStyleItem", "deleteSlideItem"})
            QVERIFY2(!enabled(QLatin1String(name)), name);
        QVERIFY(enabled("toggleSlideEnabledItem"));
        QVERIFY(closeMenu(window, "slideContextMenu"));
        QCOMPARE(session->selectedKeys(), selected);

        QCOMPARE(opens(window, tile(2), "slideContextMenu"), QString());   // it marks one slide
        QCOMPARE(session->selectedKeys(), selected);
        QVERIFY(enabled("deleteSlideItem"));
        QVERIFY(closeMenu(window, "slideContextMenu"));
        QCOMPARE(session->selectedKeys(), selected);

        QCOMPARE(opens(window, tile(2), "slideContextMenu"), QString());
        QVERIFY(choose(window, "slideContextMenu", "copySlideStyleItem"));
        QCOMPARE(session->selectedKeys(), selected);
        QCOMPARE(opens(window, tile(2), "slideContextMenu"), QString());
        QVERIFY(choose(window, "slideContextMenu", "toggleSlideEnabledItem"));
        const QString third = session->previewSlides()[2].toMap()["key"].toString();
        QCOMPARE(session->selectedKeys(), QStringList{third});
        QVERIFY(!session->slideEnabled());
        QVERIFY(session->selectSlidesOf(session->songId(), selected));
        QVERIFY(session->slideEnabled() && !session->slideEnabledMixed());
    }

    void theLivePreviewOpensItsMenu()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *preview = item(window, "livePreviewFrame");
        QCOMPARE(opens(window, preview, "previewMenu"), QString());
        QCOMPARE(listed(window, "previewMenu"),
                 (QStringList{"Show in the Grid", "Watch", "-", "Clear Text", "Clear Background", "Clear Lower Third",
                              "Clear Props", "Black", "Logo", "Clear All"}));
        QCOMPARE(menuEntry(window, "previewMenu", "previewClearAll")->property("shortcutText").toString(), "Esc");
        snapshot(window, "previewMenu-live");
        const QVariantList before = onScreen();
        QVERIFY(closeMenu(window, "previewMenu"));
        QCOMPARE(onScreen(), before);   // that Esc didn't clear
        QVERIFY(clickOutsideOnlyCloses(window, preview, "previewMenu", serviceTile(window, 1, 0)));
        // The live keys work again.
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());

        // The mark leaves "Output Clear" readable.
        QCOMPARE(opens(window, preview, "previewMenu"), QString());
        QVERIFY(item(window, "outputClearOverlay")->isVisible());
        snapshot(window, "previewMenu-clear");
    }

    // Each live item clicks its button, which runs the named command.
    void theLivePreviewsItemsDoWhatTheButtonsDo_data()
    {
        QTest::addColumn<QString>("menuItem");
        QTest::addColumn<QString>("button");
        QTest::addColumn<QStringList>("changed");
        QTest::newRow("text") << "previewClearText" << "clearTextButton" << QStringList{"text"};
        QTest::newRow("background") << "previewClearBackground" << "clearBackgroundButton" << QStringList{"background"};
        QTest::newRow("lower third") << "previewClearLowerThird" << "clearLowerThirdButton" << QStringList{"lower third"};
        QTest::newRow("props") << "previewClearProps" << "clearPropsButton" << QStringList{"props"};
        QTest::newRow("black") << "previewBlack" << "blackButton" << QStringList{"black"};
        QTest::newRow("logo") << "previewLogo" << "logoButton" << QStringList{"logo"};
        QTest::newRow("all") << "previewClearAll" << "clearAllButton"
                             << QStringList{"text", "background", "lower third", "props"};
    }
    void theLivePreviewsItemsDoWhatTheButtonsDo()
    {
        QFETCH(QString, menuItem);
        QFETCH(QString, button);
        QFETCH(QStringList, changed);
        QQuickWindow *window = liveRailWindow();
        const auto off = [&] {
            QStringList found;
            if (m_live->textCleared())
                found << "text";
            if (m_live->backgroundCleared())
                found << "background";
            if (m_live->lowerThirdCleared())
                found << "lower third";
            if (m_live->props()->count() == 0)
                found << "props";
            if (m_live->cover() != LiveState::Cover::None)
                found << (m_live->cover() == LiveState::Cover::Black ? "black" : "logo");
            return found;
        };
        QCOMPARE(off(), QStringList());
        QSignalSpy clicked(item(window, button), SIGNAL(clicked()));
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        QVERIFY(menuEntry(window, "previewMenu", menuItem)->property("enabled").toBool());
        QVERIFY(choose(window, "previewMenu", menuItem));
        QCOMPARE(off(), changed);
        QCOMPARE(clicked.size(), 1);
    }

    void theLivePreviewsMenuNamesWhatItDoes()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *preview = item(window, "livePreviewFrame");
        m_live->clearBackground();
        m_live->goToBlack();
        QCOMPARE(opens(window, preview, "previewMenu"), QString());
        QObject *background = menuEntry(window, "previewMenu", "previewClearBackground");
        QCOMPARE(background->property("text").toString(), "Show Background");
        QCOMPARE(background->property("shortcutText").toString(), QString());
        QVERIFY(menuEntry(window, "previewMenu", "previewBlack")->property("chosen").toBool());
        QVERIFY(!menuEntry(window, "previewMenu", "previewLogo")->property("chosen").toBool());
        QVERIFY(choose(window, "previewMenu", "previewClearBackground"));
        QVERIFY(!m_live->backgroundCleared());
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
    }

    void theLivePreviewShowsTheLiveSlideInTheGrid()
    {
        QQuickWindow *window = liveRailWindow();
        window->resize(1500, 600);
        QQuickItem *grid = item(window, "serviceGrid");
        const auto inView = [&] { return grid->property("contentY").toDouble() < 100; };
        QTRY_VERIFY(grid->height() < 500);
        serviceTile(window, 4, 2);   // scrolls down
        QVERIFY(!inView());
        QVERIFY(m_services->createService("Elsewhere"));
        // Show resets its scroll position a moment after it lists another service.
        const auto scrollSettles = [&] {
            double last = -1e9;
            return QTest::qWaitFor([&] {
                const double now = grid->property("contentY").toDouble();
                return std::exchange(last, now) == now;
            });
        };
        QVERIFY(scrollSettles());
        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        QVERIFY(choose(window, "previewMenu", "previewShowLive"));
        QCOMPARE(m_services->openTitle(), "Sunday");
        QTRY_VERIFY(inView());
        QCOMPARE(onScreen(), before);

        m_live->clearAll();
        m_services->removeService(m_services->openId());
        QTRY_VERIFY(!grid->isVisible());
        QVERIFY(scrollSettles());
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        QVERIFY(!menuEntry(window, "previewMenu", "previewShowLive")->property("enabled").toBool());
    }

    void theLivePreviewChoosesWhatToWatch()
    {
        QQuickWindow *window = liveRailWindow();
        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        auto *watch = window->findChild<QObject *>("previewWatchMenu");
        QVERIFY(clickCentre(window, submenuItem(window->findChild<QObject *>("previewMenu"), watch)));
        QTRY_VERIFY(watch->property("opened").toBool());
        QVERIFY(popupItem(watch, "previewWatch0")->property("chosen").toBool());
        QVERIFY(clickCentre(window, popupItem(watch, "previewWatch1")));
        QTRY_VERIFY(!item(window, "audiencePreview")->isVisible());
        QCOMPARE(item(window, "previewModeToggle")->property("currentIndex").toInt(), 1);
        QCOMPARE(onScreen(), before);
    }

    void theBackgroundCardOpensItsMenu()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *card = item(window, "backgroundCard");
        QCOMPARE(opensAt(window, heading(card), "backgroundMenu"), QString());
        QCOMPARE(listed(window, "backgroundMenu"), (QStringList{"Choose…", "-", "Fade Out", "None"}));
        QVERIFY(closeMenu(window, "backgroundMenu"));
        // A right-click on one of the card's buttons is for the card too.
        QCOMPARE(opens(window, item(window, "backgroundFade"), "backgroundMenu"), QString());
        QVERIFY(choose(window, "backgroundMenu", "backgroundMenuFade"));
        QVERIFY(m_live->backgroundCleared());
        QCOMPARE(opensAt(window, heading(card), "backgroundMenu"), QString());
        QCOMPARE(listed(window, "backgroundMenu"), (QStringList{"Choose…", "-", "Show", "Fade In", "None"}));
        QVERIFY(choose(window, "backgroundMenu", "backgroundMenuShow"));
        QVERIFY(!m_live->backgroundCleared());
        QCOMPARE(opensAt(window, heading(card), "backgroundMenu"), QString());
        QVERIFY(choose(window, "backgroundMenu", "backgroundMenuNone"));
        QCOMPARE(m_live->property("backgroundId").toString(), QString());

        QCOMPARE(opensAt(window, heading(card), "backgroundMenu"), QString());
        QCOMPARE(listed(window, "backgroundMenu"), (QStringList{"Choose…", "-", "(Fade Out)", "(None)"}));
        QVERIFY(choose(window, "backgroundMenu", "backgroundMenuChoose"));
        QTRY_VERIFY(window->findChild<QObject *>("backgroundPicker")->property("opened").toBool());
    }

    void aVideosBackgroundCardHasItsControls()
    {
        QQuickWindow *window = liveRailWindow();
        // No video plays offscreen, so this shows the controls that a video has. It drops the binding.
        QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));
        QQuickItem *card = item(window, "backgroundCard");
        QTRY_COMPARE(menuEntry(window, "backgroundMenu", "backgroundMenuMute")->property("text").toString(),
                     item(window, "backgroundMute")->property("active").toBool() ? "Mute" : "Unmute");
        QCOMPARE(opensAt(window, heading(card), "backgroundMenu"), QString());
        const QStringList entries = listed(window, "backgroundMenu");
        QCOMPARE(entries.size(), 8);
        QCOMPARE(entries.mid(0, 3), (QStringList{"Choose…", "-", "Pause"}));
        QCOMPARE(entries.mid(5), (QStringList{"-", "Fade Out", "None"}));
        snapshot(window, "backgroundMenu-video");
        QVERIFY(closeMenu(window, "backgroundMenu"));

        for (const auto &[entry, button] : {std::pair{"backgroundMenuPause", "backgroundPlayPause"},
                                            {"backgroundMenuMute", "backgroundMute"},
                                            {"backgroundMenuLoop", "backgroundLoop"}}) {
            QQuickItem *onCard = item(window, button);
            QCOMPARE(menuEntry(window, "backgroundMenu", entry)->property("enabled").toBool(), onCard->isEnabled());
            QSignalSpy clicked(onCard, SIGNAL(clicked()));
            QCOMPARE(opensAt(window, heading(card), "backgroundMenu"), QString());
            QVERIFY2(choose(window, "backgroundMenu", entry), entry);
            QCOMPARE(clicked.size(), 1);
        }
        QVERIFY(m_live->property("backgroundPaused").toBool());
    }

    // A card's heading, its empty space and its + button open the same menu. Its rows have their own.
    void aRailCardOpensItsMenu_data()
    {
        QTest::addColumn<QString>("card");
        QTest::addColumn<QString>("menuName");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("dialog");
        QTest::newRow("timers") << "stageTimersCard" << "addStageTimerMenu" << "New stage timer…" << "stageTimerDialog";
        QTest::newRow("props") << "propsCard" << "addPropMenu" << "New prop…" << "propDialog";
        QTest::newRow("messages") << "stageMessagesCard" << "addStageMessageMenu" << "New stage message…" << "stageMessageDialog";
        QTest::newRow("macros") << "macrosCard" << "addMacroMenu" << "New macro…" << "macroDialog";
    }
    void aRailCardOpensItsMenu()
    {
        QFETCH(QString, card);
        QFETCH(QString, menuName);
        QFETCH(QString, text);
        QFETCH(QString, dialog);
        QQuickWindow *window = liveRailWindow();
        QCOMPARE(opensAt(window, heading(item(window, card)), menuName), QString());
        QCOMPARE(listed(window, menuName), QStringList{text});
        QVERIFY(clickOutsideOnlyCloses(window, item(window, menuName.chopped(4)), menuName, serviceTile(window, 1, 0)));
        QCOMPARE(opensAt(window, heading(item(window, card)), menuName), QString());
        QVERIFY(choose(window, menuName, menuName + "Item"));
        QTRY_VERIFY(window->findChild<QObject *>(dialog)->property("opened").toBool());
    }

    void theStageLayoutCardChangesTheLayout()
    {
        visualis::Template band = visualis::builtInStageTemplate();
        band.id = QUuid::createUuid();
        band.name = "Band";
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(band).ok);
        QQuickWindow *window = liveRailWindow();
        auto *layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        QQuickItem *card = item(window, "stageLayoutCard");
        QCOMPARE(opensAt(window, heading(card), "stageLayoutMenu"), QString());
        const QStringList entries = listed(window, "stageLayoutMenu");
        QCOMPARE(entries.mid(0, 2), (QStringList{"Edit Stage…", "-"}));
        QCOMPARE(entries.size(), 4);   // the built-in layout and Band
        const int drawn = entries.indexOf(layout->name()) - 2;
        const int other = drawn == 0 ? 1 : 0;
        const auto entry = [&](int i) { return popupItem(window->findChild<QObject *>("stageLayoutMenu"), QStringLiteral("stageLayout%1").arg(i)); };
        QVERIFY(entry(drawn)->property("chosen").toBool());
        QVERIFY(!entry(other)->property("chosen").toBool());
        QVERIFY(choose(window, "stageLayoutMenu", QStringLiteral("stageLayout%1").arg(other)));
        QCOMPARE(layout->name(), entries[other + 2]);
        QCOMPARE(item(window, "railStageLayoutChoice")->property("currentText").toString(), entries[other + 2]);

        QCOMPARE(opensAt(window, heading(card), "stageLayoutMenu"), QString());
        QVERIFY(choose(window, "stageLayoutMenu", "stageLayoutEdit"));
        QTRY_COMPARE(window->property("mode").toString(), "theme");
    }

    void theStripsUnderTheRailOpenTheirMenus()
    {
        QQuickWindow *window = liveRailWindow();
        putAMessageAndATimerUp();
        QPoint placed;
        QTRY_VERIFY(settled(item(window, "stageMessageStripText"), placed));

        QCOMPARE(opens(window, item(window, "stageTimerStripName"), "stageTimerStripMenu"), QString());
        QCOMPARE(listed(window, "stageTimerStripMenu"),
                 (QStringList{"New stage timer…", "-", "Pause", "Restart", "Clear Timer"}));
        QVERIFY(choose(window, "stageTimerStripMenu", "stageTimerStripPause"));
        QVERIFY(m_live->stageTimer()->isPaused());
        QCOMPARE(opens(window, item(window, "stageTimerStripName"), "stageTimerStripMenu"), QString());
        QVERIFY(listed(window, "stageTimerStripMenu").contains("Resume"));
        QVERIFY(choose(window, "stageTimerStripMenu", "stageTimerStripClear"));
        QCOMPARE(m_live->stageTimer()->name(), QString());

        QTRY_VERIFY(settled(item(window, "stageMessageStripText"), placed));
        QCOMPARE(opens(window, item(window, "stageMessageStripText"), "stageMessageStripMenu"), QString());
        QCOMPARE(listed(window, "stageMessageStripMenu"), (QStringList{"New stage message…", "-", "Clear Message"}));
        QVERIFY(choose(window, "stageMessageStripMenu", "stageMessageStripClear"));
        QCOMPARE(m_live->stageMessage()->text(), QString());
    }

    // The button opens a menu with the settings it uses, and the item opens those settings.
    void aClearButtonsMenuHasItsTransitions_data()
    {
        QTest::addColumn<QString>("button");
        QTest::addColumn<QStringList>("items");
        QTest::addColumn<QString>("chosen");
        QTest::addColumn<QString>("popup");
        QTest::newRow("text") << "clearTextButton" << QStringList{"Text Transition…"}
                              << "clearButtonText" << "contentOperatorTransitionPopup";
        QTest::newRow("background") << "clearBackgroundButton" << QStringList{"Background Transition…"}
                                    << "clearButtonBackground" << "backgroundOperatorTransitionPopup";
        QTest::newRow("all") << "clearAllButton" << QStringList{"Text Transition…", "Background Transition…"}
                             << "clearButtonBackground" << "backgroundOperatorTransitionPopup";
    }
    void aClearButtonsMenuHasItsTransitions()
    {
        QFETCH(QString, button);
        QFETCH(QStringList, items);
        QFETCH(QString, chosen);
        QFETCH(QString, popup);
        QQuickWindow *window = liveRailWindow();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));   // the rail shows here too
        const QVariantList before = onScreen();
        QPoint placed;
        QTRY_VERIFY(settled(item(window, button), placed));
        QCOMPARE(opens(window, item(window, button), "clearButtonMenu"), QString());
        QCOMPARE(listed(window, "clearButtonMenu"), items);
        QVERIFY(choose(window, "clearButtonMenu", chosen));
        QTRY_VERIFY(window->findChild<QObject *>(popup)->property("opened").toBool());
        QCOMPARE(window->property("mode").toString(), "show");
        QCOMPARE(onScreen(), before);
    }

    void theLogoButtonsMenuOpensItsSettings()
    {
        QQuickWindow *window = liveRailWindow();
        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, "logoButton"), "logoButtonMenu"), QString());
        QCOMPARE(listed(window, "logoButtonMenu"), QStringList{"Logo Settings…"});
        QVERIFY(choose(window, "logoButtonMenu", "logoButtonSettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QTRY_VERIFY(settings->isVisible() && findItem(settings->contentItem(), "generalPane")->isVisible());
        QCOMPARE(onScreen(), before);
    }

    // A right-click on a button with no settings of its own does nothing.
    void theOtherButtonsHaveNoMenu()
    {
        QQuickWindow *window = liveRailWindow();
        const QVariantList before = onScreen();
        for (const char *name : {"blackButton", "clearPropsButton", "clearLowerThirdButton"}) {
            QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, name)));
            QVERIFY2(!dialogOpen(window) && marks(window).isEmpty() && onScreen() == before, name);
        }
    }

    void anOutputPillsMenuTurnsTheOutputOff()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *pill = item(window, "audienceOutputToggle");
        QCOMPARE(opens(window, pill, "audienceOutputMenu"), QString());
        QStringList entries = listed(window, "audienceOutputMenu");
        QCOMPARE(entries.mid(1), (QStringList{"Displays Settings…", "-", "Turn Off"}));
        QCOMPARE(menuEntry(window, "audienceOutputMenu", "audienceOutputTurn")->property("shortcutText").toString(), "⇧⌘1");
        QVERIFY(clickOutsideOnlyCloses(window, pill, "audienceOutputMenu", serviceTile(window, 1, 0)));

        QCOMPARE(opens(window, item(window, "stageOutputToggle"), "stageOutputMenu"), QString());
        QVERIFY(choose(window, "stageOutputMenu", "stageOutputTurn"));
        QCOMPARE(outputs()->turnedOff(), QStringList{"stage"});
        QCOMPARE(opens(window, item(window, "stageOutputToggle"), "stageOutputMenu"), QString());
        QVERIFY(listed(window, "stageOutputMenu").contains("Turn On"));
        QVERIFY(choose(window, "stageOutputMenu", "stageOutputSettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QTRY_VERIFY(settings->isVisible() && findItem(settings->contentItem(), "displaysPane")->isVisible());
    }

    void theMidiPillsMenuTurnsMidiOffAndOpensItsSettings()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *pill = item(window, "midiActivityLight");
        if (!pill->isVisible())
            QSKIP("no MIDI on this platform");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QCOMPARE(opens(window, pill, "midiMenu"), QString());
        QCOMPARE(listed(window, "midiMenu"), (QStringList{"MIDI Settings…", "Mappings…", "-", "Turn Off"}));
        QVERIFY(mappings->midiEnabled());
        QVERIFY(choose(window, "midiMenu", "midiTurn"));
        QVERIFY(!mappings->midiEnabled());
        QCOMPARE(opens(window, pill, "midiMenu"), QString());
        QVERIFY(choose(window, "midiMenu", "midiTurn"));
        QVERIFY(mappings->midiEnabled());
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        for (const auto &[entry, pane] : {std::pair{"midiSettings", "midiPane"}, {"midiMappings", "mappingsPane"}}) {
            QCOMPARE(opens(window, pill, "midiMenu"), QString());
            QVERIFY(choose(window, "midiMenu", QLatin1String(entry)));
            QTRY_VERIFY(settings->isVisible() && findItem(settings->contentItem(), QLatin1String(pane))->isVisible());
            settings->close();
            window->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(window));
        }
    }

    void theToolbarsEmptySpaceHidesTheRail()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *title = item(window, "toolbarTitle");
        QCOMPARE(opens(window, title, "toolbarMenu"), QString());
        QCOMPARE(listed(window, "toolbarMenu"), QStringList{"Hide Preview & Outputs"});
        QVERIFY(choose(window, "toolbarMenu", "toolbarRail"));
        QVERIFY(!window->property("rightRailVisible").toBool());

        // The search field isn't empty space.
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, "globalSearchField")));
        QVERIFY(!window->findChild<QObject *>("toolbarMenu")->property("visible").toBool());
    }

    // Nothing on an output changes when one of these menus opens, or closes by Esc or a click outside. The live keys
    // then work again.
    void closingAMenuOfTheRailOrTheToolbarChangesNothing_data()
    {
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("menuName");
        QTest::newRow("live preview") << "livePreviewFrame" << "previewMenu";
        QTest::newRow("Clear All") << "clearAllButton" << "clearButtonMenu";
        QTest::newRow("Clear Text") << "clearTextButton" << "clearButtonMenu";
        QTest::newRow("Clear Bg") << "clearBackgroundButton" << "clearButtonMenu";
        QTest::newRow("Logo") << "logoButton" << "logoButtonMenu";
        QTest::newRow("background") << "backgroundFade" << "backgroundMenu";
        QTest::newRow("stage layout") << "railStageLayoutChoice" << "stageLayoutMenu";
        QTest::newRow("timers") << "addStageTimer" << "addStageTimerMenu";
        QTest::newRow("props") << "addProp" << "addPropMenu";
        QTest::newRow("messages") << "addStageMessage" << "addStageMessageMenu";
        QTest::newRow("macros") << "addMacro" << "addMacroMenu";
        QTest::newRow("timer strip") << "clearStageTimer" << "stageTimerStripMenu";
        QTest::newRow("message strip") << "clearStageMessage" << "stageMessageStripMenu";
        QTest::newRow("audience") << "audienceOutputToggle" << "audienceOutputMenu";
        QTest::newRow("stage") << "stageOutputToggle" << "stageOutputMenu";
        QTest::newRow("MIDI") << "midiActivityLight" << "midiMenu";
        QTest::newRow("toolbar") << "toolbarTitle" << "toolbarMenu";
    }
    void closingAMenuOfTheRailOrTheToolbarChangesNothing()
    {
        QFETCH(QString, target);
        QFETCH(QString, menuName);
        QQuickWindow *window = liveRailWindow();
        putAMessageAndATimerUp();
        QPoint placed;
        QTRY_VERIFY(settled(item(window, "clearStageMessage"), placed));
        if (!item(window, target)->isVisible())
            QSKIP("not on this platform");
        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, target), menuName), QString());
        QVERIFY(closeMenu(window, menuName));
        QCOMPARE(onScreen(), before);
        QVERIFY(clickOutsideOnlyCloses(window, item(window, target), menuName, serviceTile(window, 1, 0)));
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 2);
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
    }

    // A MIDI cue or a key on another window can change what's live while a menu is open. The item keeps the label that
    // the operator read, and then does what the label says or nothing. Most of these buttons are toggles, so a click
    // through to the button would undo the cue.
    void anItemNeverDoesMoreThanItsLabelSaid_data()
    {
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("menuName");
        QTest::addColumn<QString>("entry");
        QTest::newRow("clear background") << "livePreviewFrame" << "previewMenu" << "previewClearBackground";
        QTest::newRow("black") << "livePreviewFrame" << "previewMenu" << "previewBlack";
        QTest::newRow("logo") << "livePreviewFrame" << "previewMenu" << "previewLogo";
        QTest::newRow("fade out") << "backgroundFade" << "backgroundMenu" << "backgroundMenuFade";
        QTest::newRow("pause") << "backgroundFade" << "backgroundMenu" << "backgroundMenuPause";
        QTest::newRow("pause timer") << "stageTimerStripName" << "stageTimerStripMenu" << "stageTimerStripPause";
        QTest::newRow("clear message") << "stageMessageStripText" << "stageMessageStripMenu" << "stageMessageStripClear";
        QTest::newRow("output") << "stageOutputToggle" << "stageOutputMenu" << "stageOutputTurn";
        QTest::newRow("MIDI") << "midiActivityLight" << "midiMenu" << "midiTurn";
    }
    void anItemNeverDoesMoreThanItsLabelSaid()
    {
        QFETCH(QString, target);
        QFETCH(QString, menuName);
        QFETCH(QString, entry);
        QQuickWindow *window = liveRailWindow();
        putAMessageAndATimerUp();
        if (entry == "backgroundMenuPause")
            QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));   // as for a video
        QPoint placed;
        QTRY_VERIFY(settled(item(window, "clearStageMessage"), placed));
        if (!item(window, target)->isVisible())
            QSKIP("not on this platform");
        QCOMPARE(opens(window, item(window, target), menuName), QString());
        const QStringList read = listed(window, menuName);

        // What a cue does while the menu is open. Each is what the item itself would do, or a new message.
        auto *messages = m_engine->singletonInstance<StageMessages *>("Visualis.Ui", "StageMessages");
        const QHash<QString, std::function<void()>> cues{
            {"previewClearBackground", [&] { m_live->clearBackground(); }},
            {"previewBlack", [&] { m_live->goToBlack(); }},
            {"previewLogo", [&] { m_live->goToLogo(); }},
            {"backgroundMenuFade", [&] { m_live->fadeBackground(); }},
            {"backgroundMenuPause", [&] { m_live->toggleBackgroundPaused(); }},
            {"stageTimerStripPause", [&] { m_live->stageTimer()->pause(); }},
            {"stageMessageStripClear", [&] {
                 messages->add("Two minutes", 0);
                 m_live->stageMessage()->show(
                     QUuid::fromString(messages->data(messages->index(1), StageMessages::IdRole).toString()));
             }},
            {"stageOutputTurn", [&] { outputs()->toggle("stage"); }},
            {"midiTurn", [&] {
                 m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings")->setMidiEnabled(false);
             }}};
        const QVariantList before = onScreen();
        cues[entry]();
        const QVariantList byCue = onScreen();
        QVERIFY(byCue != before);
        QTest::qWait(50);   // nothing in the menu changes or moves
        QCOMPARE(listed(window, menuName), read);

        QVERIFY(choose(window, menuName, entry));
        QCOMPARE(onScreen(), byCue);

        // The next time, the menu has the new state.
        QCOMPARE(opens(window, item(window, target), menuName), QString());
        if (entry == "previewBlack" || entry == "previewLogo")
            QVERIFY(menuEntry(window, menuName, entry)->property("chosen").toBool());
        else if (entry != "stageMessageStripClear")
            QVERIFY(listed(window, menuName) != read);
        QVERIFY(choose(window, menuName, entry));
        QVERIFY(onScreen() != byCue);
    }

    // The panel and what's typed stay behind a result's menu (#641).
    void aSearchResultOpensItsMenu()
    {
        makeSongs({"Amazing Grace"});
        importImage("Grace");
        QQuickWindow *window = liveRailWindow();
        QQuickItem *field = item(window, "globalSearchField");
        const auto *panel = window->findChild<QObject *>("searchPanel");
        const auto open = [&] { return panel->property("visible").toBool() && field->property("text") == "grace"; };
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        for (const char letter : {'g', 'r', 'a', 'c', 'e'})
            QTest::keyClick(window, letter);
        QPoint placed;
        QTRY_VERIFY(panel->property("opened").toBool() && settled(item(window, "searchMedia0"), placed));

        QCOMPARE(opens(window, item(window, "searchSong0"), "searchResultMenu"), QString());
        QCOMPARE(listed(window, "searchResultMenu"), (QStringList{"Add to service", "Edit…", "-", "Show Live"}));
        QVERIFY(open());
        QVERIFY(closeMenu(window, "searchResultMenu"));
        QVERIFY(open());
        QTRY_VERIFY(field->hasActiveFocus());
        QVERIFY(clickOutsideOnlyCloses(window, item(window, "searchSong0"), "searchResultMenu", serviceTile(window, 1, 0)));
        QVERIFY(open());
        QTRY_VERIFY(field->hasActiveFocus());

        const qsizetype items = m_services->items().size();
        QCOMPARE(opens(window, item(window, "searchMedia0"), "searchResultMenu"), QString());
        QCOMPARE(listed(window, "searchResultMenu"), QStringList{"Add to service"});
        QVERIFY(choose(window, "searchResultMenu", "searchMenuAdd"));
        QCOMPARE(m_services->items().size(), items + 1);
        QVERIFY(open());   // for the next one, as after a click on +
        QTRY_VERIFY(field->hasActiveFocus());

        QPoint again;
        QTRY_VERIFY(settled(item(window, "searchSong0"), again));
        QCOMPARE(opens(window, item(window, "searchSong0"), "searchResultMenu"), QString());
        QVERIFY(choose(window, "searchResultMenu", "searchMenuShow"));
        QTRY_COMPARE(m_live->property("songTitle").toString(), "Amazing Grace");
        QTRY_VERIFY(!panel->property("visible").toBool());
        QVERIFY(!field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Right);   // the keys drive the output again
        QCOMPARE(m_live->slideIndex(), 1);
    }

    void aSearchResultsMenuEditsTheSong()
    {
        const QString grace = makeSongs({"Amazing Grace"}).first();
        QQuickWindow *window = activeOperatorWindow();
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item(window, "globalSearchField")->hasActiveFocus());
        QTest::keyClick(window, 'g');
        QPoint placed;
        QTRY_VERIFY(window->findChild<QObject *>("searchPanel")->property("opened").toBool()
                    && settled(item(window, "searchSong0"), placed));
        QCOMPARE(opens(window, item(window, "searchSong0"), "searchResultMenu"), QString());
        QCOMPARE(listed(window, "searchResultMenu"),
                 (QStringList{"(Add to service (open a service first))", "Edit…", "-", "Show Live"}));
        QVERIFY(choose(window, "searchResultMenu", "searchMenuEdit"));
        QTRY_COMPARE(window->property("mode").toString(), "edit");
        QCOMPARE(window->findChild<SongEditor *>()->songId(), grace);
        QVERIFY(!m_live->hasSlide());
    }
};

QTEST_MAIN(RightClickMenusTest)
#include "tst_rightclickmenus.moc"
