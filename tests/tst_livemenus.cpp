#include "menuhelpers.h"
#include "operatorharness.h"
#include "testbuild.h"
#include "input/inputmappings.h"
#include "library/churchlogo.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"
#include "library/songeditor.h"
#include "library/templatelibrary.h"
#include "live/props.h"
#include "live/stagemessages.h"
#include "live/stagetimers.h"
#include "output/outputcontroller.h"
#include "output/previewlayout.h"
#include "output/stagelayout.h"
#include "template/template.h"

#include <QQmlProperty>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the right-click menus that the operator opens while a service is live. They are the menus of the right rail,
// the toolbar (#572) and a search result (#641). tst_rightclickmenus tests the menus of Show and the sidebar.
class LiveMenusTest : public OperatorHarness
{
    Q_OBJECT

private:
    // Returns what the audience and the stage see, and the switches that an operator's click can change.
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

    // Right-clicks `item`. Returns "" if its menu opened, one target was marked, nothing on screen changed and Show
    // didn't scroll.
    [[nodiscard]] QString opens(QQuickWindow *window, QQuickItem *item, const QString &menuName)
    {
        return item ? opensAt(window, centreOf(*item), menuName) : QStringLiteral("no such item");
    }
    [[nodiscard]] QString opensAt(QQuickWindow *window, QPoint at, const QString &menuName)
    {
        const auto state = [&] { return onScreen() << item(window, "serviceGrid")->property("contentY"); };
        const QString problem = rightClickOpens(window, at, window, menuName, state, [&] {
            const qsizetype marked = marks(window);
            return marked == 1 ? QString() : QStringLiteral("%1 things were marked").arg(marked);
        });
        if (problem.isEmpty())
            snapshot(window, menuName);
        return problem;
    }
    static QStringList listed(QQuickWindow *window, const QString &menuName)
    {
        return menuTexts(window->findChild<QObject *>(menuName));
    }
    bool choose(QQuickWindow *window, const QString &menuName, const QString &itemName)
    {
        return chooseFromMenu(window, window->findChild<QObject *>(menuName), itemName);
    }

    // Returns how many targets have a visible mark.
    static qsizetype marks(QQuickWindow *window)
    {
        qsizetype found = 0;
        forEachItem(window->contentItem(), [&](QQuickItem *i) {
            if (i->objectName() == QLatin1String("menuMark") && i->isVisible() && i->parentItem()->property("marked").toBool())
                ++found;
        });
        return found;
    }

    // Returns whether `item` is where it was at the last call. `last` stores that place.
    static bool settled(const QQuickItem *item, QPoint &last)
    {
        const QPoint before = std::exchange(last, centreOf(*item));
        return !last.isNull() && last == before;
    }

    // Waits until `grid` stops scrolling. Show resets its scroll position a moment after it lists another service.
    static bool scrollSettles(const QQuickItem *grid)
    {
        double last = -1e9;
        int still = 0;
        return QTest::qWaitFor([&] {
            const double now = grid->property("contentY").toDouble();
            still = std::exchange(last, now) == now ? still + 1 : 0;
            return still == 10;
        });
    }

    // Returns a point on the heading of `card` in the right rail.
    static QPoint heading(const QQuickItem *card) { return card->mapToScene(QPointF(card->width() / 3, 6)).toPoint(); }

    // Returns whether the menu closes and nothing stays marked or open, so the live keys work.
    static bool closed(QQuickWindow *window, const QString &menuName)
    {
        auto *menu = window->findChild<QObject *>(menuName);
        return QTest::qWaitFor([&] { return !menu->property("visible").toBool() && marks(window) == 0; })
               && !dialogOpen(window);
    }
    static bool closeMenu(QQuickWindow *window, const QString &menuName)
    {
        QTest::keyClick(window, Qt::Key_Escape);
        return closed(window, menuName);
    }

    // Opens the menu of `target` and clicks `outside`. Without the menu, that click would change what's live. Returns
    // whether the click only closed the menu.
    [[nodiscard]] bool clickOutsideOnlyCloses(QQuickWindow *window, QQuickItem *target, const QString &menuName,
                                              QQuickItem *outside)
    {
        const QVariantList before = onScreen();
        const QString problem = opens(window, target, menuName);
        if (!problem.isEmpty())
            qWarning("%s", qPrintable(problem));
        click(window, outside);
        return problem.isEmpty() && closed(window, menuName) && onScreen() == before;
    }

    // Returns the window from serviceOperatorWindow() with slide 2 of Song 1, a background and a prop live. The window
    // is tall enough to show all of the right rail.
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

        // The mark doesn't cover the text "Output Clear".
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

    // With no logo, the button says "No Logo". On a menu item, that would read as a different command, so the item
    // gives the reason in its tooltip instead.
    void theLivePreviewsLogoItemSaysWhatIsWrongInItsToolTip()
    {
        QQuickWindow *window = liveRailWindow();
        m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(QString());
        QTRY_COMPARE(item(window, "logoButton")->property("text").toString(), "No Logo");
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        const QObject *logo = menuEntry(window, "previewMenu", "previewLogo");
        QCOMPARE(logo->property("text").toString(), "Logo");
        QVERIFY2(logo->property("toolTip").toString().startsWith("Set a logo"), qPrintable(logo->property("toolTip").toString()));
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
        QVERIFY(scrollSettles(grid));
        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        QVERIFY(choose(window, "previewMenu", "previewShowLive"));
        QCOMPARE(m_services->openTitle(), "Sunday");
        QTRY_VERIFY(inView());
        QCOMPARE(onScreen(), before);

        m_live->clearAll();
        m_services->removeService(m_services->openId());
        QTRY_VERIFY(!grid->isVisible());
        QVERIFY(scrollSettles(grid));
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        QVERIFY(!menuEntry(window, "previewMenu", "previewShowLive")->property("enabled").toBool());
    }

    // A library song isn't in a service, so Show lists it alone, in another grid. Its disabled slides have tiles but
    // aren't counted, so the live slide's number isn't the number of its tile.
    void theLivePreviewShowsTheLiveSlideOfALibrarySong()
    {
        QStringList groups;
        for (int i = 1; i <= 30; ++i)
            groups << QStringLiteral("[Verse %1]\nLine %1").arg(i);
        QVERIFY(m_songs->createFromPaste("Long Song", groups.join("\n\n")));
        const QString song = m_songs->selectedId();
        QQuickWindow *window = serviceOperatorWindow();
        window->resize(1500, 600);
        m_songs->select(song);
        auto *session = window->findChild<SongEditor *>();
        QStringList first12;
        for (const QVariant &slide : m_songs->selectedSlides().first(12))
            first12 << slide.toMap().value("slideKey").toString();
        QVERIFY(session->selectSlidesOf(song, first12));
        session->setSlideEnabled(false);
        QVERIFY(session->flush());
        m_songs->select(song);
        m_songs->goLive(17);   // Verse 30
        m_services->select(0);
        QQuickItem *grid = item(window, "slideGrid");
        QTRY_VERIFY(!grid->isVisible() && grid->height() < 500);
        QVERIFY(scrollSettles(item(window, "serviceGrid")));

        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        QVERIFY(choose(window, "previewMenu", "previewShowLive"));
        QTRY_VERIFY(grid->isVisible());
        const auto liveTileInView = [&] {
            const QQuickItem *tile = findItem(grid, "slideTile29");
            return tile && tile->property("isCurrent").toBool()
                   && QRectF(0, 0, grid->width(), grid->height()).contains(tile->mapRectToItem(grid, tile->boundingRect()));
        };
        QTRY_VERIFY(liveTileInView());
        QCOMPARE(onScreen(), before);
    }

    void theLivePreviewChoosesWhatToWatch()
    {
        QQuickWindow *window = liveRailWindow();
        const QVariantList before = onScreen();
        QCOMPARE(opens(window, item(window, "livePreviewFrame"), "previewMenu"), QString());
        auto *watch = window->findChild<QObject *>("previewWatchMenu");
        QVERIFY(clickCentre(window, submenuItem(window->findChild<QObject *>("previewMenu"), watch)));
        QTRY_VERIFY(watch->property("opened").toBool());
        auto *layouts = m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout");
        QCOMPARE(menuTexts(watch).first(), "*Audience");
        const QString stage = layouts->options()[1].toMap().value("id").toString();
        QVERIFY(clickCentre(window, popupItem(watch, "previewWatch_" + stage)));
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
        // A right-click on one of the card's buttons also opens the card's menu.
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
        // No video plays offscreen, so the test itself shows the controls that a video has. That removes the binding.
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

    // A card's heading, its empty space and its + button open the same menu. The card's rows have their own menus.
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
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const auto addLayout = [&](const QString &name) {
            visualis::Template layout = visualis::builtInStageTemplate();
            layout.id = QUuid::createUuid();
            layout.name = name;
            return templates->save(layout).ok ? layout.id.toString(QUuid::WithoutBraces) : QString();
        };
        const QString band = addLayout("Band"), youth = addLayout("Youth");
        QQuickWindow *window = liveRailWindow();
        auto *layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        QQuickItem *card = item(window, "stageLayoutCard");
        QCOMPARE(opensAt(window, heading(card), "stageLayoutMenu"), QString());
        QCOMPARE(listed(window, "stageLayoutMenu"), (QStringList{"Edit Stage…", "-", u'*' + layout->name(), "Band", "Youth"}));
        QVERIFY(choose(window, "stageLayoutMenu", "stageLayout_" + band));
        QCOMPARE(layout->drawnId(), band);
        QCOMPARE(item(window, "railStageLayoutChoice")->property("currentText").toString(), "Band");

        // The layout and the choices change while the menu is open. Nothing in the menu changes or moves, and the item
        // still does what its label says. The next menu has the changes.
        QCOMPARE(opensAt(window, heading(card), "stageLayoutMenu"), QString());
        const QStringList read = listed(window, "stageLayoutMenu");
        QVERIFY(read.contains("*Band"));
        QVERIFY(!addLayout("Camp").isEmpty());
        layout->choose(QString());
        QTest::qWait(50);
        QCOMPARE(listed(window, "stageLayoutMenu"), read);
        QVERIFY(choose(window, "stageLayoutMenu", "stageLayout_" + youth));
        QCOMPARE(layout->drawnId(), youth);

        QCOMPARE(opensAt(window, heading(card), "stageLayoutMenu"), QString());
        QVERIFY(listed(window, "stageLayoutMenu").contains("Camp"));
        QVERIFY(choose(window, "stageLayoutMenu", "stageLayoutEdit"));
        QTRY_COMPARE(window->property("mode").toString(), "theme");
    }

    // The Background card grows when a cue clears the background, and that moves the cards under it. An open menu stays
    // where it is, so a click still lands on the layout that the operator aimed at.
    void anOpenMenuOfTheRailStaysWhenACueMovesItsCard()
    {
        QQuickWindow *window = liveRailWindow();
        QQuickItem *card = item(window, "stageLayoutCard");
        QCOMPARE(opensAt(window, heading(card), "stageLayoutMenu"), QString());
        const QQuickItem *edit = popupItem(window->findChild<QObject *>("stageLayoutMenu"), "stageLayoutEdit");
        const QPoint at = centreOf(*edit), cardAt = centreOf(*card);
        m_live->clearBackground();
        QTRY_VERIFY(centreOf(*card) != cardAt);
        QTest::qWait(50);   // nothing to wait for: show that it doesn't move
        QCOMPARE(centreOf(*edit), at);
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

    // The button opens a menu with the settings that the button uses, and the item opens those settings.
    void aClearButtonsMenuHasItsTransitions_data()
    {
        QTest::addColumn<QString>("button");
        QTest::addColumn<QString>("menuName");
        QTest::addColumn<QStringList>("items");
        QTest::addColumn<QString>("chosen");
        QTest::addColumn<QString>("popup");
        QTest::newRow("text") << "clearTextButton" << "clearTextMenu" << QStringList{"Text Transition…"}
                              << "clearMenuText" << "contentOperatorTransitionPopup";
        QTest::newRow("background") << "clearBackgroundButton" << "clearBackgroundMenu" << QStringList{"Background Transition…"}
                                    << "clearMenuBackground" << "backgroundOperatorTransitionPopup";
        QTest::newRow("all") << "clearAllButton" << "clearAllMenu" << QStringList{"Text Transition…", "Background Transition…"}
                             << "clearMenuBackground" << "backgroundOperatorTransitionPopup";
    }
    void aClearButtonsMenuHasItsTransitions()
    {
        QFETCH(QString, button);
        QFETCH(QString, menuName);
        QFETCH(QStringList, items);
        QFETCH(QString, chosen);
        QFETCH(QString, popup);
        QQuickWindow *window = liveRailWindow();
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "reflow")));   // the rail shows here too
        const QVariantList before = onScreen();
        QPoint placed;
        QTRY_VERIFY(settled(item(window, button), placed));
        QCOMPARE(opens(window, item(window, button), menuName), QString());
        QCOMPARE(listed(window, menuName), items);
        QVERIFY(choose(window, menuName, chosen));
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
            QVERIFY2(!dialogOpen(window) && marks(window) == 0 && onScreen() == before, name);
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

        // Clear All isn't empty space, and neither is the search field.
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, "toolbarClearAll")));
        QVERIFY(!window->findChild<QObject *>("toolbarMenu")->property("visible").toBool());
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*item(window, "globalSearchField")));
        QVERIFY(!window->findChild<QObject *>("toolbarMenu")->property("visible").toBool());
    }

    // Nothing on an output changes when one of these menus opens, or when Esc or a click outside closes it. The live
    // keys then work again.
    void closingAMenuOfTheRailOrTheToolbarChangesNothing_data()
    {
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("menuName");
        QTest::newRow("live preview") << "livePreviewFrame" << "previewMenu";
        QTest::newRow("Clear All") << "clearAllButton" << "clearAllMenu";
        QTest::newRow("Clear Text") << "clearTextButton" << "clearTextMenu";
        QTest::newRow("Clear Bg") << "clearBackgroundButton" << "clearBackgroundMenu";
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
    // the operator read. It then does what the label says, or nothing. Most of these buttons are toggles, so passing the
    // click on to the button would undo the cue.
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

        // These are the things a cue does while the menu is open. Each is what the item itself would do, or a new message.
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

        // The menu has the new state the next time it opens.
        QCOMPARE(opens(window, item(window, target), menuName), QString());
        if (entry == "previewBlack" || entry == "previewLogo")
            QVERIFY(menuEntry(window, menuName, entry)->property("chosen").toBool());
        else if (entry != "stageMessageStripClear")
            QVERIFY(listed(window, menuName) != read);
        QVERIFY(choose(window, menuName, entry));
        QVERIFY(onScreen() != byCue);
    }

    // While the menu is open, a playlist can move to its next file and a cue can change the background. An item that was
    // for one file then does nothing, because its button is now for another file (#574).
    void aBackgroundItemIsOnlyForItsOwnFile_data()
    {
        QTest::addColumn<QString>("entry");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("video");   // shows a video's controls over the still
        QTest::addColumn<bool>("cleared");
        QTest::newRow("stay") << "backgroundMenuPauseStill" << "Stay on this file" << false << false;
        QTest::newRow("pause") << "backgroundMenuPause" << "Pause" << true << false;
        QTest::newRow("show") << "backgroundMenuShow" << "Show" << false << true;
        QTest::newRow("fade in") << "backgroundMenuFade" << "Fade In" << false << true;
        QTest::newRow("show, from the preview") << "previewClearBackground" << "Show Background" << false << true;
    }
    void aBackgroundItemIsOnlyForItsOwnFile()
    {
        QFETCH(QString, entry);
        QFETCH(QString, text);
        QFETCH(bool, video);
        QFETCH(bool, cleared);
        const bool onPreview = entry.startsWith("preview");
        const QString menuName = onPreview ? "previewMenu" : "backgroundMenu";
        const QString cross = importImage("Cross"), dove = importImage("Dove");
        const QString loops = m_engine->singletonInstance<MediaPlaylists *>("Visualis.Ui", "MediaPlaylists")->add("Loops", {cross, dove});
        QVERIFY(m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary")->setStillMs({cross, dove}, 600'000));
        QQuickWindow *window = liveRailWindow();
        const auto show = [&](const QString &file) {
            QVERIFY(m_live->pickBackground(file, loops));
            if (cleared)
                m_live->clearBackground();
        };
        show(cross);
        if (video)
            QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));
        const auto stillIsUp = [&] { return item(window, "backgroundNextPause")->isVisible(); };
        QTRY_VERIFY(video || cleared || stillIsUp());
        QQuickItem *target = item(window, onPreview ? "livePreviewFrame" : "backgroundFade");
        QPoint placed;
        QTRY_VERIFY(settled(target, placed));
        QCOMPARE(opens(window, target, menuName), QString());
        QCOMPARE(menuEntry(window, menuName, entry)->property("text").toString(), text);

        show(dove);
        QTRY_VERIFY(video || cleared || stillIsUp());
        const QVariantList byPlaylist = onScreen();
        QVERIFY(choose(window, menuName, entry));
        QCOMPARE(onScreen(), byPlaylist);

        // The next menu is for the new file.
        QCOMPARE(opens(window, target, menuName), QString());
        QCOMPARE(menuEntry(window, menuName, entry)->property("text").toString(), text);
        QVERIFY(choose(window, menuName, entry));
        QCOMPARE(m_live->backgroundPaused(), !cleared);
        QVERIFY(!m_live->backgroundCleared());
    }

    // The panel and the typed text stay behind a result's menu (#641).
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
        QCOMPARE(listed(window, "searchResultMenu"), (QStringList{"Add to service", "Edit…", "-", "Show live"}));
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
                 (QStringList{"(Add to service (open a service first))", "Edit…", "-", "Show live"}));
        QVERIFY(choose(window, "searchResultMenu", "searchMenuEdit"));
        QTRY_COMPARE(window->property("mode").toString(), "edit");
        QCOMPARE(window->findChild<SongEditor *>()->songId(), grace);
        QVERIFY(!m_live->hasSlide());
    }
};

QTEST_MAIN(LiveMenusTest)
#include "tst_livemenus.moc"
