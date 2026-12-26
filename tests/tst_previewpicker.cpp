#include "library/templatelibrary.h"
#include "live/textscroll.h"
#include "output/outputmasks.h"
#include "output/previewlayout.h"
#include "output/stagelayout.h"
#include "library/library.h"
#include "template/template.h"

#include <QElapsedTimer>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "operatorharness.h"
#include "otherprogram.h"
#include "unreadabletable.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QStringList ids(const QVariantList &list, const char *key = "id")
{
    QStringList out;
    for (const QVariant &v : list)
        out << v.toMap().value(key).toString();
    return out;
}

} // namespace

// #162: the right rail's live preview shows the audience output or any stage template.
class PreviewPickerTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }

    void cleanup()
    {
        m_engine.reset();
        QSettings().clear();
    }

    void theDefaultIsTheAudienceThenEachStageTemplate()
    {
        QVERIFY(preview()->shownId().isEmpty());
        QVERIFY(preview()->regions().isEmpty());
        QCOMPARE(ids(preview()->options(), "name"), (QStringList{"Audience", "Default"}));

        QSignalSpy optionsChanged(preview(), &PreviewLayout::optionsChanged);
        const QString band = saveStageTemplate("Band");
        QCOMPARE(optionsChanged.count(), 1);
        QCOMPARE(ids(preview()->options(), "name"), (QStringList{"Audience", "Default", "Band"}));
        const QString defaultId = builtInStageTemplate().id.toString(QUuid::WithoutBraces);
        QCOMPARE(ids(preview()->options()), (QStringList{"", defaultId, band}));
    }

    // The rail's preview and Show's tiles are always 16:9, but they grow text for the audience's own shape
    // (#402).
    void previewsStandForTheAudiencesShape()
    {
        QSettings().setValue("outputs/audience-aspect", 4.0 / 3.0);
        m_engine->singletonInstance<OutputMasks *>("Visualis.Ui", "OutputMasks")->setShape("audience", OutputMasks::Ellipse);
        QQuickWindow *window = liveOperatorWindow();
        QCOMPARE(outputAspects(item(window, "audiencePreview")), (QList<double>{4.0 / 3.0, 4.0 / 3.0}));   // text and lower third
        QCOMPARE(item(window, "previewMask")->property("outputAspect").toDouble(), 4.0 / 3.0);
        QQuickItem *show = nullptr;
        QTRY_VERIFY((show = item(window, "showView")) && !outputAspects(show).isEmpty());
        for (const double aspect : outputAspects(show))
            QCOMPARE(aspect, 4.0 / 3.0);
    }

    // Scrolling text moves in the rail as it does on the outputs (#599). It moves in the audience's picture and in a
    // stage template's mirror of that picture. The rail draws its own copy of the audience's layers. The stage's picture
    // of the slide is still.
    void scrollingTextMovesInTheLivePreview()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *scroll = m_engine->singletonInstance<TextScroll *>("Visualis.Ui", "TextScroll");
        QVERIFY(scroll);
        Template t = builtInLyricsTemplate();
        t.id = QUuid::createUuid();
        t.regions[0].style.scroll = {ScrollDirection::Left, 0.1};
        Song s;
        s.title = "Notice";
        s.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {"Lunch at noon"}}};
        s.defaultTemplate = t.id;
        m_live->show(liveSong(s, {}, templateSet({t}), {}), 0);
        const auto line = [](QQuickItem *view) {
            for (const char *name : {"lyricsA", "lyricsB"}) {
                QQuickItem *found = findItem(view, name);
                if (found && found->property("text").toString() == "Lunch at noon")
                    return found;
            }
            return static_cast<QQuickItem *>(nullptr);
        };
        // The distance between the line in `view` and its position by the clock, as a share of its path.
        const auto gap = [&](QQuickItem *view) {
            const QQuickItem *text = line(view);
            if (!text)
                return 1.0;
            const double box = text->parentItem()->width();
            const auto pass = scroll->passes("content").value("main").value<ScrollPass>();
            return qAbs((box - text->x()) / (box + text->width()) - pass.phaseAt(scroll->now()));
        };
        QQuickItem *audience = item(window, "audiencePreview");
        QTRY_VERIFY(gap(audience) < 0.01);
        const double x = line(audience)->x();
        QTRY_VERIFY(line(audience)->x() < x - 5);
        QTRY_VERIFY(gap(audience) < 0.01);

        // Under black it doesn't move, and it's at the right place as soon as it's uncovered.
        QQuickItem *lyrics = line(audience);
        while (!lyrics->property("changing").isValid())
            lyrics = lyrics->parentItem();
        QVERIFY(lyrics->property("changing").toBool());
        m_live->goToBlack();
        QVERIFY(!lyrics->property("changing").toBool());
        QTest::qWait(300);
        m_live->goToBlack();
        QVERIFY(lyrics->property("changing").toBool());
        QTRY_VERIFY(gap(audience) < 0.01);

        Template stage;
        stage.id = QUuid::createUuid();
        stage.name = "Mirror";
        stage.kind = TemplateKind::Stage;
        TextRegion mirror{"mirror", "Mirror", RegionStyle{}, {}};
        mirror.style.frame = QRectF(0, 0, 0.5, 0.5);
        mirror.source = RegionSource::AudienceOutput;
        mirror.style.shadow.enabled = true;   // the shadow effect then draws the mirror and hides it
        TextRegion slide{"slide", "Slide", RegionStyle{}, {}};
        slide.style.frame = QRectF(0.5, 0.5, 0.5, 0.5);
        slide.source = RegionSource::CurrentSlideImage;
        stage.regions = {mirror, slide};
        QVERIFY(templates()->save(stage).ok);
        preview()->choose(stage.id.toString(QUuid::WithoutBraces));
        QQuickItem *stageView = item(window, "stagePreviewLoader");
        const auto picture = [&](bool mirrors) {
            QList<QQuickItem *> left{stageView};
            while (!left.isEmpty()) {
                QQuickItem *next = left.takeFirst();
                if (next->property("mirrorsAudience").isValid() && next->property("mirrorsAudience").toBool() == mirrors)
                    return next;
                left += next->childItems();
            }
            return static_cast<QQuickItem *>(nullptr);
        };
        QTRY_VERIFY(picture(true) && gap(picture(true)) < 0.01);
        QTRY_VERIFY(picture(false) && line(picture(false)));
        QCOMPARE(line(picture(false))->x(), 0.0);

        // The hidden picture doesn't move. When it shows again, its position matches the clock at once.
        const double hidden = line(audience)->x();
        QTest::qWait(200);
        QCOMPARE(line(audience)->x(), hidden);
        preview()->choose({});
        QTRY_VERIFY(gap(audience) < 0.01);

        // Nor does it in a collapsed rail.
        QVERIFY(lyrics->property("changing").toBool());
        click(window, item(window, "toggleRightRail"));
        QTRY_VERIFY(!lyrics->property("changing").toBool());
    }

    // While the audience output has no display, Edit and Theme keep the shape of its last one, as the tiles do
    // (#402).
    void editAndThemeKeepTheAudiencesLastShape()
    {
        QSettings().setValue("outputs/audience-aspect", 4.0 / 3.0);
        QQuickWindow *window = liveOperatorWindow();
        for (const char *view : {"editView", "themeView"}) {
            QQuickItem *found = item(window, view);
            QVERIFY2(found, view);
            QCOMPARE(found->property("aspect").toDouble(), 4.0 / 3.0);
        }
    }

    // The tile of a lower third that only the livestream shows grows its text for the livestream's shape (#402).
    void aLivestreamTileStandsForTheLivestreamsShape()
    {
        QSettings().setValue("outputs/audience-aspect", 4.0 / 3.0);
        for (const LowerThirdRoute route : {LowerThirdRoute::Both, LowerThirdRoute::Main, LowerThirdRoute::Livestream}) {
            Content content;
            content.route = route;
            QQmlComponent component(m_engine.get());
            component.setData("import Visualis.Ui\nSlideTile { width: 200 }", {});
            const std::unique_ptr<QObject> tile(component.createWithInitialProperties({{"content", QVariant::fromValue(content)}}));
            QVERIFY2(tile, qPrintable(component.errorString()));
            QCOMPARE(outputAspects(qobject_cast<QQuickItem *>(tile.get())),
                     QList<double>{route == LowerThirdRoute::Livestream ? 16.0 / 9.0 : 4.0 / 3.0});
        }
    }

    void pickingAStageTemplateShowsItsRegions()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QCOMPARE(preview()->shownId(), band);
        QCOMPARE(ids(preview()->regions()), (QStringList{"now", "big"}));
    }

    void theChoiceSurvivesARestart()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        restart();
        QCOMPARE(preview()->shownId(), band);
        QCOMPARE(ids(preview()->regions()), (QStringList{"now", "big"}));

        preview()->choose("");
        restart();
        QVERIFY(preview()->shownId().isEmpty());
    }

    // As at startup, where the window (and so PreviewLayout) exists before the library opens.
    void eachLibraryKeepsItsOwnChoice()
    {
        const QString first = m_dir.filePath(QString::number(m_libraries));
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        const QString second = m_dir.filePath(QString::number(++m_libraries));
        QVERIFY(m_songs->openLibrary(second));
        QVERIFY(preview()->shownId().isEmpty());
        const QString pastor = saveStageTemplate("Pastor");
        preview()->choose(pastor);

        QVERIFY(m_songs->openLibrary(first));
        QCOMPARE(preview()->shownId(), band);
        QCOMPARE(ids(preview()->regions()), (QStringList{"now", "big"}));
        QVERIFY(m_songs->openLibrary(second));
        QCOMPARE(preview()->shownId(), pastor);
    }

    // Every template save reloads the library's templates; only a change to what's shown redraws.
    void onlyAChangeToTheShownTemplateRedraws()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QSignalSpy changed(preview(), &PreviewLayout::changed);

        Template lyrics = builtInLyricsTemplate();
        lyrics.id = QUuid::createUuid();
        lyrics.name = "Lyrics";
        QVERIFY(templates()->save(lyrics).ok);
        preview()->choose(band);
        QCOMPARE(changed.count(), 0);

        Template edited = templates()->templates().value(QUuid::fromString(band));
        edited.regions[0].style.frame = QRectF(0, 0, 1, 0.5);
        QVERIFY(templates()->save(edited).ok);
        QCOMPARE(changed.count(), 1);
    }

    void deletingTheChosenTemplateShowsTheAudience()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QSignalSpy changed(preview(), &PreviewLayout::changed);
        QVERIFY(templates()->remove(QUuid::fromString(band)).ok);
        QVERIFY(changed.count() > 0);
        QVERIFY(preview()->shownId().isEmpty());
        QVERIFY(preview()->regions().isEmpty());
    }

    // #611. The app doesn't treat a choice that it can't read as a choice that was never made. Any pick replaces
    // it. That includes the audience, even though the preview already shows the audience.
    void anUnreadChoiceSaysWhyAndANewPickReplacesIt()
    {
        QCOMPARE(preview()->readProblem(), QString());   // never chosen
        const QString band = saveStageTemplate("Band");
        for (const QString &picked : {QString(), saveStageTemplate("Pastor")}) {
            preview()->choose(band);
            UnreadableTable settings(m_songs->library()->database(), "setting");
            QVERIFY(settings.hide());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("preview's saved choice couldn't be read"));
            preview()->reload();
            QCOMPARE(preview()->shownId(), QString());
            QVERIFY(!preview()->readProblem().isEmpty());

            QVERIFY(settings.restore());
            QCOMPARE(m_songs->library()->setting("operator.preview"), band);
            preview()->choose(picked);
            QCOMPARE(preview()->readProblem(), QString());
            QCOMPARE(m_songs->library()->setting("operator.preview"), picked);
        }
    }

    void aBusyReadOfTheChoiceIsTriedAgainByItself()
    {
        const QString band = saveStageTemplate("Band");
        preview()->choose(band);
        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("preview's saved choice couldn't be read.*in use"));
        QElapsedTimer t;
        t.start();
        preview()->reload();
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QCOMPARE(preview()->shownId(), QString());
        QVERIFY(preview()->readProblem().contains("in use"));
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(preview()->shownId(), band);
        QCOMPARE(preview()->readProblem(), QString());
    }

    // GUI writes don't wait on another program's lock (#133): the pick shows at once, and the
    // save is tried again until the lock is released.
    void aBusyLibraryDoesntHoldUpThePick()
    {
        const QString band = saveStageTemplate("Band");
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.preview"));
            QElapsedTimer t;
            t.start();
            preview()->choose(band);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(preview()->shownId(), band);
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(m_songs->library()->setting("operator.preview"), band);
        restart();
        QCOMPARE(preview()->shownId(), band);
    }

    // Quitting before a retry saves the pick at quit.
    void aPickStillWaitingIsSavedAtQuit()
    {
        const QString band = saveStageTemplate("Band");
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.preview"));
            preview()->choose(band);
            QVERIFY(other.releaseLock());
        }
        preview()->finish();   // at aboutToQuit, before any retry has run
        restart();
        QCOMPARE(preview()->shownId(), band);
    }

    // A save still waiting when another library opens is dropped and logged, not made there.
    void aPendingSaveStaysWithItsLibrary()
    {
        const QString first = m_dir.filePath(QString::number(m_libraries));
        const QString band = saveStageTemplate("Band");
        OtherProgram other(first);
        QVERIFY(other.holdWriteLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.preview"));
        preview()->choose(band);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("preview's choice wasn't saved"));
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY(other.releaseLock());
        QTest::qWait(600);   // longer than a retry: nothing may be saved here
        QVERIFY(m_songs->library()->setting("operator.preview").isEmpty());
        QVERIFY(m_songs->openLibrary(first));
        QVERIFY(preview()->shownId().isEmpty());
    }

    void aChoiceThatCantBeDrawnShowsTheAudience()
    {
        const QString lyrics = builtInLyricsTemplate().id.toString(QUuid::WithoutBraces);
        for (const QString &id : {QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("not an id"), lyrics}) {
            preview()->choose(saveStageTemplate("Band"));
            preview()->choose(id);
            QVERIFY2(preview()->shownId().isEmpty(), qPrintable(id));
            QVERIFY(preview()->regions().isEmpty());
        }
    }

    // The rail draws the pick through StageView, the stage output's own component, from what's
    // live; picking changes nothing live, nor the stage output's template.
    void theRailDrawsThePickedTemplateFromWhatIsLive()
    {
        const QString band = saveStageTemplate("Band");
        QQuickWindow *window = liveOperatorWindow();
        QTRY_VERIFY(m_live->hasSlide());
        const QString itemBefore = m_live->itemIdString();
        const QString stageBefore = stageLayout()->templateId();
        QQuickItem *audience = item(window, "audiencePreview");
        QQuickItem *stage = item(window, "stagePreviewLoader");
        QVERIFY(audience->isVisible());
        QVERIFY(!stage->property("active").toBool());

        pick(window, "Band");
        QCOMPARE(preview()->shownId(), band);
        QTRY_VERIFY(stage->isVisible());
        QVERIFY(!audience->isVisible());
        QQuickItem *now = nullptr;
        QTRY_VERIFY((now = findItem(stage, "stageText_now")));
        QCOMPARE(now->property("text").toString(), QStringLiteral("Amazing grace how sweet the sound\nThat saved a wretch like me"));
        QVERIFY(!findItem(stage, "stageText_current"));   // Default's regions aren't drawn
        QCOMPARE(findItem(stage, "stageBackground")->property("color").value<QColor>(), QColor("#203040"));   // #395

        QCOMPARE(m_live->itemIdString(), itemBefore);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(stageLayout()->templateId(), stageBefore);

        // The keys still drive the slides, and the preview follows.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTRY_COMPARE(now->property("text").toString(), QStringLiteral("I once was lost but now am found\nWas blind but now I see"));
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);

        pick(window, "Audience");
        QVERIFY(preview()->shownId().isEmpty());
        QTRY_VERIFY(audience->isVisible());
        QTRY_VERIFY(!stage->property("active").toBool());
    }

    // While the popup of a combo box on screen in Show is open, Main ignores the output keys, and
    // the Esc that closes the popup doesn't clear the screen (#449). This picker is one such combo
    // box. The test finds the combo boxes instead of listing them, so it also checks a new one.
    void everyShowComboBoxHoldsTheKeys()
    {
        QQuickWindow *window = liveOperatorWindow();   // a 3-slide song live at slide 0
        click(window, "libraryArrangementsToggle");    // shows arrangementCombo
        QTRY_VERIFY(item(window, "libraryArrangementBar")->isVisible());

        const QList<QQuickItem *> combos = visibleComboBoxes(window->contentItem());
        QVERIFY(combos.contains(item(window, "previewModeToggle")));
        QVERIFY(combos.contains(item(window, "railStageLayoutChoice")));
        QVERIFY(combos.contains(item(window, "arrangementCombo")));

        for (QQuickItem *combo : std::as_const(combos)) {
            const QString failure = popupHoldsTheKeys(window, combo->property("popup").value<QObject *>());
            QVERIFY2(failure.isEmpty(), qPrintable(itemName(combo) + ": " + failure));
        }
    }

    // A combo box with focus keeps Esc and the arrow keys while its popup is open. A popup that
    // opens while its combo box has no focus takes the focus, so Esc still closes it (#449).
    void aComboBoxPopupGetsEscWithOrWithoutFocus()
    {
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import Visualis.Ui
            Window {
                width: 300; height: 300; visible: true
                VComboBox { objectName: "combo"; width: 200; model: ["One", "Two", "Three"] }
            })", QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *combo = findItem(window->contentItem(), "combo");
        auto *popup = combo->property("popup").value<QObject *>();

        click(window, combo);
        QTRY_VERIFY(popup->property("opened").toBool());
        QVERIFY(combo->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(combo->property("highlightedIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());

        combo->setFocus(false);
        QVERIFY(!combo->hasActiveFocus());
        QVERIFY(QMetaObject::invokeMethod(popup, "open"));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
    }

    // #396: the operator can switch the active stage display's layout from the right rail during
    // a service without stealing keyboard focus from the live slides, and the rail reflects both
    // external changes (Settings -> Displays) and missing-template warnings.
    void theRightRailSwitchesTheStageLayout()
    {
        const QString band = saveStageTemplate("Band");
        const QString sermon = saveStageTemplate("Sermon");
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Slide 1", "First"));
        QVERIFY(m_services->addText(sunday, "Slide 2", "Second"));
        QVERIFY(m_services->goLive(0));

        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QQuickItem *picker = item(window, "railStageLayoutChoice");
        QVERIFY(picker);
        QCOMPARE(picker->property("currentText").toString(), QStringLiteral("Default"));

        QVERIFY(pickWithMouse(window, picker, "Band"));
        QCOMPARE(stageLayout()->drawnId(), band);
        QCOMPARE(stageLayout()->name(), QStringLiteral("Band"));
        QCOMPARE(picker->property("currentText").toString(), QStringLiteral("Band"));

        // Switching the stage layout leaves slide navigation keys working.
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->itemIndex(), 1);

        // Changes made elsewhere (e.g. Settings -> Displays) update the right rail's picker.
        stageLayout()->choose(sermon);
        QTRY_COMPARE(picker->property("currentText").toString(), QStringLiteral("Sermon"));

        // Deleting the chosen template falls back to Default and surfaces StageLayout.problem.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("isn't in the library"));
        QVERIFY(templates()->remove(QUuid::fromString(sermon)).ok);
        QTRY_COMPARE(picker->property("currentText").toString(), QStringLiteral("Default"));
        QQuickItem *problem = item(window, "railStageLayoutProblem");
        QVERIFY(problem);
        QTRY_VERIFY(problem->isVisible());
        QVERIFY2(problem->property("text").toString().contains("isn't in the library"),
                 qPrintable(problem->property("text").toString()));
    }

private:
    // Picks `name` in the rail's picker with the mouse.
    void pick(QQuickWindow *window, const QString &name)
    {
        QVERIFY2(pickWithMouse(window, item(window, "previewModeToggle"), name), qPrintable(name));
    }

    StageLayout *stageLayout() const
    {
        return m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
    }

    // A new session on the same library, as after quitting and starting again.
    void restart()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        if (!m_songs->openLibrary(m_dir.filePath(QString::number(m_libraries))))
            qFatal("the library didn't reopen");
    }

    PreviewLayout *preview() const
    {
        return m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout");
    }

    TemplateLibrary *templates() const
    {
        return m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
    }

    // A stage template in the test's library: the current slide on top, and the next slide large in
    // the lower right, on a dark blue background.
    QString saveStageTemplate(const QString &name)
    {
        Template t;
        t.name = name;
        t.kind = TemplateKind::Stage;
        t.backgroundColor = "#203040";
        RegionStyle big;
        big.frame = QRectF(0.5, 0.5, 0.4, 0.4);
        TextRegion next{"big", "Next", big, {}};
        next.source = RegionSource::NextSlide;
        TextRegion now{"now", "Now", RegionStyle{}, {}};
        now.style.frame = QRectF(0.05, 0.05, 0.9, 0.4);
        now.source = RegionSource::CurrentSlide;
        t.regions << now << next;
        const TemplateStore::Result r = templates()->save(t);
        if (!r.ok)
            qFatal("%s", qPrintable(r.error));
        return t.id.toString(QUuid::WithoutBraces);
    }
};

QTEST_MAIN(PreviewPickerTest)
#include "tst_previewpicker.moc"
