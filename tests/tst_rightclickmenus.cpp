#include "operatorharness.h"
#include "testbibles.h"
#include "testbuild.h"
#include "library/showselection.h"
#include "library/songeditor.h"
#include "live/stagemessages.h"
#include "scripture/biblelibrary.h"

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
                m_live->property("backgroundId"), m_live->property("backgroundCleared")};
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

    // A point near the bottom of `list`, below its rows.
    static QPoint below(const QQuickItem *list)
    {
        return list->mapToScene(QPointF(list->width() / 2, list->height() - 6)).toPoint();
    }

    static bool closeMenu(QQuickWindow *window, const QString &menuName)
    {
        QTest::keyClick(window, Qt::Key_Escape);
        auto *menu = window->findChild<QObject *>(menuName);
        return QTest::qWaitFor([&] { return !menu->property("visible").toBool() && marks(window).isEmpty(); });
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
};

QTEST_MAIN(RightClickMenusTest)
#include "tst_rightclickmenus.moc"
