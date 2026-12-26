#include "operatorharness.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/outputmasks.h"
#include "output/performancestats.h"
#include "output/testpattern.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

// Tests what the operator sets up on the Displays tab of Settings: the livestream (#386), a test pattern
// (#426), a mask (#436) and the performance statistics (#425). Also tests the operator window's banners
// about them. Runs with the same three displays as tst_outputdisplays, which covers where the outputs go.
class DisplaysPaneTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { QCOMPARE(QGuiApplication::screens().size(), 3); }

    void init()
    {
        QSettings().remove("outputs");
        QVERIFY(initHarness());
    }

    void cleanup() { m_engine.reset(); }

    // On the Displays page (#386), the operator puts the livestream output on a display, sets how it
    // looks, and takes it off again with None. The toolbar's Livestream pill shows only while the
    // livestream output has a display.
    void theLivestreamIsSetUpOnTheDisplaysPage()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        auto *look = m_engine->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook");
        auto *livestream = window->findChild<QQuickWindow *>("livestreamOutput");
        QQuickItem *pill = item(window, "livestreamOutputToggle");
        QVERIFY(livestream && !livestream->isVisible());
        QVERIFY(!pill->isVisible());

        click(window, item(window, "outputDisplaySettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QQuickItem *pane = findItem(settings->contentItem(), "displaysPane");
        QTRY_VERIFY(pane->isVisible());
        QQuickItem *picker = findItem(pane, "livestreamDisplayChoice");
        QVERIFY(picker);
        QCOMPARE(picker->property("displayText").toString(), QStringLiteral("None"));

        choose(picker, "Fake C");
        QTRY_VERIFY(livestream->isVisible());
        QCOMPARE(livestream->screen()->name(), QStringLiteral("Fake C"));
        QVERIFY(outputs->chosen().contains("livestream"));
        QTRY_VERIFY(pill->isVisible());
        QVERIFY(picker->property("displayText").toString().startsWith("Fake C"));

        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "livestreamBackground"), "activated", Q_ARG(int, 1)));
        QVERIFY(look->keyed());
        auto *dialog = pane->findChild<QObject *>("livestreamKeyColorDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(findItem(pane, "livestreamKeyColor")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "livestreamKeyColor"), "clicked"));
        dialog->setProperty("selectedColor", QColor("#00b140"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(look->keyColor(), QStringLiteral("#00B140"));
        // When off, it shows the key color, not black. OutputPicture draws offColor, which tst_outputs
        // checks.
        QCOMPARE(findItem(livestream->contentItem(), "outputPicture")->property("offColor").value<QColor>(), QColor("#00B140"));

        QQuickItem *lyrics = findItem(pane, "livestreamLyrics");
        QVERIFY(lyrics->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(lyrics, "click"));   // it may be scrolled out of view
        QVERIFY(!look->showsLyrics());
        QVERIFY(!lyrics->property("checked").toBool());

        click(window, pill);
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"livestream"});

        choose(picker, "None");
        QTRY_VERIFY(!livestream->isVisible());
        QVERIFY(!outputs->chosen().contains("livestream"));
        QTRY_VERIFY(!pill->isVisible());
    }

    // The Test pattern row (#426) on the Displays page puts a pattern up on the chosen output. None
    // ends it. Nothing is live, so the page doesn't ask.
    void aTestPatternIsPutUpFromTheDisplaysPage()
    {
        QQuickWindow *settings = openDisplaysPage(serviceOperatorWindow());
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        QQuickItem *output = findItem(settings->contentItem(), "testPatternOutput");
        QVERIFY(kind && output);
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("None"));
        QCOMPARE(output->property("displayText").toString(), QStringLiteral("All outputs"));

        choose(output, "Stage");
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        choose(kind, "Color bars");
        QCOMPARE(testPattern()->kind(), TestPattern::ColorBars);
        QCOMPARE(testPattern()->coveredRoles(), QStringList{"stage"});
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("Color bars"));
        choose(output, "All outputs");   // moves the one that's up
        QCOMPARE(testPattern()->coveredRoles().size(), 3);
        choose(kind, "None");
        QCOMPARE(testPattern()->kind(), TestPattern::None);
    }

    // The operator sets up a mask (#436) under its output, while watching the screen.
    void aMaskIsSetUpOnTheDisplaysPage()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *masks = m_engine->singletonInstance<OutputMasks *>("Visualis.Ui", "OutputMasks");
        const auto mask = [masks](const char *role) { return masks->masks().value(role).toMap(); };
        QQuickWindow *settings = openDisplaysPage(window);
        QQuickItem *pane = findItem(settings->contentItem(), "displaysPane");
        QVERIFY(!findItem(pane, "livestreamMaskShape"));
        QVERIFY(findItem(pane, "stageMaskShape"));
        QQuickItem *shape = findItem(pane, "audienceMaskShape");
        QQuickItem *sizes = findItem(pane, "audienceMaskSizes");
        QVERIFY(shape && sizes);
        QCOMPARE(shape->property("currentIndex").toInt(), 0);
        QVERIFY(!sizes->isVisible());

        QVERIFY(QMetaObject::invokeMethod(shape, "activated", Q_ARG(int, 2)));
        QCOMPARE(mask("audience").value("shape").toInt(), int(OutputMasks::RoundedRectangle));
        QCOMPARE(shape->property("currentIndex").toInt(), 2);
        QTRY_VERIFY(sizes->isVisible());
        QVERIFY(findItem(window->findChild<QQuickWindow *>("audienceOutput")->contentItem(), "outputMask"));

        for (const auto &[name, key, size] : {std::tuple{"Left", "left", 0.5}, std::tuple{"Right", "right", 0.5},
                                              std::tuple{"Top", "top", 0.5}, std::tuple{"Bottom", "bottom", 0.5},
                                              std::tuple{"Corners", "corner", 10.5}}) {
            QQuickItem *field = findItem(pane, QStringLiteral("audienceMask") + name);
            QVERIFY2(field && field->isVisible(), name);
            QVERIFY(QMetaObject::invokeMethod(findItem(field, "incrementButton"), "clicked"));
            QCOMPARE(mask("audience").value(key).toDouble(), size);
            QCOMPARE(findItem(field, "valueInput")->property("text").toString(), QString::number(size, 'f', 1) + "%");
            const QString spoken = "Audience mask, " + QString(name).toLower();
            QCOMPARE(spokenName(findItem(field, "valueInput")), spoken);
            QCOMPARE(spokenName(findItem(field, "decrementButton")), spoken + ", decrease");
            QCOMPARE(spokenName(findItem(field, "incrementButton")), spoken + ", increase");
        }
        QCOMPARE(spokenName(findItem(pane, "audienceMaskReset")), QStringLiteral("Audience mask, reset"));
        QCOMPARE(spokenName(findItem(pane, "stageMaskReset")), QStringLiteral("Stage mask, reset"));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "audienceMaskReset"), "clicked"));
        QCOMPARE(mask("audience").value("left").toDouble(), 0);
        QCOMPARE(mask("audience").value("corner").toDouble(), 10);

        QVERIFY(QMetaObject::invokeMethod(shape, "activated", Q_ARG(int, 3)));   // only rounded corners have a size
        QTRY_VERIFY(!findItem(pane, "audienceMaskCorners")->isVisible());
        QCOMPARE(mask("stage").value("shape").toInt(), int(OutputMasks::Off));
    }

    // Identify is for telling displays apart, so it names the output and its display.
    void theIdentifyPatternNamesTheOutputAndItsDisplay()
    {
        QQuickWindow *window = liveOperatorWindow();
        testPattern()->choose(TestPattern::Identify, "");
        for (const auto &[role, title, display] : {std::tuple{"audienceOutput", "Audience", "Fake B"},
                                                   std::tuple{"stageOutput", "Stage", "Fake C"}}) {
            QQuickItem *pattern = item(window->findChild<QQuickWindow *>(role), "testPattern");
            QCOMPARE(pattern->property("outputName").toString(), QLatin1String(title));
            QCOMPARE(pattern->property("displayName").toString(), QLatin1String(display));
        }
    }

    // A slide is live, so the page asks first. Cancel changes nothing.
    void aTestPatternOverALiveSlideAsksFirst()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        auto *question = settings->findChild<QObject *>("testPatternQuestion");
        QVERIFY(kind && question);

        choose(kind, "White");
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("message").toString(),
                 QStringLiteral("The audience and stage will see the pattern instead of what's on now."));
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        QVERIFY(QMetaObject::invokeMethod(question, "reject"));
        QTRY_VERIFY(!question->property("visible").toBool());
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("None"));

        choose(kind, "White");
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(testPattern()->kind(), TestPattern::White);
        QCOMPARE(kind->property("displayText").toString(), QStringLiteral("White"));
    }

    // The question would keep blocking the output keys, so going back to the operator window closes it
    // unanswered. A pattern that's up already stays up until the operator acts.
    void goingBackToTheOperatorWindowClosesTheQuestion()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QVERIFY(QTest::qWaitForWindowActive(settings));
        testPattern()->choose(TestPattern::White, "stage");
        choose(findItem(settings->contentItem(), "testPatternOutput"), "Audience");
        auto *question = settings->findChild<QObject *>("testPatternQuestion");
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(dialogOpen(window));

        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_VERIFY(!question->property("visible").toBool());
        QCOMPARE(testPattern()->kind(), TestPattern::White);
        QCOMPARE(testPattern()->coveredRoles(), QStringList{"stage"});
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #614. A dropdown that never takes the focus stays open when its window loses the focus. Left open in
    // Settings, it would block the output keys, so it closes when the operator goes back or closes Settings.
    void aDropdownLeftOpenInSettingsDoesntStopTheKeys_data()
    {
        QTest::addColumn<bool>("closeSettings");
        QTest::newRow("going back") << false;
        QTest::newRow("closing Settings") << true;
    }
    void aDropdownLeftOpenInSettingsDoesntStopTheKeys()
    {
        QFETCH(bool, closeSettings);
        QQuickWindow *window = serviceOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        auto *popup = kind->property("popup").value<QObject *>();
        QVERIFY(QMetaObject::invokeMethod(popup, "open"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QVERIFY(dialogOpen(window));

        if (closeSettings)
            settings->close();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(liveKeysWork(window));
        QVERIFY(!popup->property("visible").toBool());
        QCOMPARE(testPattern()->kind(), TestPattern::None);
    }

    // Closing Settings ends the pattern and closes an unanswered question.
    void closingSettingsEndsTheTestPattern()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = openDisplaysPage(window);
        QQuickItem *kind = findItem(settings->contentItem(), "testPatternChoice");
        auto *question = settings->findChild<QObject *>("testPatternQuestion");
        QVERIFY(kind && question);
        testPattern()->choose(TestPattern::Identify, "stage");
        choose(kind, "White");   // the stage is covered already, so this one has no question
        QCOMPARE(testPattern()->kind(), TestPattern::White);
        choose(findItem(settings->contentItem(), "testPatternOutput"), "Audience");
        QTRY_VERIFY(question->property("opened").toBool());

        settings->close();
        QCOMPARE(testPattern()->kind(), TestPattern::None);
        QTRY_VERIFY(!question->property("visible").toBool());
    }

    // While a pattern is up, the operator window shows a banner with a Stop button. The preview's
    // badge also shows the pattern for an output it covers.
    void theOperatorWindowSaysATestPatternIsUp()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "testPatternBanner");
        QQuickItem *badge = item(window, "previewDisplayBadge");
        const auto badgeText = [badge] { return badge->property("text").toString(); };
        QVERIFY(!banner->isVisible());
        QCOMPARE(badgeText(), QStringLiteral("Display"));

        testPattern()->choose(TestPattern::ColorBars, "stage");
        QTRY_VERIFY(banner->isVisible());
        QCOMPARE(banner->property("text").toString(), QStringLiteral("The Color bars test pattern is up on Stage."));
        QCOMPARE(badgeText(), QStringLiteral("Display"));   // the preview shows the audience
        testPattern()->choose(TestPattern::ColorBars, "");
        QCOMPARE(badgeText(), QStringLiteral("Test pattern"));
        QVERIFY(badge->isVisible());
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        outputs->setTurnedOff("audience", true);   // an output that's off shows no pattern
        QCOMPARE(badgeText(), QStringLiteral("Off"));
        outputs->setTurnedOff("audience", false);

        // Wait for the banner's layout. Before that, the button is outside the banner and a click misses.
        QQuickItem *stop = item(window, "testPatternStop");
        const auto inScene = [](const QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
        QTRY_VERIFY(!inScene(stop).isEmpty() && inScene(banner).contains(inScene(stop)));
        click(window, stop);
        QTRY_COMPARE(testPattern()->kind(), TestPattern::None);
        QTRY_VERIFY(!banner->isVisible());
        QCOMPARE(badgeText(), QStringLiteral("Display"));
    }

    // The checkbox on the Displays page (#425) turns the performance statistics on and off.
    void thePerformanceStatisticsAreTurnedOnFromTheDisplaysPage()
    {
        QQuickWindow *settings = openDisplaysPage(serviceOperatorWindow());
        QQuickItem *box = findItem(settings->contentItem(), "performanceStatsOn");
        QVERIFY(box);
        QVERIFY(!box->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(box, "click"));
        QVERIFY(performanceStats()->on());
        QVERIFY(QMetaObject::invokeMethod(box, "click"));
        QVERIFY(!performanceStats()->on());
        performanceStats()->setOn(true);   // the checkbox still follows the switch
        QVERIFY(box->property("checked").toBool());
    }

    // The audience sees the statistics, so the operator window says that they're on and has a button that
    // turns them off.
    void theOperatorWindowSaysThePerformanceStatisticsAreOn()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "performanceStatsBanner");
        QVERIFY(!banner->isVisible());
        performanceStats()->setOn(true);
        QTRY_VERIFY(banner->isVisible());

        // Wait for the banner's layout. Before that, the button is outside the banner and a click misses.
        QQuickItem *off = item(window, "performanceStatsOff");
        const auto inScene = [](const QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
        QTRY_VERIFY(!inScene(off).isEmpty() && inScene(banner).contains(inScene(off)));
        click(window, off);
        QTRY_VERIFY(!performanceStats()->on());
        QTRY_VERIFY(!banner->isVisible());
    }

    // Clear All is the panic action, so it ends a pattern even with nothing live under it. Its buttons
    // don't look idle while a pattern is up.
    void clearAllEndsATestPattern()
    {
        QQuickWindow *window = liveOperatorWindow();
        m_live->clearAll();
        QQuickItem *toolbarButton = item(window, "toolbarClearAll");
        QQuickItem *railButton = item(window, "clearAllButton");
        QTRY_VERIFY(!toolbarButton->property("layerActive").toBool() && !railButton->property("layerActive").toBool());

        testPattern()->choose(TestPattern::White, "stage");
        QVERIFY(toolbarButton->property("layerActive").toBool());
        QVERIFY(railButton->property("layerActive").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(testPattern()->kind(), TestPattern::None);
        QVERIFY(!toolbarButton->property("layerActive").toBool());
        QVERIFY(!railButton->property("layerActive").toBool());
    }

private:
    // The name that VoiceOver reads for `item`.
    static QString spokenName(QQuickItem *item)
    {
        QAccessibleInterface *spoken = QAccessible::queryAccessibleInterface(item);
        return spoken ? spoken->text(QAccessible::Name) : QStringLiteral("<not accessible>");
    }

    PerformanceStats *performanceStats() const
    {
        return m_engine->singletonInstance<PerformanceStats *>("Visualis.Ui", "PerformanceStats");
    }

    TestPattern *testPattern() const
    {
        return m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
    }
};

QTEST_MAIN(DisplaysPaneTest)
#include "tst_displayspane.moc"
