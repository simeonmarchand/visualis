#include "fakemidibackend.h"
#include "fakeplanningcenter.h"
#include "menuhelpers.h"
#include "operatorharness.h"
#include "testbuild.h"
#include "testpco.h"
#include "input/inputmappings.h"
#include "library/grouplibrary.h"
#include "library/librarybackup.h"
#include "live/slidelabels.h"
#include "midi/midicuelog.h"
#include "midi/midiinputs.h"
#include "output/outputcontroller.h"
#include "pco/planimporter.h"
#include "ui/textfieldclicks.h"

#include <QSettings>
#include <QClipboard>
#include <QNetworkAccessManager>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the right-click menus in Settings and in the dialogs with lists (#573). tst_menutarget tests the behavior that
// every right-click menu shares, and tst_textmenu tests the menu of a text field.
class SettingsMenusTest : public OperatorHarness
{
    Q_OBJECT

private:
    template<typename T>
    T *single(const char *name) const { return m_engine->singletonInstance<T *>("Visualis.Ui", name); }

    // Opens Settings at `tab`.
    QQuickWindow *settingsAt(const QString &tab)
    {
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, tab));
        if (!QTest::qWaitForWindowActive(settings))
            qFatal("Settings didn't open");
        settings->grabWindow();   // places the rows
        return settings;
    }
    static QPoint below(const QQuickItem *list)
    {
        return list->mapToScene(QPointF(list->width() / 2, list->height() - 6)).toPoint();
    }
    static QStringList listed(const QQuickWindow *window) { return menuTexts(openMenu(window)); }

    // Returns the position of the open menu's corner in the window. The corner is one pixel away from the click, so the
    // pointer isn't on the menu.
    static QPoint cornerOf(QQuickWindow *window)
    {
        const auto *list = openMenu(window)->property("contentItem").value<QQuickItem *>();
        return list->parentItem()->mapToScene(QPointF()).toPoint();
    }

    bool pick(QQuickWindow *window, const QString &entry) { return chooseFromMenu(window, openMenu(window), entry); }

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void aGroup()
    {
        QQuickWindow *settings = settingsAt("Groups");
        auto *groups = single<GroupLibrary>("GroupLibrary");
        const int count = groups->rowCount();
        QQuickItem *name = item(settings, "groupPresetName1");
        const QPoint at = centreOf(*item(settings, "groupPresetRemove1"));
        const auto state = [&] { return QVariantList{groups->rowCount(), name->property("text")}; };
        QCOMPARE(rightClickOpens(settings, at, settings, "groupPresetMenu", state), QString());
        QCOMPARE(listed(settings), QStringList({"Rename", "Color…", "-", "Remove"}));
        snapshot(settings, "group");
        QVERIFY(pick(settings, "renameGroupPreset"));
        QVERIFY(name->hasActiveFocus());

        // A name that is still being typed is saved on the row that is removed, and isn't reported later.
        QTest::keyClick(settings, Qt::Key_X);
        QCOMPARE(rightClickOpens(settings, at, settings, "groupPresetMenu", state), QString());
        QVERIFY(pick(settings, "removeGroupPreset"));
        QCOMPARE(groups->rowCount(), count - 1);
        QCOMPARE(groups->property("report").toString(), QString());

        QVERIFY(clickCentre(settings, item(settings, "groupPresetRemove0"), Qt::RightButton));
        QVERIFY(pick(settings, "colorGroupPreset"));
        QTRY_VERIFY(settings->findChild<QObject *>("groupColorDialog")->property("visible").toBool());
    }

    void belowTheGroups()
    {
        QQuickWindow *settings = settingsAt("Groups");
        auto *groups = single<GroupLibrary>("GroupLibrary");
        while (groups->rowCount() > 2)
            groups->remove(0);
        settings->grabWindow();
        const QPoint at = below(item(settings, "groupListView"));
        QCOMPARE(rightClickOpens(settings, at, settings, "groupSpaceMenu", [&] { return QVariantList{groups->rowCount()}; }),
                 QString());
        QCOMPARE(listed(settings), QStringList({"Add Group"}));
        snapshot(settings, "below-the-groups");
        QVERIFY(pick(settings, "addGroupPresetItem"));
        QCOMPARE(groups->rowCount(), 3);
    }

    void aSlideLabel()
    {
        QQuickWindow *settings = settingsAt("Labels");
        auto *labels = single<SlideLabels>("SlideLabels");
        const int count = labels->rowCount();
        const auto state = [&] { return QVariantList{labels->rowCount()}; };
        const auto nameOf = [&](int row) { return item(settings, QStringLiteral("slideLabelName%1").arg(row))->property("text").toString(); };
        const auto open = [&](int row) {
            return rightClickOpens(settings, centreOf(*item(settings, QStringLiteral("slideLabelRemove%1").arg(row))), settings,
                                   "slideLabelMenu", state);
        };
        const QString first = nameOf(0), second = nameOf(1);
        QCOMPARE(open(0), QString());
        QVERIFY(listed(settings).contains("(Move Up)"));
        QVERIFY(pick(settings, "moveSlideLabelDown"));
        QTRY_COMPARE(nameOf(0), second);
        QCOMPARE(open(1), QString());
        QVERIFY(pick(settings, "moveSlideLabelUp"));
        QTRY_COMPARE(nameOf(0), first);
        QVERIFY(labels->setColor(labels->index(0).data(SlideLabels::IdRole).toString(), "#112233"));
        QCOMPARE(open(0), QString());
        QVERIFY(pick(settings, "clearSlideLabelColor"));
        QCOMPARE(open(0), QString());
        QCOMPARE(listed(settings), QStringList({"Rename", "Color…", "(Remove Color)", "-", "(Move Up)", "Move Down", "-", "Delete"}));
        snapshot(settings, "slide-label");
        QVERIFY(pick(settings, "deleteSlideLabel"));
        QCOMPARE(labels->rowCount(), count - 1);
        QCOMPARE(nameOf(0), second);

        while (labels->rowCount() > 1)
            labels->remove(labels->index(0).data(SlideLabels::IdRole).toString());
        settings->grabWindow();
        QCOMPARE(rightClickOpens(settings, below(item(settings, "slideLabelListView")), settings, "slideLabelSpaceMenu", state), QString());
        QVERIFY(pick(settings, "addSlideLabelItem"));
        QCOMPARE(labels->rowCount(), 2);
    }

    // A menu acts on the group or label it was opened for, even if the list has since destroyed the row's item.
    void aRowThatTheListDropped_data()
    {
        QTest::addColumn<QString>("list");
        QTest::addColumn<QString>("row");
        QTest::addColumn<QString>("menu");
        QTest::addColumn<QString>("rename");
        QTest::addColumn<QString>("color");
        QTest::addColumn<QString>("dialog");
        QTest::newRow("Groups") << "groupListView" << "groupPreset" << "groupPresetMenu" << "renameGroupPreset"
                                << "colorGroupPreset" << "groupColorDialog";
        QTest::newRow("Labels") << "slideLabelListView" << "slideLabel" << "slideLabelMenu" << "renameSlideLabel"
                                << "colorSlideLabel" << "slideLabelColorDialog";
    }
    void aRowThatTheListDropped()
    {
        QFETCH(const QString, row);
        QFETCH(const QString, menu);
        QQuickWindow *settings = settingsAt(QTest::currentDataTag());
        const auto add = [&] {
            return menu == "groupPresetMenu" ? single<GroupLibrary>("GroupLibrary")->add() >= 0 : single<SlideLabels>("SlideLabels")->add();
        };
        for (int i = 0; i < 60; ++i)
            QVERIFY(add());
        QFETCH(const QString, list);
        QQuickItem *rows = item(settings, list);
        const auto openThenDrop = [&] {
            QMetaObject::invokeMethod(rows, "positionViewAtBeginning");
            settings->grabWindow();
            const QString wrong = rightClickOpens(settings, centreOf(*item(settings, row + "Remove1")), settings, menu);
            QMetaObject::invokeMethod(rows, "positionViewAtEnd");
            settings->grabWindow();
            if (!wrong.isEmpty())
                return wrong;
            return QTest::qWaitFor([&] { return !findItem(rows, row + "Remove1"); }) ? QString() : QStringLiteral("the row is still there");
        };
        QCOMPARE(openThenDrop(), QString());
        QFETCH(const QString, rename);
        QVERIFY(pick(settings, rename));
        const QQuickItem *name = findItem(rows, row + "Name1");
        QVERIFY(name && name->hasActiveFocus());

        QCOMPARE(openThenDrop(), QString());
        QFETCH(const QString, color);
        QVERIFY(pick(settings, color));
        QFETCH(const QString, dialog);
        QTRY_VERIFY(settings->findChild<QObject *>(dialog)->property("visible").toBool());
    }

    void aMapping()
    {
        QQuickWindow *settings = settingsAt("Mappings");
        auto *mappings = single<InputMappings>("InputMappings");
        while (mappings->rowCount() > 1)
            QVERIFY(mappings->removeRow(1));
        settings->grabWindow();
        const auto state = [&] { return QVariantList{mappings->rowCount(), mappings->learningRow()}; };
        const QPoint space = below(item(settings, "mappingListView"));
        QCOMPARE(rightClickOpens(settings, space, settings, "mappingSpaceMenu", state), QString());
        QCOMPARE(listed(settings), QStringList({"Add Key", "Add MIDI"}));
        QVERIFY(pick(settings, "addMidiMappingItem"));
        QCOMPARE(mappings->rowCount(), 2);
        settings->grabWindow();

        // A combo box has the row's menu.
        QCOMPARE(rightClickOpens(settings, centreOf(*item(settings, "mappingCommand0")), settings, "mappingMenu", state), QString());
        QCOMPARE(listed(settings), QStringList({"Remove"}));
        QTest::keyClick(settings, Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(settings));
        const QPoint midi = centreOf(*item(settings, "mappingSource1"));
        QCOMPARE(rightClickOpens(settings, midi, settings, "mappingMenu", state), QString());
        QCOMPARE(listed(settings), QStringList({"Learn", "-", "Remove"}));
        QCOMPARE(cornerOf(settings), midi + QPoint(1, 1));
        snapshot(settings, "mapping");
        QVERIFY(pick(settings, "learnMappingItem"));
        QCOMPARE(mappings->learningRow(), 1);
        QCOMPARE(rightClickOpens(settings, midi, settings, "mappingMenu", state), QString());
        QCOMPARE(listed(settings).first(), QString("Stop Learning"));
        QVERIFY(pick(settings, "learnMappingItem"));
        QCOMPARE(mappings->learningRow(), -1);

        // Over the number, the menu is about the number's text.
        const QPoint number = centreOf(*findItem(item(settings, "mappingNumber1"), "valueInput"));
        QTest::mouseClick(settings, Qt::RightButton, {}, number);
        QTRY_VERIFY(openMenu(settings));
        QCOMPARE(openMenu(settings)->objectName(), QString("textMenu"));
        QTest::keyClick(settings, Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(settings));

        QCOMPARE(rightClickOpens(settings, midi, settings, "mappingMenu", state), QString());
        QVERIFY(pick(settings, "removeMappingItem"));
        QCOMPARE(mappings->rowCount(), 1);
    }

    void theMappingProfile()
    {
        QQuickWindow *settings = settingsAt("Mappings");
        auto *mappings = single<InputMappings>("InputMappings");
        const auto state = [&] { return QVariantList{mappings->property("profileNames"), mappings->property("activeIndex")}; };
        const auto open = [&] {
            return rightClickOpens(settings, centreOf(*item(settings, "mappingProfileChoice")), settings, "mappingProfileMenu", state);
        };
        QCOMPARE(open(), QString());
        QCOMPARE(listed(settings), QStringList({"New Profile", "Duplicate", "Rename…", "-", "(Delete…)"}));
        QVERIFY(pick(settings, "duplicateMappingProfileItem"));
        QCOMPARE(mappings->property("profileNames").toStringList().size(), 2);
        QCOMPARE(open(), QString());
        QVERIFY(pick(settings, "deleteMappingProfileItem"));
        QTRY_VERIFY(settings->findChild<QObject *>("deleteProfileDialog")->property("opened").toBool());
        QCOMPARE(mappings->property("profileNames").toStringList().size(), 2);
    }

    void anOutput()
    {
        QQuickWindow *settings = settingsAt("Displays");
        auto *outputs = single<OutputController>("OutputController");
        const auto state = [&] { return QVariantList{outputs->turnedOff()}; };
        const QPoint at = centreOf(*item(settings, "stageInWindowButton"));
        QCOMPARE(rightClickOpens(settings, at, settings, "outputMenu", state), QString());
        QCOMPARE(listed(settings), QStringList({"Show in a Window", "-", "Turn Off"}));
        snapshot(settings, "output");
        // The item says what it does now, even if the output was turned off after the menu opened.
        outputs->toggle("stage");
        QCOMPARE(listed(settings).last(), QString("Turn On"));
        outputs->toggle("stage");
        QCOMPARE(listed(settings).last(), QString("Turn Off"));
        QVERIFY(pick(settings, "toggleOutputItem"));
        QVERIFY(outputs->turnedOff().contains("stage"));
        settings->grabWindow();
        QCOMPARE(rightClickOpens(settings, centreOf(*item(settings, "stageInWindowButton")), settings, "outputMenu", state), QString());
        QCOMPARE(listed(settings).last(), QString("Turn On"));
        QSignalSpy shown(settings, SIGNAL(outputWindowRequested(QString)));
        QVERIFY(pick(settings, "outputInWindowItem"));
        QCOMPARE(shown.size(), 1);
        QCOMPARE(shown[0][0].toString(), QString("stage"));
        outputs->toggle("stage");
    }

    void aMidiInputAndACue()
    {
        MidiInputs::setQmlBackendFactory([] {
            return std::make_unique<FakeMidiBackend>(QList<MidiInputInfo>{{"virtual", "Visualis", true}, {"source:USB", "USB", false}});
        });
        const auto restore = qScopeGuard([] { MidiInputs::setQmlBackendFactory(nullptr); });
        auto *midi = single<MidiInputs>("MidiInputs");
        midi->start();
        QQuickWindow *settings = settingsAt("MIDI");
        const auto chosen = [&] { return QVariantList{midi->inputs().at(1).chosen}; };
        const auto openInput = [&] {
            return rightClickOpens(settings, centreOf(*item(settings, "midiInput:source:USB")), settings, "midiInputMenu", chosen);
        };
        QCOMPARE(openInput(), QString());
        QCOMPARE(listed(settings), QStringList({"Use"}));
        snapshot(settings, "midi-input");
        QVERIFY(pick(settings, "toggleMidiInputItem"));
        QVERIFY(midi->inputs().at(1).chosen);
        QCOMPARE(openInput(), QString());
        QCOMPARE(listed(settings), QStringList({"Don't Use"}));
        QVERIFY(pick(settings, "toggleMidiInputItem"));
        QVERIFY(!midi->inputs().at(1).chosen);

        auto *log = single<MidiCueLog>("MidiCueLog");
        MidiMessage note;
        note.input = "virtual";
        log->add(note, MidiCueLog::Outcome::Ran, "Next Slide");
        log->add(note, MidiCueLog::Outcome::Ran, "Clear Text");
        settings->grabWindow();
        const QString line = log->rowText(0);
        const auto openCue = [&] {
            return rightClickOpens(settings, centreOf(*item(settings, "midiCueLogEntry0")), settings, "midiCueMenu");
        };
        QCOMPARE(openCue(), QString());
        QCOMPARE(marks(item(settings, "midiCueLogEntry0")).size(), 1);
        log->add(note, MidiCueLog::Outcome::Ran, "Previous Slide");   // moves the row down
        settings->grabWindow();
        QCOMPARE(marks(item(settings, "midiCueLogEntry0")), QStringList());
        QCOMPARE(marks(item(settings, "midiCueLogEntry1")).size(), 1);
        QVERIFY(pick(settings, "copyMenuCopy"));
        QCOMPARE(QGuiApplication::clipboard()->text(), line);
        settings->grabWindow();
        QCOMPARE(openCue(), QString());
        QCOMPARE(listed(settings), QStringList({"Copy", "Copy All"}));
        snapshot(settings, "cue");
        QVERIFY(pick(settings, "copyMenuCopyAll"));
        QCOMPARE(QGuiApplication::clipboard()->text(), log->allText());
    }

    // Restore… opens the same question as the button.
    void aBackup()
    {
        QTemporaryDir folder;
        QQuickWindow *settings = settingsAt("Backup");
        auto *backup = single<LibraryBackup>("LibraryBackup");
        const auto forget = qScopeGuard([] { QSettings().remove("backup"); });
        const auto state = [&] { return QVariantList{backup->property("folder"), backup->property("backups")}; };
        const auto openFolder = [&] {
            return rightClickOpens(settings, centreOf(*item(settings, "backupFolder")), settings, "backupFolderMenu", state);
        };
        QCOMPARE(openFolder(), QString());
        QCOMPARE(listed(settings), QStringList({"Choose…", "(Back Up Now)"}));
        QTest::keyClick(settings, Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(settings));
        QVERIFY(backup->setFolder(QUrl::fromLocalFile(folder.path())));
        QTRY_VERIFY(backup->canBackUp());
        QCOMPARE(openFolder(), QString());
        QCOMPARE(listed(settings), QStringList({"Change…", "Back Up Now"}));
        snapshot(settings, "backup-folder");
        QVERIFY(pick(settings, "backUpNowItem"));
        QTRY_VERIFY(!backup->running());
        QTRY_COMPARE(backup->property("backups").toList().size(), 1);
        QQuickItem *pane = item(settings, "backupPane")->property("contentItem").value<QQuickItem *>();
        pane->setProperty("contentY", pane->property("contentHeight").toReal() - pane->height());
        settings->grabWindow();
        QCOMPARE(rightClickOpens(settings, centreOf(*item(settings, "backup0")), settings, "backupMenu", state), QString());
        QCOMPARE(listed(settings), QStringList({"Restore…"}));
        snapshot(settings, "backup");
        QVERIFY(pick(settings, "restoreBackupItem"));
        QTRY_VERIFY(settings->findChild<QObject *>("restoreConfirm")->property("opened").toBool());
    }

    // The right-click doesn't select the plan, and the menu is for the plan under the pointer.
    void aPlanInThePicker()
    {
        using namespace visualis::testing;
        FakePlanningCenter server;
        serveFixtures(server);
        QNetworkAccessManager network;
        auto *importer = single<PlanImporter>("PlanImporter");
        importer->setSongLibrary(m_songs);
        importer->setClient(fakeClient(network, server.url()));
        const auto dropClient = qScopeGuard([importer] { importer->setClient(nullptr); });
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QObject *dialog = window->findChild<QObject *>("servicePlanPicker");
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_COMPARE(importer->plans().size(), 2);
        QVERIFY(idle(*importer));
        window->grabWindow();
        QQuickItem *plans = item(window, "plans");
        QCOMPARE(rightClickOpens(window, centreOf(*placedItem(plans, 1)), window, "planMenu",
                                 [&] { return QVariantList{plans->property("currentIndex")}; }), QString());
        QCOMPARE(listed(window), QStringList({"Import", "Open in Planning Center"}));
        QCOMPARE(cornerOf(window), centreOf(*placedItem(plans, 1)) + QPoint(1, 1));
        const QString second = importer->plans()[1].toMap()["id"].toString();
        QCOMPARE(window->findChild<QObject *>("planMenu")->property("plan").toMap()["id"].toString(), second);
        QVERIFY(pick(window, "importPlanItem"));
        QVERIFY(importer->busy());
        QVERIFY(idle(*importer));
    }

    void theImportReport()
    {
        QQuickWindow *window = loadOperatorWindow();
        auto *dialog = window->findChild<QObject *>("libraryReportDialog");
        QVERIFY(dialog->setProperty("report", "Two songs were skipped."));
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        const auto *text = dialog->findChild<QQuickItem *>("libraryReportText");
        QCOMPARE(rightClickOpens(window, text->mapToScene(QPointF(30, 15)).toPoint(), dialog, "importReportMenu"), QString());
        QCOMPARE(listed(window), QStringList({"(Copy)", "Select All", "Copy Report"}));
        QVERIFY(pick(window, "copyReportItem"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("Two songs were skipped."));
    }

    // This tests Copy on a banner and on a page's report line.
    void aBannerAndAReportLine()
    {
        QVERIFY(!m_songs->createFromPaste("", ""));
        QQuickWindow *window = loadOperatorWindow();
        QQuickItem *line = item(window, "libraryReport");
        QTRY_VERIFY(line->isVisible());
        QTest::mouseClick(window, Qt::RightButton, {}, line->mapToScene(QPointF(10, line->height() / 2)).toPoint());
        QCOMPARE(listed(window), QStringList({"Copy"}));
        snapshot(window, "report-line");
        QVERIFY(pick(window, "copyMenuCopy"));
        QCOMPARE(QGuiApplication::clipboard()->text(), line->property("text").toString());
    }

    // An open menu stops the output keys. A menu left open in Settings closes when the operator returns to the operator
    // window, and the keys work again. The windows share the text menu, so it must also work in the other window after
    // that.
    void theKeysWorkAgainAfterAMenuInSettings()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Groups"));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        settings->grabWindow();
        for (const char *place : {"groupPresetName0", "groupPresetRemove0"}) {
            settings->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(settings));
            QVERIFY(clickCentre(settings, item(settings, place), Qt::RightButton));
            QVERIFY(openMenu(settings) && dialogOpen(window));
            window->requestActivate();
            QTRY_VERIFY(!openMenu(settings));
            QVERIFY(!dialogOpen(window));
            const int slide = m_live->slideIndex();
            QTest::keyClick(window, slide == 0 ? Qt::Key_Right : Qt::Key_Left);
            QCOMPARE(m_live->slideIndex(), slide == 0 ? 1 : 0);
        }
        QVERIFY(clickCentre(window, item(window, "songSearch"), Qt::RightButton));
        QVERIFY(openMenu(window) && !openMenu(settings));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialogOpen(window));
    }

    void aCallout()
    {
        QQuickWindow *window = loadOperatorWindow();
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nVCallout { x: 300; y: 150; width: 400; height: 60; z: 1; text: 'The stage display is missing.'; singleLine: true\n"
                          "VButton { objectName: 'calloutButton'; text: 'Fix' } }", QUrl());
        const std::unique_ptr<QQuickItem> callout(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY2(callout, qPrintable(component.errorString()));
        callout->setParentItem(window->contentItem());
        window->grabWindow();
        QSignalSpy clicked(findItem(callout.get(), "calloutButton"), SIGNAL(clicked()));
        for (QQuickItem *at : {callout.get(), findItem(callout.get(), "calloutButton")}) {
            QGuiApplication::clipboard()->clear();
            QVERIFY(clickCentre(window, at, Qt::RightButton));
            QCOMPARE(listed(window), QStringList({"Copy"}));
            snapshot(window, "banner");
            QVERIFY(pick(window, "copyMenuCopy"));
            QCOMPARE(QGuiApplication::clipboard()->text(), QString("The stage display is missing."));
        }
        QCOMPARE(clicked.size(), 0);
    }

    // Every text field in the operator window and in Settings has a menu. This test doesn't show the dialogs' fields,
    // but they get the menu the same way, without a line of code of their own.
    void everyShownTextField()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Amazing grace\n\nHow sweet"));
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        int fields = 0;
        const auto check = [&](QQuickWindow *in, const QString &where) {
            QVERIFY(QTest::qWaitForWindowExposed(in));
            in->grabWindow();
            for (QQuickItem *editor : textEditors(in->contentItem())) {
                const QPointF middle(qMin(editor->width() / 2, 40.0), qMin(editor->height() / 2, 10.0));
                const QPointF at = editor->mapToScene(middle);
                // A field that is scrolled out of sight can't be clicked.
                if (!editor->isEnabled() || in->contentItem()->childAt(at.x(), at.y()) == nullptr
                    || TextFieldClicks::editorAt(in->contentItem(), at) != editor)
                    continue;
                const QString name = where + ": " + itemName(editor);
                QTest::mouseClick(in, Qt::RightButton, {}, at.toPoint());
                QObject *menu = openMenu(in);
                QVERIFY2(menu, qPrintable(name));
                QCOMPARE(menu->property("editor").value<QQuickItem *>(), editor);
                if (editor->objectName() == "songTitle" || editor->property("echoMode").toInt() != 0)
                    snapshot(in, "field-" + itemName(editor));
                QTest::keyClick(in, Qt::Key_Escape);
                QTRY_VERIFY(!openMenu(in));
                ++fields;
            }
        };
        for (const char *mode : {"show", "edit", "theme", "reflow"}) {
            window->setProperty("mode", mode);
            check(window, mode);
        }
        for (const char *tab : {"Planning Center", "Bibles", "Mappings", "Groups", "Labels", "General", "Backup"}) {
            QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, tab));
            check(settings, tab);
        }
        QVERIFY2(fields > 20, qPrintable(QString::number(fields)));
    }
};

QTEST_MAIN(SettingsMenusTest)
#include "tst_settingsmenus.moc"
