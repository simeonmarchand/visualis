#include "arrangementharness.h"

#include "live/airguard.h"
#include "otherprogram.h"

#include <QtQml/qqmlextensionplugin.h>

#include <functional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

using Edit = std::function<bool(ArrangementEditor &)>;

// Tests edits to a service item's Planning Center order in the Arrangements bar in Show (#596). The order stays on
// the item, with the blank steps that the song has no group for.
class PlanningCenterOrderTest : public ArrangementHarness
{
    Q_OBJECT

private:
    static QString groupId(const ArrangementEditor &editor, int group)
    {
        return editor.groups()[group].toMap().value("id").toString();
    }

    QStringList labelsOf(const QString &itemId) const
    {
        QStringList labels;
        m_services->itemArrangementInfo(m_services->openId(), itemId, nullptr, &labels);
        return labels;
    }

    // Opens the main window and the bar for the service's first item. The item's first slide is live.
    [[nodiscard]] bool openBar(QQuickWindow *&window, QQuickItem *&bar)
    {
        window = loadOperatorWindow();
        if (!window)
            return false;
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            return false;
        window->resize(1280, 800);
        m_services->select(0);
        QQuickItem *toggle = nullptr;
        return m_services->goLive(0, 0) && QTest::qWaitFor([&] {
            toggle = findItem(window->contentItem(), "gridArrangements0");
            bar = findItem(window->contentItem(), "serviceArrangementBar0");
            return toggle && toggle->isVisible() && bar && !bar->isVisible();
        }) && (click(window, toggle), QTest::qWaitFor([&] { return bar->isVisible() && findItem(bar, "sequenceStepChip_0"); }));
    }

    // Waits for the bar's question with this title, and sets `question` to its dialog.
    [[nodiscard]] static bool asked(QQuickItem *bar, const QString &title, QObject *&question)
    {
        return QTest::qWaitFor([&] {
            question = bar->findChild<QObject *>("arrangementOrderDialog");
            return question && question->property("opened").toBool() && question->property("title").toString() == title;
        });
    }

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void theBarListsTheBlankSteps()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1", "Rap", "Chorus", "Intro"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(editor.activeIsCustom());
        QCOMPARE(editor.activeArrangementName(), QStringLiteral("This service (Planning Center)"));
        QCOMPARE(sequenceLabels(editor), (QStringList{"Intro", "Verse 1", "Chorus", "Intro"}));
        QList<bool> blank;
        for (const QVariant &step : editor.sequence())
            blank << step.toMap().value("isBlank").toBool();
        QCOMPARE(blank, (QList<bool>{true, false, false, true}));

        // These ids match the ids in the live copy, so AirGuard can compare them.
        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(editor.sequence()[0].toMap().value("groupId").toString(), idOf(m_live->currentSlide()->groupId));
        QCOMPARE(editor.arrangements()[0].toMap().value("groupIds").toStringList().size(), 4);
    }

    void anEditKeepsTheOtherSteps_data()
    {
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<QStringList>("stored");
        QTest::addColumn<QStringList>("played");
        // Rap has lyrics and the song has no group for it, so it isn't a step. It stays in the list.
        QTest::newRow("add") << Edit([](ArrangementEditor &e) { return e.insertStep(groupId(e, 2), -1); })
                             << QStringList{"Intro", "Verse 1", "Rap", "Chorus", "Bridge"} << QStringList{"Intro", "Verse 1", "Chorus", "Bridge"};
        QTest::newRow("add in a slot") << Edit([](ArrangementEditor &e) { return e.insertStep(groupId(e, 2), 0); })
                                       << QStringList{"Bridge", "Intro", "Verse 1", "Rap", "Chorus"}
                                       << QStringList{"Bridge", "Intro", "Verse 1", "Chorus"};
        QTest::newRow("move") << Edit([](ArrangementEditor &e) { return e.moveStep(2, 1); })
                              << QStringList{"Intro", "Chorus", "Verse 1", "Rap"} << QStringList{"Intro", "Chorus", "Verse 1"};
        QTest::newRow("move the blank step") << Edit([](ArrangementEditor &e) { return e.moveStep(0, 2); })
                                             << QStringList{"Verse 1", "Rap", "Chorus", "Intro"} << QStringList{"Verse 1", "Chorus", "Intro"};
        QTest::newRow("remove") << Edit([](ArrangementEditor &e) { return e.removeStep(1); })
                                << QStringList{"Intro", "Rap", "Chorus"} << QStringList{"Intro", "Chorus"};
        QTest::newRow("remove the blank step") << Edit([](ArrangementEditor &e) { return e.removeStep(0); })
                                               << QStringList{"Verse 1", "Rap", "Chorus"} << QStringList{"Verse 1", "Chorus"};
    }

    void anEditKeepsTheOtherSteps()
    {
        QFETCH(Edit, edit);
        QFETCH(QStringList, stored);
        QFETCH(QStringList, played);
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1", "Rap", "Chorus"});
        const std::optional<Song> before = m_songs->loadSong(QUuid::fromString(songId));
        QVERIFY(before && before->arrangements.isEmpty());
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY2(edit(editor), qPrintable(editor.error()));
        QVERIFY(editor.activeIsCustom());
        QCOMPARE(sequenceLabels(editor), played);
        QCOMPARE(slideLabels(m_services->slidesFor(0)), played);
        QCOMPARE(labelsOf(itemId), stored);
        QCOMPARE(m_songs->loadSong(QUuid::fromString(songId)), before);   // the library song isn't touched

        // The order is in the library file, not only in the open service.
        QVERIFY(m_services->openService(m_services->openId()));
        QCOMPARE(labelsOf(itemId), stored);
        ArrangementEditor reopened;
        openEditor(reopened, songId, itemId);
        QCOMPARE(sequenceLabels(reopened), played);
    }

    void editsOutOfRangeDoNothing()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Chorus"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(!editor.moveStep(0, 2) && !editor.moveStep(-1, 0) && !editor.moveStep(1, 1));
        QVERIFY(!editor.removeStep(2) && !editor.removeStep(-1));
        QVERIFY(!editor.insertStep(idOf(QUuid::createUuid()), 0));
        QCOMPARE(labelsOf(itemId), (QStringList{"Intro", "Chorus"}));
    }

    // If two groups have the same label, the label can't identify the one that the operator added. A label with a
    // language finds no group. The order doesn't change, with or without blank steps, and the bar says what to do.
    void aGroupThatALabelCantFindIsRefused_data()
    {
        QTest::addColumn<QString>("label");
        QTest::addColumn<QStringList>("order");
        for (const char *label : {"Chorus", "Spanish - Chorus"}) {
            QTest::addRow("%s, blank step", label) << label << QStringList{"Intro", "Verse 1"};
            QTest::addRow("%s, no blank step", label) << label << QStringList{"Verse 1"};
        }
    }

    void aGroupThatALabelCantFindIsRefused()
    {
        QFETCH(QString, label);
        QFETCH(QStringList, order);
        const QString songId = createMultiGroupSong();
        Song song = m_songs->loadSong(QUuid::fromString(songId)).value();
        song.groups[2].label = label;   // it has a Chorus already
        QVERIFY(m_songs->saveSong(song, Library::Transaction::Lock::NowOrBusy).ok);
        const QString itemId = addWithOrder(songId, order);
        const std::optional<Song> before = m_songs->loadSong(song.id);
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(!editor.insertStep(idOf(song.groups[2].id), 1));
        QCOMPARE(editor.error(), u'"' + label + QStringLiteral("\" can't go into Planning Center's order. Use New to make an arrangement first."));
        QVERIFY(editor.activeIsCustom());
        QCOMPARE(labelsOf(itemId), order);
        QCOMPARE(m_songs->loadSong(song.id), before);

        QVERIFY(!editor.createArrangement(QStringLiteral("Sunday")).isEmpty());   // as the message says
        QVERIFY(editor.insertStep(idOf(song.groups[2].id), 1));
        QCOMPARE(editor.error(), QString());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Verse 1", label}));
    }

    // The bar hides Reset for such an order.
    void aPlanningCenterOrderCantBeReset()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Chorus"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(!editor.resetToMasterOrder());
        QVERIFY(!editor.error().isEmpty());
        QCOMPARE(labelsOf(itemId), (QStringList{"Intro", "Chorus"}));
    }

    // Visualis ignores an order that names none of the song's groups, so the song's default would play.
    void theLastStepWithWordsStays()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Chorus", "Ending"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(!editor.removeStep(1));
        QCOMPARE(editor.error(), QStringLiteral("The order needs at least one of the song's groups."));
        QCOMPARE(labelsOf(itemId), (QStringList{"Intro", "Chorus", "Ending"}));
        QVERIFY(editor.removeStep(0));
        QCOMPARE(editor.error(), QString());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Chorus", "Ending"}));
    }

    void onlyASongInTheOpenServiceTakesAnOrder()
    {
        const QString itemId = addWithOrder(createMultiGroupSong(), {"Intro", "Chorus"});
        const QString serviceId = m_services->openId();
        QVERIFY(!m_services->setItemOrder(idOf(QUuid::createUuid()), itemId, {"Chorus"}));
        QVERIFY(!m_services->setItemOrder(serviceId, idOf(QUuid::createUuid()), {"Chorus"}));
        QVERIFY(m_services->addHeader(serviceId, QStringLiteral("Welcome")));
        QString header;
        for (const QVariant &item : m_services->items()) {
            if (item.toMap().value("id").toString() != itemId)
                header = item.toMap().value("id").toString();
        }
        QVERIFY(!header.isEmpty() && !m_services->setItemOrder(serviceId, header, {"Chorus"}));
        QCOMPARE(labelsOf(itemId), (QStringList{"Intro", "Chorus"}));
        QVERIFY(m_services->setItemOrder(serviceId, itemId, {"Chorus"}));
        QCOMPARE(labelsOf(itemId), QStringList{"Chorus"});
    }

    void aBusyLibraryKeepsTheOrder()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Chorus"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        OtherProgram blocker(m_songs->library()->folder());
        QVERIFY(blocker.holdWriteLock());
        QVERIFY(!editor.insertStep(groupId(editor, 0), -1));
        QVERIFY(editor.error().contains(QStringLiteral("another program")));
        QCOMPARE(sequenceLabels(editor), (QStringList{"Intro", "Chorus"}));
        QVERIFY(blocker.releaseLock());
        QVERIFY(editor.insertStep(groupId(editor, 0), -1));
        QCOMPARE(sequenceLabels(editor), (QStringList{"Intro", "Chorus", "Verse 1"}));
    }

    void aNewArrangementLeavesTheBlankStepsOut()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Chorus", "Verse 1"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        const QStringList groups = editor.newArrangementGroupIds();
        QCOMPARE(groups, (QStringList{groupId(editor, 1), groupId(editor, 0)}));
        QVERIFY(!editor.createArrangement(QStringLiteral("Sunday")).isEmpty());
        QCOMPARE(sequenceLabels(editor), (QStringList{"Chorus", "Verse 1"}));
        QCOMPARE(editor.newArrangementGroupIds(), groups);
        QVERIFY(!editor.sequence()[0].toMap().value("isBlank").toBool());
    }

    // The live slide stays up at its new place, and Next goes to the step after it.
    void theLiveStepStaysThroughAnEdit_data()
    {
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<int>("live");
        QTest::addColumn<int>("now");
        QTest::addColumn<QString>("next");
        const Edit add = [](ArrangementEditor &e) { return e.insertStep(groupId(e, 2), 0); };
        const Edit swap = [](ArrangementEditor &e) { return e.moveStep(1, 2); };
        const Edit removeVerse = [](ArrangementEditor &e) { return e.removeStep(1); };
        const Edit removeIntro = [](ArrangementEditor &e) { return e.removeStep(0); };
        // Intro, Verse 1, Chorus, Intro, Bridge
        QTest::newRow("add before, blank step live") << add << 0 << 1 << "Line V1";
        QTest::newRow("add before, lyrics live") << add << 2 << 3 << "";
        QTest::newRow("add before, second blank step live") << add << 3 << 4 << "Line B1";
        QTest::newRow("move, blank step live") << swap << 0 << 0 << "Line C1";
        QTest::newRow("move, moved step live") << swap << 1 << 2 << "";
        QTest::newRow("move, second blank step live") << swap << 3 << 3 << "Line B1";
        QTest::newRow("remove another, blank step live") << removeVerse << 0 << 0 << "Line C1";
        QTest::newRow("remove another, second blank step live") << removeVerse << 3 << 2 << "Line B1";
        QTest::newRow("remove the first blank step, second live") << removeIntro << 3 << 2 << "Line B1";
    }

    void theLiveStepStaysThroughAnEdit()
    {
        QFETCH(Edit, edit);
        QFETCH(int, live);
        QFETCH(int, now);
        QFETCH(QString, next);
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1", "Chorus", "Intro", "Bridge"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(m_services->goLive(0, live));
        const QString onScreen = m_live->currentText();
        const QUuid group = m_live->currentSlide()->groupId;
        QVERIFY(edit(editor));
        QCOMPARE(m_live->currentText(), onScreen);
        QCOMPARE(m_live->currentSlide()->groupId, group);
        QCOMPARE(m_live->slideIndex(), now);
        QVERIFY(m_live->next());
        QCOMPARE(m_live->currentText(), next);
    }

    // Visualis asks only before an edit that takes the live step itself out of the order (#595, #596).
    void onlyTakingTheLiveStepOutAsks_data()
    {
        using After = std::function<QStringList(const ArrangementEditor &)>;
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<After>("after");   // as the bar passes it to AirGuard
        QTest::addColumn<int>("live");
        QTest::addColumn<bool>("goes");
        const auto rows = [](const char *name, const Edit &edit, const After &after, const QList<bool> &goes) {
            for (const auto &[live, slide] : {std::pair(0, "blank step"), std::pair(1, "verse"), std::pair(2, "chorus")})
                QTest::addRow("%s, %s live", name, slide) << edit << after << live << goes[live];
        };
        rows("add", [](ArrangementEditor &e) { return e.insertStep(groupId(e, 2), -1); },
             [](const ArrangementEditor &e) { return e.arrangements()[0].toMap().value("groupIds").toStringList() << groupId(e, 2); },
             {false, false, false});
        rows("new", [](ArrangementEditor &e) { return !e.createArrangement("Sunday").isEmpty(); },
             [](const ArrangementEditor &e) { return e.newArrangementGroupIds(); }, {true, false, false});
        for (const int step : {0, 1}) {
            rows(step == 0 ? "remove the blank step" : "remove the verse", [step](ArrangementEditor &e) { return e.removeStep(step); },
                 [step](const ArrangementEditor &e) { return e.groupIdsAfterRemove(step); }, {step == 0, step == 1, false});
        }
    }

    void onlyTakingTheLiveStepOutAsks()
    {
        QFETCH(Edit, edit);
        QFETCH(std::function<QStringList(const ArrangementEditor &)>, after);
        QFETCH(int, live);
        QFETCH(bool, goes);
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1", "Chorus"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(m_services->goLive(0, live));
        const QString onScreen = m_live->currentText();
        QCOMPARE(onScreen, (QStringList{"", "Line V1", "Line C1"})[live]);
        const AirGuard guard(m_live);
        QCOMPARE(guard.onAir().changingItemOrder(itemId, after(editor)), goes);
        QVERIFY(edit(editor));
        QCOMPARE(m_live->currentText() != onScreen, goes);
    }

    // The bar refuses to remove the step, so it doesn't ask.
    void theLastStepWithWordsDoesntAsk()
    {
        const QString songId = createMultiGroupSong();
        const QString itemId = addWithOrder(songId, {"Intro", "Chorus"});
        ArrangementEditor editor;
        openEditor(editor, songId, itemId);
        QVERIFY(m_services->goLive(0, 1));
        const AirGuard guard(m_live);
        QVERIFY(!guard.onAir().changingItemOrder(itemId, editor.groupIdsAfterRemove(1)));
        QCOMPARE(editor.groupIdsAfterRemove(5).size(), 2);
    }

    // Uses each of the bar's controls once. The tests above have the cases.
    void theBarKeepsTheBlankStepsAndAsksOnlyForTheLiveOne()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Blank Intro Song"));
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1", "Chorus"});
        QQuickWindow *window = nullptr;
        QQuickItem *bar = nullptr;
        QVERIFY(openBar(window, bar));
        QCOMPARE(findItem(bar, "sequenceStepChip_0")->property("isBlank").toBool(), true);
        snapshot(window, "arrangement-blank-step");

        // The blank step is live. It stays in the order when steps are added or moved, so Visualis doesn't ask.
        const auto orderIs = [&](const QStringList &order) {
            return QTest::qWaitFor([&] { return labelsOf(itemId) == order && findItem(bar, "sequenceStepChip_" + QString::number(order.size() - 1)); })
                   && m_live->currentText().isEmpty();
        };
        click(window, findItem(bar, "masterGroupChip_2"));
        QVERIFY(orderIs({"Intro", "Verse 1", "Chorus", "Bridge"}));
        QQuickItem *chorus = findItem(bar, "sequenceStepChip_2");
        QVERIFY(dragChip(window, bar, chorus, QPointF(10, chorus->height() / 2), findItem(bar, "sequenceStepChip_1"), "Chorus", 1));
        QVERIFY(orderIs({"Intro", "Chorus", "Verse 1", "Bridge"}));
        QVERIFY(!bar->findChild<QObject *>("arrangementOrderDialog")->property("visible").toBool());

        // A new arrangement leaves out the blank steps, and the bar says so.
        QVERIFY(!findItem(bar, "blankStepsNote")->isVisible());
        QMetaObject::invokeMethod(bar, "beginCreate");
        QTRY_VERIFY(findItem(bar, "blankStepsNote")->isVisible());
        QCOMPARE(findItem(bar, "blankStepsNote")->property("text").toString(), QStringLiteral("Blank steps (Intro) aren't copied."));
        snapshot(window, "arrangement-blank-step-new");
        findItem(bar, "arrangementNameInput")->setProperty("text", QStringLiteral("Sunday"));
        QTest::keyClick(window, Qt::Key_Return);
        QObject *question = nullptr;
        QVERIFY(asked(bar, QStringLiteral("Create the arrangement \"Sunday\"?"), question));
        QTest::keyClick(window, Qt::Key_Return);   // Cancel is the default
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(orderIs({"Intro", "Chorus", "Verse 1", "Bridge"}));

        click(window, findItem(bar, "removeStepButton_0"));
        QVERIFY(asked(bar, QStringLiteral("Remove \"Intro\" from the order?"), question));
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("The live slide has no lyrics, and the new order leaves it out. Another slide will take its place on the "
                                "screen. This can't be undone."));
        snapshot(window, "arrangement-blank-step-question");
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QTRY_COMPARE(labelsOf(itemId), (QStringList{"Chorus", "Verse 1", "Bridge"}));
        QCOMPARE(m_live->currentText(), QStringLiteral("Line C1"));
    }

    // The bar says why it refused a group. The whole text fits in the narrowest window.
    void theBarSaysWhyAGroupIsRefused()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Two Languages"));
        Song song = m_songs->loadSong(QUuid::fromString(songId)).value();
        song.groups[2].label = "Spanish - Chorus";
        QVERIFY(m_songs->saveSong(song, Library::Transaction::Lock::NowOrBusy).ok);
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1"});
        QQuickWindow *window = nullptr;
        QQuickItem *bar = nullptr;
        QVERIFY(openBar(window, bar));
        window->resize(window->minimumSize());
        QTRY_COMPARE(window->contentItem()->width(), window->minimumWidth());
        click(window, findItem(bar, "masterGroupChip_2"));
        QQuickItem *error = findItem(bar, "arrangementErrorText");
        QTRY_VERIFY(error->isVisible());
        QVERIFY(error->property("text").toString().startsWith("\"Spanish - Chorus\" can't go into"));
        QTRY_VERIFY(error->height() > 0 && error->property("contentHeight").toReal() <= error->height());
        QVERIFY(error->property("contentWidth").toReal() <= error->width());
        QVERIFY(error->mapToItem(bar, QPointF(error->width(), error->height())).x() <= bar->width());
        QVERIFY(error->mapToItem(bar, QPointF(0, error->height())).y() <= bar->height());
        snapshot(window, "arrangement-refused-group");
        QCOMPARE(labelsOf(itemId), (QStringList{"Intro", "Verse 1"}));
    }

    // An arrangement with no steps leaves the old slide up. The next edit takes the slide off (#595).
    void theBarAsksBeforeTheEditThatFollowsAnEmptyOrder()
    {
        const QString songId = createMultiGroupSong(QStringLiteral("Blank Intro Song"));
        Song song = m_songs->loadSong(QUuid::fromString(songId)).value();
        song.arrangements = {Arrangement{QUuid::createUuid(), "Full", {song.groups[0].id}, {}}, Arrangement{QUuid::createUuid(), "Empty", {}, {}}};
        QVERIFY(m_songs->saveSong(song, Library::Transaction::Lock::NowOrBusy).ok);
        const QString itemId = addWithOrder(songId, {"Intro", "Verse 1"});
        QQuickWindow *window = nullptr;
        QQuickItem *bar = nullptr;
        QVERIFY(openBar(window, bar));
        QVERIFY(m_services->setItemArrangement(m_services->openId(), itemId, idOf(song.arrangements[1].id)));
        QTRY_VERIFY(!findItem(bar, "sequenceStepChip_0"));
        QVERIFY(m_live->currentText().isEmpty());

        QObject *question = nullptr;
        click(window, findItem(bar, "masterGroupChip_1"));
        QVERIFY(asked(bar, QStringLiteral("Add \"Chorus\" to the order?"), question));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!question->property("visible").toBool());
        click(window, findItem(bar, "resetArrangementButton"));
        QVERIFY(asked(bar, QStringLiteral("Reset the order to all groups?"), question));
        QVERIFY(m_live->currentText().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QTRY_COMPARE(m_live->currentText(), QStringLiteral("Line V1"));
    }
};

QTEST_MAIN(PlanningCenterOrderTest)
#include "tst_planningcenterorder.moc"
