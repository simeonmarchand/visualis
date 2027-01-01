#include "library/library.h"
#include "library/medialibrary.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "output/stagelayout.h"
#include "scripture/itempassage.h"
#include "template/templatejson.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>

#include <functional>

#include "templateharness.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests Theme mode's window. tst_templateeditor tests TemplateEditor's own behavior, with no window.
class ThemeViewTest : public TemplateHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initTemplates()); }
    void cleanup()
    {
        m_window = nullptr;
        m_editor = nullptr;
        m_themeWindow.reset();
        m_engine.reset();
    }

    // #362: the Credit line choice reaches the editor.
    void theCreditLineChoiceTurnsTheCreditOn()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        auto *combo = themeItem("creditSlides");
        QVERIFY(combo);
        QCOMPARE(combo->property("currentValue").toString(), QStringLiteral("none"));
        combo->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2)));
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("last"));
        QVERIFY(m_editor->flush());
        QVERIFY(m_templates->templates().value(QUuid::fromString(m_editor->templateId())).region("credit"));

        m_editor->select(builtInScriptureTemplateId().toString(QUuid::WithoutBraces));   // not offered
        QTRY_VERIFY(!themeItem("creditLine")->isVisible());
    }

    // #578: Theme mode says when the live slide or the stage uses the template it shows.
    void theNoteSaysTheTemplateIsInUse()
    {
        QVERIFY(openThemeView());
        const QString ours = m_editor->create("Ours");
        const QStringList songs = makeSongs({"Song 1"});
        QQuickItem *note = nullptr;
        QTRY_VERIFY((note = themeItem("canvasOnScreenBar")));
        QVERIFY(m_songs->goLive(0));   // in the built-in
        QVERIFY(!note->isVisible());

        Song song = *m_songs->loadSong(QUuid::fromString(songs[0]));
        song.defaultTemplate = QUuid::fromString(ours);
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_songs->goLive(0));   // a library song takes its new template then
        QTRY_VERIFY(note->isVisible());
        QCOMPARE(note->property("text").toString(),
                 QStringLiteral("Used on screen now. Changes show at once."));
        QCOMPARE(note->property("detail").toString(), QStringLiteral("A new background shows with the next slide."));
        m_live->goToBlack();
        QTRY_COMPARE(note->property("text").toString(), QStringLiteral("Used by the live slide, but black"));
        QCOMPARE(note->property("detail").toString(), QString());

        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const QString stageId = m_editor->create("Our stage", "stage");
        QTRY_VERIFY(!note->isVisible());
        stage->choose(stageId);
        QTRY_VERIFY(note->isVisible());
        QCOMPARE(note->property("text").toString(), QStringLiteral("On the stage now. Changes show at once."));
        m_editor->select(stage->drawnId() == stageId ? idText(builtInStageTemplateId()) : stageId);
        QTRY_VERIFY(!note->isVisible());
        stage->choose({});   // a built-in can't be changed, so the note doesn't talk about changes
        QTRY_COMPARE(note->property("text").toString(), QStringLiteral("On the stage now"));
    }

    // An item removed from its service while it's live, or whose service is deleted, stays on screen as it
    // was. The note must not promise that an edit shows.
    void theNoteSaysWhenAnEditDoesNotReachTheLiveSlide_data()
    {
        QTest::addColumn<bool>("wholeService");
        QTest::newRow("the item is removed") << false;
        QTest::newRow("the service is deleted") << true;
    }
    void theNoteSaysWhenAnEditDoesNotReachTheLiveSlide()
    {
        QFETCH(bool, wholeService);
        QVERIFY(openThemeView());
        const QString ours = m_editor->create("Ours");
        const QStringList songs = makeSongs({"Song 1"});
        Song song = *m_songs->loadSong(QUuid::fromString(songs[0]));
        song.defaultTemplate = QUuid::fromString(ours);
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0));
        QQuickItem *note = themeItem("canvasOnScreenBar");
        QVERIFY(note);
        QTRY_COMPARE(note->property("text").toString(), QStringLiteral("Used on screen now. Changes show at once."));

        const QString service = m_services->openId();
        QVERIFY(wholeService ? m_services->removeService(service) : m_services->removeItem(service, itemField(0, "id")));
        QTRY_COMPARE(note->property("text").toString(), QStringLiteral("Used on screen now. Changes don't show yet."));
        QCOMPARE(note->property("detail").toString(),
                 QStringLiteral("What's live stays as it is until something else goes live."));
        const Content before = m_live->content();
        m_editor->setStyle({{"color", "#ff0000"}});
        QVERIFY(m_editor->flush());
        QCOMPARE(m_live->content(), before);
    }

    // A reading can take its reference from a second template (#417), and nothing else from it.
    void aReferenceTemplateSaysWhatTheReadingUses()
    {
        QVERIFY(openThemeView());
        m_editor->select(idText(builtInScriptureTemplateId()));
        const QString verses = m_editor->duplicate(), reference = m_editor->duplicate();
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.overrides = {{"template", verses}};
        itempassage::setReferenceTemplate(reading.passage, QUuid::fromString(reference));
        Song song;
        song.id = QUuid::createUuid();
        song.groups = {Group{QUuid::createUuid(), "Romans 8:28", {}, {"And we know"}}};
        m_live->setService(QUuid::createUuid(), {liveItem(reading, song, m_templates->templates(), {})}, {});
        QVERIFY(m_live->goToItem(0));

        QQuickItem *note = themeItem("canvasOnScreenBar");
        QVERIFY(note);
        QTRY_COMPARE(note->property("text").toString(), QStringLiteral("Used on screen now. Changes show at once."));
        QCOMPARE(note->property("detail").toString(), QStringLiteral("The live reading uses only its reference box."));
        m_editor->select(verses);
        QTRY_COMPARE(note->property("detail").toString(), QStringLiteral("A new background shows with the next slide."));
    }

    // Viewers of the livestream see an edit at once, even if the room doesn't.
    void aLivestreamOnlyLowerThirdSaysChangesShow()
    {
        QVERIFY(openThemeView());
        m_editor->select(idText(builtInLowerThirdTemplateId()));
        const QString ours = m_editor->duplicate();
        m_editor->setLowerThirdRoute("livestream");
        QVERIFY(m_editor->flush());
        const QStringList songs = makeSongs({"Song 1"});
        Song song = *m_songs->loadSong(QUuid::fromString(songs[0]));
        song.defaultTemplate = QUuid::fromString(ours);
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_songs->goLive(0));
        QQuickItem *note = themeItem("canvasOnScreenBar");
        QVERIFY(note);
        QTRY_COMPARE(note->property("text").toString(), QStringLiteral("Used on the livestream now. Changes show at once."));
        QCOMPARE(note->property("detail").toString(), QString());   // it has no background
    }

    // Checks what the note says: LiveState changes the background only when a slide goes live.
    void anEditReachesTheLiveSlideAtOnceButABackgroundWaits()
    {
        QVERIFY(openThemeView());
        const QString ours = m_editor->create("Ours");
        const QStringList songs = makeSongs({"Song 1"});
        Song song = *m_songs->loadSong(QUuid::fromString(songs[0]));
        song.defaultTemplate = QUuid::fromString(ours);
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_songs->goLive(0));
        m_editor->setStyle({{"color", "#ff0000"}});
        m_editor->setBackgroundId("#336699");
        QVERIFY(m_editor->flush());
        QCOMPARE(m_live->content().regions.value("main").style.color, QStringLiteral("#ff0000"));
        QCOMPARE(m_live->backgroundId(), QString());
        QVERIFY(m_live->next());
        QCOMPARE(m_live->backgroundId(), QStringLiteral("#336699"));
    }

    // #535: the Background button opens the shared picker, and its choice reaches the editor.
    void theBackgroundButtonSetsTheTemplatesBackground()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        QQuickItem *button = nullptr;
        QTRY_VERIFY((button = themeItem("templateBackground")));
        QTRY_VERIFY(button->isVisible());
        auto *picker = m_window->findChild<QObject *>("templateBackgroundPicker");
        QVERIFY(picker);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, QStringLiteral("#336699"))));
        QCOMPARE(m_editor->backgroundId(), QStringLiteral("#336699"));
        // The preview shows the slides over it.
        auto *preview = themeItem("templatePreview");
        QVERIFY(preview);
        QQuickItem *color = nullptr;
        QTRY_VERIFY((color = findItem(preview, "slideColor")) && color->isVisible());
        QCOMPARE(color->property("color").value<QColor>(), QColor("#336699"));

        // A file is drawn with its own scaling, as on the output (#420).
        MediaAsset portrait;
        portrait.contentHash = QString(64, 'c');
        portrait.file = mediaFileFor(portrait.contentHash, "png");
        QVERIFY(MediaStore(*m_songs->library()).save(portrait).ok);
        const QString id = portrait.id.toString(QUuid::WithoutBraces);
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QVERIFY(media->setScaling(id, "fit"));
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, id)));
        QTRY_COMPARE(findItem(preview, "slideStill")->property("fillMode").toInt(), 1);   // Image.PreserveAspectFit

        m_editor->create("Band", "stage");   // the stage has its color swatch instead
        QTRY_VERIFY(!button->isVisible());
    }

    // In Theme mode, Edit > Undo and Redo act on the template editor (#404).
    void theEditMenusUndoReachesTheTemplateEditor()
    {
        QVERIFY(openThemeMode());
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        m_window->contentItem()->forceActiveFocus();
        QObject *undo = m_window->findChild<QObject *>("undoAction");
        QObject *redo = m_window->findChild<QObject *>("redoAction");
        QVERIFY(undo && redo);
        QTRY_VERIFY(undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(undo, "trigger"));
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffffff"));
        QVERIFY(QMetaObject::invokeMethod(redo, "trigger"));
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));

        // A modal dialog doesn't block the native menu bar, so Undo is off while one is open.
        auto *dialog = m_window->findChild<QObject *>("styleColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(m_window->property("dialogOpen").toBool());
        QVERIFY(!undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(undo->property("enabled").toBool());
    }

    void themeModeLoadsAndAFrameDragMovesTheRegion()
    {
        QVERIFY(openThemeView());
        createLaidOut("Ours");
        auto *frame = themeItem("regionFrame");
        QVERIFY(frame);
        QTRY_VERIFY(frame->width() > 0);
        const QPointF centre = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2));
        auto *stage = themeItem("templatePreview");
        QVERIFY(stage);
        const QPoint from = centre.toPoint();
        const QPoint to = from + QPoint(int(stage->width() / 4), 0);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        // A quarter of the width to the right, stopped at the edge (the frame is 0.88 wide).
        QTRY_VERIFY(m_editor->style()["frame"].toMap()["x"].toDouble() > 0.1);
        m_editor->flush();
        const QRectF f = m_templates->templates().value(QUuid::fromString(m_editor->templateId())).regions[0].style.frame;
        QVERIFY(qAbs(f.right() - 1) < 1e-6);
        QCOMPARE(f.y(), builtInLyricsTemplate().regions[0].style.frame.y());   // a level drag

        auto *background = themeItem("backgroundTransition");
        QVERIFY(background);
        const QVariant fadeKind = QVariantMap{{"kind", "fade"}};
        QMetaObject::invokeMethod(background, "edited", Q_ARG(QVariant, fadeKind));
        QCOMPARE(m_editor->transitions()["background"].toMap()["kind"].toString(), QStringLiteral("fade"));

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            m_editor->setStyle(map("{'shadow': {'enabled': false}}"));   // the offscreen renderer can't draw shadowed text
            QTest::qWait(300);
            m_window->grabWindow().save(dir + "/template-editor.png");
        }
    }

    // A handle resizes the frame. The frame follows the mouse during the drag, and the template
    // changes once, on release (#200). tst_slideeditorshell drags each of the overlay's handles.
    void aThemeHandleResizesTheFrame()
    {
        QVERIFY(openThemeView());
        createLaidOut("Ours");
        m_editor->dragFrame(QRectF(0.3, 0.3, 0.4, 0.4), kAllEdges, 0, 0);
        QVERIFY(m_editor->flush());
        auto *frame = themeItem("regionFrame");
        auto *stage = themeItem("templatePreview");
        QVERIFY(frame && stage);
        QQuickItem *grip = findItem(frame, "handle_nw");
        QVERIFY(grip);
        QTRY_VERIFY(grip->isVisible() && frame->width() > 0);   // laid out

        const QPoint from = grip->mapToScene(QPointF(grip->width() / 2, grip->height() / 2)).toPoint();
        const QPoint to = from + QPoint(qRound(stage->width() * 0.05), qRound(stage->height() * 0.05));
        const QRectF before = QRectF(frame->position(), frame->size());
        QSignalSpy edits(m_editor, &TemplateEditor::historyChanged);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 5);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(QRectF(frame->position(), frame->size()) != before);   // the preview
        QCOMPARE(edits.count(), 0);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QCOMPARE(edits.count(), 1);   // not templateChanged: the delayed save emits that too (#527)

        const QVariantMap f = m_editor->style()["frame"].toMap();
        const QRectF got(f["x"].toDouble(), f["y"].toDouble(), f["w"].toDouble(), f["h"].toDouble());
        const QRectF expected(0.35, 0.35, 0.35, 0.35);   // dragged 0.05 right and down
        const double px = 1.5 / stage->width();   // the mouse moves in whole pixels
        QVERIFY2(qAbs(got.x() - expected.x()) < px && qAbs(got.y() - expected.y()) < px
                     && qAbs(got.width() - expected.width()) < px && qAbs(got.height() - expected.height()) < px,
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(got.x()).arg(got.y()).arg(got.width()).arg(got.height())));
    }

    // The handles are on the turned box. A drag resizes the box along its own sides, and the opposite
    // handle stays where it is (#401).
    void aTurnedBoxsHandlesTurnWithIt()
    {
        QVERIFY(openThemeView());
        createLaidOut("Ours");
        m_editor->setStyle(map("{'rotation': 90, 'frame': {'x': 0.3, 'y': 0.4, 'w': 0.4, 'h': 0.2}}"));
        auto *frame = themeItem("regionFrame");
        auto *stage = themeItem("templatePreview");
        QVERIFY(frame && stage);
        const auto handleAt = [&](const char *name) { return findItem(frame, name)->mapToScene(QPointF(4.5, 4.5)); };
        const QPointF middle = stage->mapToScene(QPointF(stage->width() / 2, stage->height() / 2));
        const QSizeF half(stage->height() * 0.2 / 2, stage->width() * 0.4 / 2);   // as drawn
        // The turn is clockwise, so the frame's top left corner is drawn at the top right.
        const auto atCorner = [&](const char *name, double x, double y) {
            const QPointF off = handleAt(name) - middle - QPointF(x * half.width(), y * half.height());
            return qAbs(off.x()) < 1.5 && qAbs(off.y()) < 1.5;
        };
        QTRY_VERIFY(frame->width() > 0 && atCorner("handle_nw", 1, -1));
        QVERIFY(atCorner("handle_ne", 1, 1));
        QVERIFY(atCorner("handle_se", -1, 1));
        QVERIFY(atCorner("handle_sw", -1, -1));

        const QPointF opposite = handleAt("handle_sw");
        const QPoint from = handleAt("handle_ne").toPoint();
        const QPoint by(30, 20);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(m_window, from + by * i / 5);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, from + by);
        QTRY_VERIFY(!frame->property("dragging").toBool());
        QVERIFY((handleAt("handle_sw") - opposite).manhattanLength() < 2);
        QVERIFY((handleAt("handle_ne") - (QPointF(from) + by)).manhattanLength() < 3);
        // A drag down the canvas is along the box, and a drag to the right is across it.
        const QVariantMap f = m_editor->style()["frame"].toMap();
        QVERIFY(qAbs(f["w"].toDouble() - (0.4 + 20 / stage->width())) < 2 / stage->width());
        QVERIFY(qAbs(f["h"].toDouble() - (0.2 + 30 / stage->height())) < 2 / stage->height());
    }

    // Theme mode's rotation field and flip buttons edit the template, and its canvas updates (#401).
    void theThemeRotationAndFlipsEditTheTemplate()
    {
        QVERIFY(openThemeView());
        createLaidOut("Ours");
        openTab(1);
        QQuickItem *rotation = scrolledTo(themeItem("boxStepper_rotation"));
        QVERIFY(rotation);
        QMetaObject::invokeMethod(rotation, "valueEdited", Q_ARG(double, 90));
        click(scrolledTo(themeItem("boxFlipH")));
        click(scrolledTo(themeItem("boxFlipV")));
        QCOMPARE(m_editor->style().value("rotation").toDouble(), 90.0);
        QVERIFY(m_editor->style().value("flipH").toBool() && m_editor->style().value("flipV").toBool());
        QVERIFY(themeItem("boxFlipH")->property("active").toBool() && themeItem("boxFlipV")->property("active").toBool());
        QCOMPARE(findItem(themeItem("regionFrame"), "turnedFrame")->rotation(), 90.0);
        const RegionStyle shown = m_editor->preview().regions.value("main").style;
        QCOMPARE(shown.rotation, 90.0);
        QVERIFY(shown.flipH && shown.flipV);
    }

    // The canvas is in whole pixels, but it grows text for the output's exact shape (#402).
    void theCanvasGrowsTextForTheOutputsShape()
    {
        QVERIFY(openThemeView());
        const double exact = 1.51237;   // no size in whole pixels has it
        themeItem("themeView")->setProperty("aspect", exact);
        QCOMPARE(outputAspects(themeItem("templatePreview")), QList<double>{exact});
    }

    // On a stage template, each box's outline turns, and its caption stays upright above the box as drawn (#401).
    void aTurnedStageBoxKeepsItsCaptionUpright()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours", "stage");
        m_editor->selectRegion("clock");
        m_editor->setStyle(map("{'rotation': 90, 'frame': {'x': 0.4, 'y': 0.45, 'w': 0.2, 'h': 0.1}}"));
        QQuickItem *outline = nullptr;
        QTRY_VERIFY((outline = themeItem("stageOutline_clock")) && outline->width() > 0);
        QCOMPARE(outline->rotation(), 90.0);
        QQuickItem *caption = themeItem("stageCaption_clock");
        auto *stage = themeItem("templatePreview");
        QVERIFY(caption && stage);
        QCOMPARE(m_editor->outputAspect(), 16.0 / 9.0);   // the stage's shape, set by the view
        const QRectF drawn = outline->mapRectToItem(stage, QRectF(0, 0, outline->width(), outline->height()));
        const QRectF text = caption->mapRectToItem(stage, QRectF(0, 0, caption->width(), caption->height()));
        QVERIFY(qAbs(drawn.height() - stage->width() * 0.2) < 1);
        QVERIFY(qAbs(text.bottom() + 1 - drawn.top()) < 1);
        QVERIFY(qAbs(text.left() - drawn.left()) < 1);
        QVERIFY(text.width() > text.height());
    }

    // Drags snap while the canvas shows its guides, and don't snap when the guides are off.
    // tst_slideeditorshell covers the overlay's snapping.
    void themeFrameDragsSnapWhileTheGuidesShow()
    {
        QVERIFY(openThemeView());
        createLaidOut("Ours");
        m_editor->dragFrame(QRectF(0.1, 0.1, 0.4, 0.3), kAllEdges, 0, 0);
        auto *frame = themeItem("regionFrame");
        auto *stage = themeItem("templatePreview");
        QVERIFY(frame && stage);
        QQuickItem *guide = findItem(frame, "snapGuideX");
        QVERIFY(guide);
        QTRY_VERIFY(frame->width() > 0);   // laid out

        const QPoint from = centreOf(*frame);
        const QPoint near = centreOf(*stage) + QPoint(2, -2);
        for (const bool shown : {true, false}) {
            themeItem("templateCanvas")->setProperty("guidesVisible", shown);
            QTest::mousePress(m_window, Qt::LeftButton, {}, from);
            QTest::mouseMove(m_window, from + (near - from) / 2);
            QTest::mouseMove(m_window, near);
            QTRY_VERIFY(frame->property("dragging").toBool());
            QCOMPARE(guide->isVisible(), shown);
            QTest::keyClick(m_window, Qt::Key_Escape);   // puts the frame back
            QTest::mouseRelease(m_window, Qt::LeftButton, {}, near);
        }
    }

    // Theme mode has Edit mode's text and box controls (#390). This test checks that each control
    // reaches the editor. tst_templateeditor covers what each control does.
    void themeModesStyleButtonsReachTheEditor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");

        openTab(2);
        click(themeItem("copyStyleButton"));
        QVERIFY(m_editor->hasCopiedStyle());
        click(themeItem("formatBoldButton"));
        QCOMPARE(m_editor->style().value("weight").toInt(), 700);   // from the built-in's semibold
        click(themeItem("formatItalicButton"));
        QVERIFY(m_editor->style().value("italic").toBool());
        click(themeItem("formatUnderlineButton"));
        QVERIFY(m_editor->style().value("underline").toBool());
        click(themeItem("formatStrikeoutButton"));
        QVERIFY(m_editor->style().value("strikeout").toBool());
        click(themeItem("pasteStyleButton"));
        QVERIFY(!m_editor->style().value("italic").toBool());
        QCOMPARE(m_editor->style().value("weight").toInt(), 600);

        openTab(1);
        m_editor->setStyle(map("{'frame': {'x': 0.2, 'w': 0.4}}"));
        click(scrolledTo(themeItem("alignBox_left")));
        QCOMPARE(m_editor->style().value("frame").toMap().value("x").toDouble(), m_editor->safeAreaX());

        click(scrolledTo(themeItem("fillSectionHeader")));
        click(scrolledTo(themeItem("fillEnabledCheck")));
        QVERIFY(m_editor->style().value("fill").toMap().value("enabled").toBool());
        QQuickItem *lines = scrolledTo(themeItem("fillLinesControl"));   // #402
        QVERIFY(lines && lines->isVisible());
        QMetaObject::invokeMethod(lines, "activated", Q_ARG(int, 1));
        QVERIFY(m_editor->style().value("fill").toMap().value("lines").toBool());
        QVERIFY(!themeItem("resetBoxFrame")->isVisible());   // a template has nothing to reset to
    }

    // In Theme mode, the Box controls' lock makes the size fields keep the box's aspect ratio, and the
    // Stroke and Shadow sections edit the box's stroke and shadow (#400).
    void theThemeBoxLockStrokeAndShadowEditTheTemplate()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        m_editor->setStyle(map("{'frame': {'x': 0.2, 'y': 0.2, 'w': 0.4, 'h': 0.2}}"));

        openTab(1);
        click(scrolledTo(themeItem("boxAspectLock")));
        QTRY_VERIFY(themeItem("boxAspectLock")->property("active").toBool());
        QMetaObject::invokeMethod(themeItem("boxStepper_w"), "valueEdited", Q_ARG(double, 960));   // of 1920
        QCOMPARE(m_editor->style().value("frame").toMap().value("h").toDouble(), 0.25);

        click(scrolledTo(themeItem("strokeSectionHeader")));
        click(scrolledTo(themeItem("strokeEnabledCheck")));
        QVERIFY(m_editor->style().value("boxStroke").toMap().value("enabled").toBool());
        click(scrolledTo(themeItem("boxShadowSectionHeader")));
        click(scrolledTo(themeItem("boxShadowEnabledCheck")));
        QVERIFY(m_editor->style().value("boxShadow").toMap().value("enabled").toBool());
    }

    // A built-in template can't be edited, but its look can be copied for a template that can.
    void aBuiltInsStyleCanBeCopiedInThemeMode()
    {
        QVERIFY(openThemeView());
        QVERIFY(m_editor->builtIn());   // Lyrics, at startup

        QQuickItem *copy = themeItem("copyStyleButton");
        QVERIFY(copy && copy->isEnabled());
        QVERIFY(!themeItem("formatBoldButton")->isEnabled());
        QVERIFY(!themeItem("boxStepper_x")->isEnabled());
        QVERIFY(!themeItem("safeAreaX")->isEnabled());
        openTab(2);
        click(copy);
        QVERIFY(m_editor->hasCopiedStyle());
        QVERIFY(!themeItem("pasteStyleButton")->isEnabled());   // nothing can be pasted onto it
    }

    void themeModesStyleChoicesReachTheEditor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");

        QQuickItem *caps = themeItem("capitalizationChoice");
        QVERIFY(caps);
        caps->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(caps, "activated", Q_ARG(int, 1));
        QCOMPARE(m_editor->style().value("capitalization").toString(), QStringLiteral("all_caps"));

        QQuickItem *list = themeItem("listChoice");   // #600
        QVERIFY(list);
        list->setProperty("currentIndex", 2);
        QMetaObject::invokeMethod(list, "activated", Q_ARG(int, 2));
        QCOMPARE(m_editor->style().value("list").toString(), QStringLiteral("number"));

        // Scrolling (#599) overrides the list, so the list keeps its value but can't be changed.
        QQuickItem *scroll = themeItem("scrollChoice");
        QVERIFY(scroll);
        QVERIFY(!themeItem("scrollSpeedRow")->isVisible());
        scroll->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(scroll, "activated", Q_ARG(int, 1));
        QCOMPARE(m_editor->style().value("scroll").toMap().value("direction").toString(), QStringLiteral("left"));
        QQuickItem *speed = themeItem("scrollSpeedSlider");
        QVERIFY(speed);
        speed->setProperty("value", 0.25);
        QMetaObject::invokeMethod(speed, "moved");
        QCOMPARE(m_editor->style().value("scroll").toMap().value("speed").toDouble(), 0.25);
        QCOMPARE(m_editor->style().value("list").toString(), QStringLiteral("number"));
        for (const char *without : {"listChoice", "textScalingChoice", "textMinSizeStepper", "textHAlignControl"})
            QVERIFY2(!themeItem(without)->isEnabled(), without);
        QVERIFY(themeItem("textVAlignControl")->isEnabled());
        QVERIFY(!themeItem("fillLinesControl")->isEnabled());
        QVERIFY(themeItem("fillEnabledCheck")->isEnabled());
        scroll->setProperty("currentIndex", 0);
        QMetaObject::invokeMethod(scroll, "activated", Q_ARG(int, 0));
        QCOMPARE(m_editor->style().value("scroll").toMap().value("direction").toString(), QStringLiteral("none"));
        QTRY_VERIFY(list->isEnabled());
        QVERIFY(themeItem("fillLinesControl")->isEnabled());

        QQuickItem *align = themeItem("textHAlignControl");
        QVERIFY(align);
        QMetaObject::invokeMethod(align, "activated", Q_ARG(int, 3));
        QCOMPARE(m_editor->style().value("align").toString(), QStringLiteral("justify"));

        QQuickItem *size = themeItem("textSizeStepper");
        QVERIFY(size);
        QMetaObject::invokeMethod(size, "valueEdited", Q_ARG(double, 108));
        QCOMPARE(m_editor->style().value("maxSize").toDouble(), 0.1);

        QQuickItem *scaling = themeItem("textScalingChoice");
        QVERIFY(scaling);
        QMetaObject::invokeMethod(scaling, "activated", Q_ARG(int, 1));
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.1);
        QMetaObject::invokeMethod(scaling, "activated", Q_ARG(int, 2));   // #402
        QVERIFY(m_editor->style().value("growToFit").toBool());
        QTRY_COMPARE(scaling->property("currentIndex").toInt(), 2);

        QQuickItem *opacity = themeItem("boxOpacitySlider");
        QVERIFY(opacity);
        opacity->setProperty("value", 0.4);
        QMetaObject::invokeMethod(opacity, "moved");
        QCOMPARE(m_editor->style().value("opacity").toDouble(), 0.4);

        // The letter spacing control is in a popup. Once the popup opens, the test finds it in the window's overlay.
        openTab(2);
        click(themeItem("typographySettingsButton"));
        QQuickItem *spacing = nullptr;
        QTRY_VERIFY((spacing = findItem(m_window->contentItem(), "letterSpacingStepper")));
        QMetaObject::invokeMethod(spacing, "valueEdited", Q_ARG(double, 0.1));
        QCOMPARE(m_editor->style().value("letterSpacing").toDouble(), 0.1);
    }

    // The stage draws a fill behind the whole box and never grows text, so a stage template offers neither
    // choice (#402). A style pasted from a lyrics template can still contain both.
    void aStageTemplateOffersNoLineFillOrGrowth()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        m_editor->setStyle(map("{'growToFit': true, 'fill': {'enabled': true, 'lines': true}}"));
        openTab(1);
        click(scrolledTo(themeItem("fillSectionHeader")));
        QTRY_VERIFY(themeItem("fillEnabledCheck")->isVisible());
        QVERIFY(!themeItem("fillLinesControl")->isVisible());
        openTab(2);
        QCOMPARE(themeItem("textScalingChoice")->property("count").toInt(), 2);
        QCOMPARE(themeItem("textScalingChoice")->property("currentIndex").toInt(), 0);
    }

    // The List row shows only for a box that can draw markers (#600), and the Scroll row shows for the same boxes (#599).
    void theListRowFollowsTheSelectedBox()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        openTab(2);
        QVERIFY(themeItem("listRow")->isVisible());
        QCOMPARE(themeItem("scrollRow")->isVisible(), true);
        m_editor->create("Readings", "scripture");
        QTRY_VERIFY(!themeItem("listRow")->isVisible());
        QCOMPARE(themeItem("scrollRow")->isVisible(), false);
        m_editor->addRegion("fixed_text");
        QTRY_VERIFY(themeItem("listRow")->isVisible());
        QCOMPARE(themeItem("scrollRow")->isVisible(), true);
        m_editor->create("Band", "stage");
        QTRY_VERIFY(!themeItem("listRow")->isVisible());
        QCOMPARE(themeItem("scrollRow")->isVisible(), false);
        openTab(0);
        QTRY_VERIFY(themeItem("templateSize")->isVisible());   // a stage template's own rows (#437)
        QVERIFY(themeItem("stageBackgroundSwatch")->isVisible());
    }

    // Escape mid-drag puts the frame back and leaves the template as it was.
    void escapeCancelsAThemeFrameDrag()
    {
        QVERIFY(openThemeMode());   // Main has app-wide Esc shortcuts, which come first
        createLaidOut("Ours");
        QVERIFY(m_editor->flush());
        auto *frame = themeItem("regionFrame");
        QVERIFY(frame);
        QTRY_VERIFY(frame->width() > 0);
        const QRectF before = QRectF(frame->position(), frame->size());
        const QVariantMap styleBefore = m_editor->style();
        auto *fieldX = themeItem("boxStepper_x");
        QVERIFY(fieldX);
        const double xBefore = fieldX->property("value").toDouble();

        QSignalSpy changed(m_editor, &TemplateEditor::templateChanged);
        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-40, 20);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window, from + QPoint(-20, 10));
        QTest::mouseMove(m_window, to);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(fieldX->property("value").toDouble() < xBefore);   // the X field follows the drag
        QTest::keyClick(m_window, Qt::Key_Escape);
        QVERIFY(!frame->property("dragging").toBool());
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("theme"));
        QCOMPARE(QRectF(frame->position(), frame->size()), before);
        QCOMPARE(fieldX->property("value").toDouble(), xBefore);
        QTest::mouseMove(m_window, to + QPoint(-10, 0));   // still held: stays cancelled
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_editor->style(), styleBefore);
        QCOMPARE(QRectF(frame->position(), frame->size()), before);
    }

    // The lyrics preview draws only the main region, so dragging another one doesn't move it.
    void draggingAnotherLyricsRegionLeavesTheLyricsWhereTheyAre()
    {
        QVERIFY(openThemeView());
        createLaidOut("Ours");
        QVERIFY(m_editor->flush());
        Template t = m_templates->templates().value(QUuid::fromString(m_editor->templateId()));
        TextRegion extra = t.regions[0];
        extra.id = QStringLiteral("extra");
        extra.name = QStringLiteral("Extra");
        extra.style.frame = QRectF(0.1, 0.1, 0.3, 0.2);
        t.regions << extra;
        QVERIFY(m_templates->save(t).ok);
        QTRY_COMPARE(m_editor->regions().size(), 2);
        m_editor->selectRegion("extra");
        auto *frame = themeItem("regionFrame");
        auto *lyrics = themeItem("lyricsA");
        QVERIFY(frame && lyrics);
        QTRY_VERIFY(frame->width() > 0 && lyrics->width() > 0);
        const QPointF lyricsAt = lyrics->mapToScene(QPointF(0, 0));

        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window, from + QPoint(20, 10));
        QTest::mouseMove(m_window, from + QPoint(40, 20));
        QTRY_VERIFY(frame->property("dragging").toBool());
        QCOMPARE(lyrics->mapToScene(QPointF(0, 0)), lyricsAt);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, from + QPoint(40, 20));
    }

    void theSampleTextFieldKeepsItsPlaceWhateverItHolds()
    {
        QVERIFY(openThemeView());
        auto *frame = themeItem("sampleTextFrame");
        auto *scroll = themeItem("sampleTextScroll");
        auto *sample = themeItem("sampleText");
        auto *longLines = themeItem("longLinesButton");
        auto *name = themeItem("templateName");
        QVERIFY(frame && scroll && sample && longLines && name);
        QVERIFY(!frame->isVisible());   // the drawer starts closed
        click(themeItem("sampleTextToggle"));
        QTRY_VERIFY(frame->isVisible());
        // A grab runs the layouts' polish, so every geometry read below is settled. The frame is
        // measured, not the text inside it, which moves when it scrolls.
        const auto place = [&] {
            m_window->grabWindow();
            return QRectF(frame->mapToScene(QPointF(0, 0)), frame->size());
        };
        const QRectF before = place();
        const qreal nameRight = name->mapToScene(QPointF(name->width(), 0)).x();
        QVERIFY(before.width() > 100 && before.height() > 40);

        sample->setProperty("text", QString());
        QCOMPARE(place(), before);

        sample->forceActiveFocus();
        QVERIFY(sample->hasActiveFocus());
        for (const QChar c : QStringLiteral("Amazing grace"))
            QTest::keyClick(m_window, c.toLatin1());
        QCOMPARE(sample->property("text").toString(), QStringLiteral("Amazing grace"));
        QCOMPARE(m_editor->sampleText(), QStringLiteral("Amazing grace"));   // what the preview shows
        QCOMPARE(place(), before);

        sample->setProperty("text", QStringLiteral("How sweet the sound ").repeated(40));
        QCOMPARE(place(), before);
        sample->setProperty("text", QString(600, QLatin1Char('w')));   // one word, no break
        QCOMPARE(place(), before);

        QTest::mouseClick(m_window, Qt::LeftButton, {}, longLines->mapToScene(QPointF(10, 10)).toPoint());
        QVERIFY(sample->property("text").toString().endsWith(QStringLiteral("as long as life endures")));
        QCOMPARE(place(), before);
        QCOMPARE(name->mapToScene(QPointF(name->width(), 0)).x(), nameRight);

        // The last line is below the frame until the field scrolls to it.
        const auto lastLineInFrame = [&] {
            m_window->grabWindow();
            QRectF cursor;
            QMetaObject::invokeMethod(sample, "positionToRectangle", Q_RETURN_ARG(QRectF, cursor),
                                      Q_ARG(int, sample->property("length").toInt()));
            return place().contains(sample->mapRectToScene(cursor));
        };
        QVERIFY(!lastLineInFrame());
        auto *flickable = scroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(flickable);
        flickable->setProperty("contentY", flickable->property("contentHeight").toReal() - flickable->height());
        QVERIFY(lastLineInFrame());

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            m_window->grabWindow().save(dir + "/template-editor-sample.png");
    }

    // The right rail's Templates… button opens Theme mode.
    void theRailsTemplatesButtonOpensThemeMode()
    {
        QVERIFY(openOperatorWindow());
        auto *button = m_window->findChild<QQuickItem *>("templatesButton");
        QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("theme"));
    }

    // Edit Stage… (#559) opens Theme mode on the stage output's template. It does this from Show and
    // from another template in Theme mode. The list scrolls to the stage output's template.
    void theEditStageButtonOpensTheStageTemplate()
    {
        makeStageTemplates();
        // The template is in the middle of the list, so scrolling to the end doesn't bring it into view.
        const QString chosen = m_templates->stageEntries().value(17).toMap().value("id").toString();
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        stage->choose(chosen);
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        QVERIFY(openOperatorWindow());
        auto *button = findItem(m_window->contentItem(), "toolbarEditStageButton");
        QVERIFY(button);

        m_window->resize(1100, 640);   // while Theme mode's panes are hidden
        QTRY_COMPARE(m_window->contentItem()->height(), 640.0);
        click(button);
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("theme"));
        QCOMPARE(m_editor->templateId(), chosen);
        QTRY_VERIFY(inTemplateList("stageTemplate_" + chosen));
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            m_window->grabWindow().save(dir + "/edit-stage.png");

        m_editor->select(idText(builtInLyricsTemplateId()));
        m_editor->setKindOpen("stage", false);
        stage->choose({});
        click(button);
        QCOMPARE(m_editor->templateId(), idText(builtInStageTemplateId()));
        QTRY_VERIFY(inTemplateList("stageTemplate_" + idText(builtInStageTemplateId())));
    }

    // The list scrolls by the pane's height as it is now, not as it was when Theme mode last showed (#559).
    void theEditStageButtonScrollsByThePanesHeightNow()
    {
        makeStageTemplates();
        const auto stageId = [&](int i) { return m_templates->stageEntries().value(i).toMap().value("id").toString(); };
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        QVERIFY(openOperatorWindow());
        auto *button = findItem(m_window->contentItem(), "toolbarEditStageButton");
        QVERIFY(button);

        // The first visit. The section's header fits above a row near the top of the list.
        stage->choose(stageId(5));
        click(button);
        QTRY_VERIFY(inTemplateList("stageTemplate_" + stageId(5)));
        QTRY_VERIFY(inTemplateList("stageTemplateHeader"));

        // Already on that template, with the list scrolled away from it.
        themeItem("templateSections")->setProperty("contentY", 480);
        QTRY_VERIFY(!inTemplateList("stageTemplate_" + stageId(5)));
        click(button);
        QTRY_VERIFY(inTemplateList("stageTemplate_" + stageId(5)));

        // The window gets shorter while Theme mode is hidden.
        QVERIFY(QMetaObject::invokeMethod(m_window, "setMode", Q_ARG(QString, "show")));
        m_window->resize(1100, 640);
        QTRY_COMPARE(m_window->contentItem()->height(), 640.0);
        m_window->grabWindow();
        stage->choose(stageId(17));
        click(button);
        QTRY_VERIFY(inTemplateList("stageTemplate_" + stageId(17)));
    }

    // The delete confirmation takes the keys, like any dialog.
    void theDeleteConfirmationTakesTheKeys()
    {
        QVERIFY(openThemeMode());
        auto *remove = themeItem("deleteTemplateButton");
        auto *confirm = m_window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(remove && confirm);
        QVERIFY(!remove->isEnabled());   // the built-in
        m_editor->create("Ours");
        QVERIFY(remove->isEnabled());
        QVERIFY(m_window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY(m_window->property("dialogOpen").toBool());
        QVERIFY(!m_window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
        QTRY_VERIFY(m_window->property("keysEnabled").toBool());
    }

    // The New, row, Duplicate and Delete controls in each kind's section call the editor (#363, #385, #509).
    void eachSectionMakesPicksCopiesAndDeletesItsTemplates_data()
    {
        QTest::addColumn<QString>("prefix");   // of the section's row names
        QTest::addColumn<QString>("infix");    // of its button names
        QTest::addColumn<QString>("newName");
        QTest::addColumn<QUuid>("builtInId");
        QTest::addColumn<QString>("copyName");
        QTest::addColumn<QString>("deleteNote");
        QTest::newRow("lyrics") << "template" << "" << "New template" << builtInLyricsTemplateId() << "Lyrics copy" << "Songs";
        QTest::newRow("scripture") << "scriptureTemplate" << "Scripture" << "New scripture template" << builtInSideBySideScriptureTemplateId()
                                   << "Scripture side by side copy" << "Readings";
        QTest::newRow("title") << "titleTemplate" << "Title" << "New title template" << builtInTitleTemplateId() << "Title copy" << "Text items";
        QTest::newRow("lower_third") << "lowerThirdTemplate" << "LowerThird" << "New lower third" << builtInLowerThirdTemplateId()
                                     << "Lower Third copy" << "Items";
        QTest::newRow("stage") << "stageTemplate" << "Stage" << "New stage layout" << builtInStageTemplateId() << "Default copy" << "stage display";
    }

    void eachSectionMakesPicksCopiesAndDeletesItsTemplates()
    {
        QFETCH(QString, prefix);
        QFETCH(QString, infix);
        QFETCH(QString, newName);
        QFETCH(QUuid, builtInId);
        QFETCH(QString, copyName);
        QFETCH(QString, deleteNote);
        const QString kind = QTest::currentDataTag();
        QVERIFY(openThemeView());
        auto *create = themeItem("new" + infix + "TemplateButton");
        auto *duplicate = themeItem("duplicate" + infix + "TemplateButton");
        auto *remove = themeItem("delete" + infix + "TemplateButton");
        auto *confirm = m_window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(create && duplicate && remove && confirm);
        m_editor->select(idText(kind == "lyrics" ? builtInTitleTemplateId() : builtInLyricsTemplateId()));
        QVERIFY(!duplicate->isEnabled());   // a template of another kind is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(m_editor->kind(), kind);
        QCOMPARE(m_editor->name(), newName);
        const QString made = m_editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !m_editor->builtIn());

        // The built-in template's row is in this section and no other.
        QQuickItem *builtIn = nullptr;
        for (const QString &other : {"template", "scriptureTemplate", "titleTemplate", "lowerThirdTemplate", "stageTemplate"}) {
            QQuickItem *row = themeItem(other + "_" + idText(builtInId));
            QVERIFY2((row != nullptr) == (other == prefix), qPrintable(other));
            if (row)
                builtIn = row;
        }
        click(builtIn);
        QCOMPARE(m_editor->templateId(), idText(builtInId));
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(m_editor->name(), copyName);
        QCOMPARE(m_editor->kind(), kind);
        const QString copy = m_editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY2(confirm->property("message").toString().contains(deleteNote),
                 qPrintable(confirm->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(m_editor->kind(), kind);
    }

    // A lower third hides the full-screen background controls (#385). Its "Show on" combo box sets
    // the outputs it shows on (#387).
    void aLowerThirdHidesTheBackgroundAndPicksItsOutputs()
    {
        QVERIFY(openThemeView());
        m_editor->create("Name", "lower_third");
        QVERIFY(!themeItem("templateBackground")->isVisible());
        QVERIFY(!themeItem("backgroundTransition")->isVisible());
        auto *routeCombo = themeItem("lowerThirdRoute");
        QVERIFY(routeCombo && routeCombo->isVisible());
        routeCombo->setProperty("currentIndex", 2);   // Livestream only
        QMetaObject::invokeMethod(routeCombo, "activated", Q_ARG(int, 2));
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("livestream"));
    }

    // While a Theme combo box's popup is open, Main's app-wide keys are blocked. Cmd+1 doesn't
    // leave Theme, and Esc closes the popup (#457).
    void everyThemeComboBoxHoldsTheAppKeys()
    {
        QVERIFY(openThemeMode());
        QQuickItem *view = findItem(m_window->contentItem(), QStringLiteral("themeView"));
        QVERIFY(view);
        QList<QQuickItem *> seen;
        for (int tab = 0; tab < 4; ++tab) {
            if (tab == 3)   // a stage box's Box tab has a source to choose
                m_editor->create("Band", "stage");
            openTab(tab == 3 ? 1 : tab);
            for (QQuickItem *combo : visibleComboBoxes(view)) {
                const QString failure = popupHoldsModeKeys(m_window, combo->property("popup").value<QObject *>(), "theme");
                QVERIFY2(failure.isEmpty(), qPrintable(itemName(combo) + ": " + failure));
                seen << combo;
            }
        }
        for (const char *name : {"fontFamily", "transitionKind", "creditSlides", "regionSource"})
            QVERIFY2(seen.contains(themeItem(name)), name);
        QTest::keyClick(m_window, Qt::Key_1, Qt::ControlModifier);   // works again once they close
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("show"));
    }

    // Leaving Theme saves the edit at once, not when the save timer would have.
    void leavingThemeModeSavesTheEdit()
    {
        QVERIFY(openThemeMode());
        const QString id = m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(QMetaObject::invokeMethod(m_window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("show"));
        QCOMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));
    }

    // The mode still changes while another program holds the library. The edit saves once the library
    // is free. tst_templateeditor checks that the refused save doesn't wait.
    void leavingThemeModeWorksWhileTheLibraryIsBusy()
    {
        QVERIFY(openThemeMode());
        const QString id = m_editor->create("Ours");
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(QMetaObject::invokeMethod(m_window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("show"));
        QCOMPARE(styleOf(id).color, QStringLiteral("#ffffff"));
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));
    }

    // Quitting while the library stays busy destroys the engine and the editor. The last save
    // waits, then logs that the edit was lost.
    void anEditThatCantBeSavedAtCloseIsLogged()
    {
        QVERIFY(openThemeMode());
        m_editor->create("Ours");
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        m_window->close();
        // The log must not say "the library isn't open". That would mean the library was destroyed
        // before the editor.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Ours.*not saved: .*database is locked"));
        m_engine.reset();
    }

    // Closing the window saves the edit and a name still being typed.
    void closingTheWindowSavesTheEditAndTheNameBeingTyped()
    {
        QVERIFY(openThemeMode());
        auto *name = themeItem("templateName");
        QVERIFY(name);
        const QString id = m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(m_window, c.toLatin1());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));

        // Closing quits the app; a test has nothing to quit.
        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        m_window->close();
        const Template saved = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(saved.name, QStringLiteral("Ours Christmas"));
        QCOMPARE(saved.regions.value(0).style.color, QStringLiteral("#ffcc00"));
    }

    // #265: the picked template's row has the sidebar's 2px accent bar, and a disabled row is muted.
    void thePickedTemplateRowHasTheAccentBar()
    {
        QVERIFY(openThemeView());
        const QString other = m_editor->create("Other");
        const QString ours = m_editor->create("Ours");
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");

        QQuickItem *picked = nullptr, *rest = nullptr;
        QTRY_VERIFY((picked = themeItem("template_" + ours)) && (rest = themeItem("template_" + other)));
        QQuickItem *bar = findItem(picked, "edgeBar");
        QTRY_VERIFY(bar && bar->isVisible());
        QCOMPARE(bar->width(), 2.0);
        QCOMPARE(bar->property("color").value<QColor>(), theme->property("accent").value<QColor>());
        QVERIFY(!findItem(rest, "edgeBar")->isVisible());

        rest->setEnabled(false);
        QCOMPARE(rest->opacity(), theme->property("disabledOpacity").toReal());
    }

    // Picking another template in the list saves the edit and a name still being typed first.
    void pickingAnotherTemplateSavesTheEditFirst()
    {
        QVERIFY(openThemeView());
        auto *name = themeItem("templateName");
        QVERIFY(name);
        const QString other = m_editor->create("Other");
        const QString ours = m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(m_window, c.toLatin1());

        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = themeItem("template_" + other)));
        QTest::mouseClick(m_window, Qt::LeftButton, {}, entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint());
        QCOMPARE(m_editor->templateId(), other);
        const Template saved = m_templates->templates().value(QUuid::fromString(ours));
        QCOMPARE(saved.name, QStringLiteral("Ours Christmas"));
        QCOMPARE(saved.regions.value(0).style.color, QStringLiteral("#ffcc00"));
        // Out of the field, so the next key doesn't rename the template just picked.
        QVERIFY(!name->hasActiveFocus());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Other"));
    }

    // New and Duplicate save a name still being typed before they move to the new template.
    void duplicatingSavesTheNameBeingTyped()
    {
        QVERIFY(openThemeView());
        auto *name = themeItem("templateName");
        auto *duplicate = themeItem("duplicateTemplateButton");
        auto *create = themeItem("newTemplateButton");
        QVERIFY(name && duplicate && create);
        const QString ours = m_editor->create("Ours");
        const auto typeAfterTheName = [&](const QString &suffix) {
            name->forceActiveFocus();
            QTRY_VERIFY(name->hasActiveFocus());
            QTest::keyClick(m_window, Qt::Key_End);
            for (const QChar c : suffix)
                QTest::keyClick(m_window, c.toLatin1());
        };
        const auto clickOn = [&](QQuickItem *item) {
            QTest::mouseClick(m_window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        };

        typeAfterTheName(" Christmas");
        clickOn(duplicate);
        QCOMPARE(m_templates->templates().value(QUuid::fromString(ours)).name, QStringLiteral("Ours Christmas"));
        QCOMPARE(m_editor->name(), QStringLiteral("Ours Christmas copy"));
        QVERIFY(!name->hasActiveFocus());

        const QString copy = m_editor->templateId();
        typeAfterTheName(" Eve");
        clickOn(create);
        QCOMPARE(m_templates->templates().value(QUuid::fromString(copy)).name, QStringLiteral("Ours Christmas copy Eve"));
        QVERIFY(!name->hasActiveFocus());
    }

    // An edit made while the name is being typed (a drag, a colour, the save that follows)
    // doesn't put the old name back in the field.
    void editingTheStyleKeepsTheNameBeingTyped()
    {
        QVERIFY(openThemeView());
        auto *name = themeItem("templateName");
        QVERIFY(name);
        const QString id = m_editor->create("Ours");
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(m_window, c.toLatin1());

        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));   // saved, and the library re-read
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));

        QVERIFY(QMetaObject::invokeMethod(themeItem("themeView"), "commitPending"));
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).name, QStringLiteral("Ours Christmas"));
    }

    // A number being typed survives a style save landing meanwhile, and is saved on leaving.
    void aFadeLengthBeingTypedSurvivesASaveAndIsKept()
    {
        QVERIFY(openThemeView());
        auto *background = themeItem("backgroundTransition");
        QVERIFY(background);
        const QString id = m_editor->create("Ours");
        m_editor->setTransition("background", {{"kind", "fade"}});
        QQuickItem *input = typeInto(findItem(background, "transitionMs"), "1250");
        QVERIFY(input);

        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));   // saved, and the library re-read
        QCOMPARE(input->property("text").toString(), QStringLiteral("1250"));

        QVERIFY(QMetaObject::invokeMethod(themeItem("themeView"), "commitPending"));
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).transitions.background.ms, 1250);
    }

    // #161: a stage template picked in the list is edited on a stage-shaped canvas: one frame
    // per box, a click on a box selects it, and Add box adds one.
    void aStageTemplateIsEditedOnItsOwnCanvas()
    {
        QVERIFY(openThemeView());
        const QString band = m_editor->create("Band", "stage");
        m_editor->create("Ours");
        QVERIFY(!themeItem("template_" + band));   // not among the lyrics

        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = themeItem("stageTemplate_" + band)));
        QVERIFY(entry->isEnabled());
        click(entry);
        QCOMPARE(m_editor->templateId(), band);
        auto *preview = themeItem("stageTemplatePreview");
        QVERIFY(preview);
        QTRY_VERIFY(preview->isVisible());
        QTRY_COMPARE(findItem(preview, "stageText_current")->property("text").toString(), m_editor->sampleText());

        // Default's first box is selected; another box is a click away.
        QVERIFY(themeItem("regionFrame"));
        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = themeItem("stageBox_title")));
        click(title);
        QCOMPARE(m_editor->regionId(), QStringLiteral("title"));

        // One press on a box that isn't selected selects it and drags it.
        auto *clock = themeItem("stageBox_clock");
        auto *canvas = themeItem("templatePreview");
        QVERIFY(clock && canvas);
        const QPoint from = clock->mapToScene(QPointF(clock->width() / 2, clock->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-int(canvas->width() / 10), int(canvas->height() / 10));
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));
        const QRectF moved = m_editor->regions()[2].toMap().value("style").value<RegionStyle>().frame;
        const QRectF before = builtInStageTemplate().region("clock")->style.frame;
        QVERIFY2(qAbs(moved.x() - (before.x() - 0.1)) < 0.01 && qAbs(moved.y() - (before.y() + 0.1)) < 0.01,
                 qPrintable(QStringLiteral("%1, %2").arg(moved.x()).arg(moved.y())));

        auto *add = themeItem("addBox");
        QVERIFY(add);
        QCOMPARE(add->property("tooltipText").toString(), QStringLiteral("Add box"));
        click(add);
        QQuickItem *notes = nullptr;
        QTRY_VERIFY((notes = findItem(m_window->contentItem(), "addStageBox_notes")) && notes->isVisible());
        click(notes);
        QTRY_COMPARE(m_editor->regionId(), QStringLiteral("notes"));
        QCOMPARE(m_editor->regions().size(), builtInStageTemplate().regions.size() + 1);
        QVERIFY(themeItem("stageBox_notes"));

        auto *remove = themeItem("removeBox");
        QVERIFY(remove && remove->isEnabled());
        click(remove);
        QCOMPARE(m_editor->regions().size(), builtInStageTemplate().regions.size());
        click(themeItem("stageBox_clock"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));
        QTest::keyClick(m_window, Qt::Key_Delete);   // as the trash button (#553)
        QCOMPARE(m_editor->regions().size(), builtInStageTemplate().regions.size() - 1);
        QVERIFY(!themeItem("stageBox_clock"));

        // A lyrics template goes back to the lyrics preview with its one frame.
        click(themeItem("template_" + idText(builtInLyricsTemplateId())));
        QCOMPARE(m_editor->kind(), QStringLiteral("lyrics"));
        QTRY_VERIFY(!themeItem("stageTemplatePreview"));
        QVERIFY(themeItem("canvasSafeAreaGuide"));
        QVERIFY(!themeItem("regionSource")->isVisible());

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            click(themeItem("stageTemplate_" + band));
            QTest::qWait(300);
            m_window->grabWindow().save(dir + "/stage-template-editor.png");
        }
    }

    // In a stage template's Objects list, a click selects a box, the eye button hides it, a
    // double-click renames it, and a drag moves it (#522).
    void theStageObjectsListReachesTheEditor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        QQuickItem *objects = nullptr;
        QTRY_VERIFY((objects = themeItem("templateObjects")) && objects->isVisible());

        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = themeItem("templateObject_title")));
        click(title);
        QCOMPARE(m_editor->regionId(), QStringLiteral("title"));

        // Once the box is hidden, the stage preview doesn't draw it, and its caption says it's hidden.
        click(themeItem("templateObjectVisibility_clock"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));
        QTRY_VERIFY(!findItem(themeItem("stageTemplatePreview"), "stageText_clock"));
        QVERIFY(themeItem("stageCaption_clock")->property("text").toString().endsWith("hidden"));
        click(themeItem("templateObjectVisibility_clock"));
        QTRY_VERIFY(findItem(themeItem("stageTemplatePreview"), "stageText_clock"));

        title = themeItem("templateObject_title");
        QTest::mouseDClick(m_window, Qt::LeftButton, {}, title->mapToScene(QPointF(20, title->height() / 2)).toPoint());
        QQuickItem *rename = nullptr;
        QTRY_VERIFY((rename = themeItem("templateObjectRename_title")) && rename->hasActiveFocus());
        for (const QChar c : QStringLiteral("Song"))
            QTest::keyClick(m_window, c.toLatin1());
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_COMPARE(m_editor->regionName(), QStringLiteral("Song"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("title"));

        // A rename open while an undo from the menu bar reorders the rows is saved to the box
        // that was double-clicked, not the one that moves into its row.
        m_editor->selectRegion("clock");
        m_editor->moveRegion(-1);
        QCOMPARE(regionIds(*m_editor), (QStringList{"group", "clock", "title", "timer", "current", "next", "message"}));
        QQuickItem *clockRow = nullptr;
        QTRY_VERIFY((clockRow = themeItem("templateObject_clock")));
        QTest::mouseDClick(m_window, Qt::LeftButton, {}, clockRow->mapToScene(QPointF(20, clockRow->height() / 2)).toPoint());
        QTRY_VERIFY((rename = themeItem("templateObjectRename_clock")) && rename->hasActiveFocus());
        for (const QChar c : QStringLiteral("Time"))
            QTest::keyClick(m_window, c.toLatin1());
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor), (QStringList{"group", "title", "clock", "timer", "current", "next", "message"}));
        auto nameOf = [this](const QString &id) {
            for (const QVariant &r : m_editor->regions()) {
                if (r.toMap().value("id") == id)
                    return r.toMap().value("name").toString();
            }
            return QString();
        };
        QTRY_COMPARE(nameOf("clock"), QStringLiteral("Time"));
        QCOMPARE(nameOf("title"), QStringLiteral("Song"));

        // After a drag up one row, "current" no longer draws over the timer box.
        QCOMPARE(regionIds(*m_editor), (QStringList{"group", "title", "clock", "timer", "current", "next", "message"}));
        QQuickItem *current = themeItem("templateObject_current");
        QVERIFY(current);
        const QPoint from = current->mapToScene(QPointF(30, current->height() / 2)).toPoint();
        const QPoint to = from - QPoint(0, int(current->height()));
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QTRY_COMPARE(regionIds(*m_editor), (QStringList{"group", "title", "clock", "current", "timer", "next", "message"}));
        QCOMPARE(m_editor->regionId(), QStringLiteral("current"));
    }

    // In an Objects list long enough to scroll, a row drag still moves the box, not the list (#522).
    void aRowDragReordersALongObjectsList()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        for (int i = 0; i < 5; ++i)
            m_editor->addRegion("fixed_text");
        QCOMPARE(m_editor->regions().size(), builtInStageTemplate().regions.size() + 5);
        QQuickItem *list = nullptr;
        QTRY_VERIFY((list = themeItem("templateObjectsList")) && list->height() > 0);
        m_window->grabWindow();
        QVERIFY2(list->property("contentHeight").toReal() > list->height(), "the list doesn't scroll");
        QCOMPARE(list->property("contentY").toReal(), 0.0);

        const QStringList before = regionIds(*m_editor);
        QQuickItem *title = themeItem("templateObject_title");
        QVERIFY(title);
        const QPoint from = title->mapToScene(QPointF(30, title->height() / 2)).toPoint();
        const QPoint to = from + QPoint(0, int(title->height()));
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QStringList expected = before;
        expected.move(1, 2);
        QTRY_COMPARE(regionIds(*m_editor), expected);
        QCOMPARE(list->property("contentY").toReal(), 0.0);
    }

    // A group pill sets its own text color and has no outline, so a note explaining why replaces
    // those controls (#519).
    void aPillBoxShowsWhyItHasNoTextColor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        openTab(2);
        m_editor->selectRegion("group");
        QQuickItem *note = nullptr;
        QTRY_VERIFY((note = themeItem("textColorNote")) && note->isVisible());
        QVERIFY(!themeItem("textColorRow")->isVisible());
        QVERIFY(!themeItem("outlineSectionHeader")->isVisible());

        m_editor->selectRegion("title");
        QTRY_VERIFY(themeItem("textColorRow")->isVisible());
        QVERIFY(themeItem("outlineSectionHeader")->isVisible());
        QVERIFY(!note->isVisible());
    }

    // A box at the screen's edge keeps its handles and caption visible on the pasteboard (#522).
    // A stage template shows the safe area that the align buttons use, and the user can set it.
    void theStageCanvasShowsItsEdgesAndSafeArea()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        m_editor->selectRegion("group");
        m_editor->setStyle(map("{'frame': {'x': 0, 'y': 0}}"));
        QVERIFY(m_editor->warnings().isEmpty());

        auto *pasteboard = themeItem("canvasViewport");
        auto *screen = themeItem("templatePreview");
        QQuickItem *handle = nullptr;
        QTRY_VERIFY((handle = findItem(themeItem("regionFrame"), "handle_nw")));
        m_window->grabWindow();
        QVERIFY(!sceneRect(screen).contains(sceneRect(handle)));
        QVERIFY(sceneRect(pasteboard).contains(sceneRect(handle)));
        auto *caption = themeItem("stageCaption_group");
        QVERIFY(caption);
        QVERIFY(sceneRect(caption).bottom() <= sceneRect(screen).top() + 0.5);
        QVERIFY(sceneRect(pasteboard).contains(sceneRect(caption)));

        // A hidden box's outline and caption draw over the stage's opaque background, and a press
        // where no shown box covers it selects it.
        m_editor->selectRegion("clock");
        m_editor->setRegionHidden(true);
        m_editor->selectRegion("title");
        QQuickItem *clock = nullptr;
        QTRY_VERIFY((clock = themeItem("stageBox_clock")) && clock->property("hidden").toBool());
        QQuickItem *preview = themeItem("stageTemplatePreview");
        QVERIFY2(drawnOver(clock, preview), "a hidden box is drawn under the stage preview");
        click(clock);
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));

        // The guide draws on top of the stage's opaque background, not under it.
        auto *guide = themeItem("canvasSafeAreaGuide");
        QVERIFY(guide && guide->isVisible());
        QVERIFY2(drawnOver(guide, preview), "the safe-area guide is drawn under the stage preview");
        openTab(0);
        QQuickItem *sides = scrolledTo(themeItem("safeAreaX"));
        QVERIFY(sides && sides->isVisible());
        QVERIFY(typeInto(sides, "5"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_COMPARE(m_editor->safeAreaX(), 0.05);
    }

    // Theme mode's box controls add, name, move and delete a lyrics template's text boxes (#397).
    // A stage box's source and clock controls stay hidden.
    void aLyricsTemplatesBoxControlsReachTheEditor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");

        QQuickItem *add = nullptr;
        QTRY_VERIFY((add = themeItem("addBox")) && add->isVisible());
        QCOMPARE(add->property("tooltipText").toString(), QStringLiteral("Add text box"));
        QVERIFY(!themeItem("regionSource")->isVisible());
        auto *remove = themeItem("removeBox");
        QVERIFY(remove && !remove->isEnabled());   // "main" stays
        click(add);
        QTRY_COMPARE(m_editor->regionId(), QStringLiteral("text"));
        QTRY_VERIFY(remove->isEnabled());

        auto *text = themeItem("fixedText");
        QTRY_VERIFY(text->isVisible());   // adding a box opens the Box tab
        text->setProperty("text", "Sing along");
        QVERIFY(QMetaObject::invokeMethod(text, "textEdited"));
        QCOMPARE(m_editor->fixedText(), QStringLiteral("Sing along"));

        // A name being typed survives the last edit's save, and a button commits it.
        auto *name = themeItem("regionName");
        QVERIFY(name);
        QCOMPARE(name->property("text").toString(), QStringLiteral("Text"));
        name->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        for (const char c : QByteArray("Label"))
            QTest::keyClick(m_window, c);
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Label"));

        auto *up = themeItem("moveBoxUp");
        auto *down = themeItem("moveBoxDown");
        QVERIFY(up && down);
        QTRY_VERIFY(up->isEnabled() && !down->isEnabled());
        click(up);
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main"}));
        QCOMPARE(m_editor->regionName(), QStringLiteral("Label"));
        QTRY_VERIFY(down->isEnabled() && !up->isEnabled());
        click(down);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));

        // Picking another box commits the name being typed to the box it was typed for.
        name->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        for (const char c : QByteArray("Footer"))
            QTest::keyClick(m_window, c);
        auto *panel = themeItem("textStylePanel");
        QVERIFY(panel);
        QVERIFY(QMetaObject::invokeMethod(panel, "regionChosen", Q_ARG(QString, "main")));
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
        QCOMPARE(m_editor->regions().last().toMap().value("name").toString(), QStringLiteral("Footer"));
        QTRY_COMPARE(name->property("text").toString(), QStringLiteral("Lyrics"));
        m_editor->selectRegion("text");

        click(remove);
        QCOMPARE(regionIds(*m_editor), QStringList{"main"});
    }

    // Edit Stage… (#559) picks the template, not a box, even if it was selected already with a box the
    // user picked earlier.
    void theEditStageButtonDisarmsTheDeleteKey()
    {
        QVERIFY(openThemeMode());
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        stage->choose(m_editor->create("Band", "stage"));
        m_editor->addRegion("clock");
        const QStringList boxes = regionIds(*m_editor);
        m_window->grabWindow();
        click(themeItem("regionFrame"));
        QVERIFY(themeItem("themeView")->property("boxArmed").toBool());

        QVERIFY(QMetaObject::invokeMethod(m_window, "setMode", Q_ARG(QString, "show")));
        click(findItem(m_window->contentItem(), "toolbarEditStageButton"));
        QTest::keyClick(m_window, Qt::Key_Backspace);
        QCOMPARE(regionIds(*m_editor), boxes);
    }

    // Delete or Backspace on the canvas removes the selected box, as the trash button does (#553).
    // The key doesn't remove a box that can't be removed. A key typed in a field goes to the field.
    void theDeleteKeyRemovesTheSelectedBox()
    {
        QVERIFY(openThemeMode());
        const QString ours = m_editor->create("Ours");
        auto *frame = themeItem("regionFrame");
        QVERIFY(frame);

        m_editor->addRegion("fixed_text");
        QTRY_COMPARE(m_editor->regionId(), QStringLiteral("text"));
        click(frame);
        QTest::keyClick(m_window, Qt::Key_Backspace);
        QCOMPARE(regionIds(*m_editor), QStringList{"main"});

        // The key can't remove "main", so it removes nothing and logs no warning.
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
        click(frame);
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), QStringList{"main"});
        QVERIFY(m_editor->warnings().isEmpty());

        m_editor->addRegion("fixed_text");
        QTRY_COMPARE(m_editor->regionId(), QStringLiteral("text"));
        openTab(1);
        auto *name = themeItem("regionName");
        QVERIFY(name);
        QTRY_VERIFY(name->isVisible());
        name->forceActiveFocus();
        QVERIFY(name->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_End);
        QTest::keyClick(m_window, Qt::Key_Delete);      // nothing after the caret
        QTest::keyClick(m_window, Qt::Key_Backspace);
        QCOMPARE(name->property("text").toString(), QStringLiteral("Tex"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));
        // When a focused control doesn't accept the key, the view receives it.
        openTab(2);
        auto *font = themeItem("fontFamily");
        QVERIFY(font);
        font->forceActiveFocus();
        QVERIFY(font->hasActiveFocus());
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));

        // The key pressed with a modifier belongs to another command and removes nothing.
        click(frame);
        QTest::keyClick(m_window, Qt::Key_Backspace, Qt::ControlModifier);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));

        // Holding the key removes only the selected box. The box selected after it stays.
        m_editor->addRegion("fixed_text");
        QTRY_COMPARE(m_editor->regions().size(), 3);
        click(frame);
        QTest::keyPress(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, {}, true);
        QCoreApplication::sendEvent(m_window, &repeat);
        QTest::keyRelease(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));
        // A second press leaves the box the removal selected: the user didn't pick it.
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));
        // A box added with the removed box's id wasn't picked either.
        m_editor->addRegion("fixed_text");
        QTRY_COMPARE(m_editor->regionId(), QStringLiteral("text2"));
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text", "text2"}));
        m_editor->removeRegion();
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));

        // Opening a template selects its first box, which the user didn't pick, so the key
        // leaves it until a box is pressed.
        m_editor->moveRegion(-1);
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main"}));
        m_editor->create("Other");
        click(themeItem("template_" + ours));
        QTRY_COMPARE(m_editor->templateId(), ours);
        QVERIFY(m_editor->regionRemovable());
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main"}));
        // The template was picked, so the key asks about the template instead (#557).
        auto *confirm = m_window->findChild<QObject *>("confirmDeleteTemplate");
        QTRY_VERIFY(confirm->property("opened").toBool());
        QCOMPARE(confirm->property("title").toString(), QStringLiteral("Delete \"Ours\"?"));
        QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
        QTRY_VERIFY(!confirm->property("visible").toBool());
        const QString builtIn = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);
        click(themeItem("template_" + builtIn));
        QTRY_COMPARE(m_editor->templateId(), builtIn);
        QTest::keyClick(m_window, Qt::Key_Delete);
        QVERIFY(!confirm->property("visible").toBool());
        QVERIFY(m_editor->setProperty("templateId", ours));
        click(themeItem("duplicateTemplateButton"));
        QTRY_VERIFY(m_editor->templateId() != ours);
        QVERIFY(m_editor->regionRemovable());
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main"}));
        click(frame);
        // The click on the open template's row comes after the one on the box, so the key asks about the template (#642).
        click(themeItem("template_" + m_editor->templateId()));
        QTest::keyClick(m_window, Qt::Key_Delete);
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main"}));
        QTRY_VERIFY(confirm->property("opened").toBool());
    }

    // Changing tabs, or opening or closing the sample text, disarms the Delete key: the user has moved
    // on from the box. Picking a box also leaves the Template tab, and that keeps the key armed.
    void aTabOrDrawerChangeDisarmsTheDeleteKey()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        const QStringList both{"main", "text"};
        QCOMPARE(regionIds(*m_editor), both);
        auto *toggle = themeItem("sampleTextToggle");
        auto *inspector = themeItem("templateInspector");
        QVERIFY(toggle && inspector);

        const auto pickThen = [&](const std::function<void()> &change) {
            click(themeItem("templateObject_text"));
            change();
            QTest::keyClick(m_window, Qt::Key_Delete);
        };
        pickThen([&] { openTab(1); });
        QCOMPARE(regionIds(*m_editor), both);
        pickThen([&] { click(toggle); });   // opens the drawer
        QCOMPARE(regionIds(*m_editor), both);
        pickThen([&] { click(toggle); });   // closes it
        QCOMPARE(regionIds(*m_editor), both);

        openTab(0);
        pickThen([&] { QCOMPARE(inspector->property("tab").toString(), QStringLiteral("box")); });
        QCOMPARE(regionIds(*m_editor), QStringList{"main"});
    }

    // The clock format controls call the editor, show only for a clock box, and update the
    // preview's clock (#394).
    void theClockControlsReachTheEditor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        openTab(1);
        m_editor->selectRegion("title");
        QQuickItem *hours = nullptr;
        QTRY_VERIFY((hours = themeItem("clockHoursChoice")));
        QVERIFY(!hours->isVisible());
        m_editor->selectRegion("clock");
        QTRY_VERIFY(hours->isVisible());

        hours->setProperty("currentIndex", 0);
        QMetaObject::invokeMethod(hours, "activated", Q_ARG(int, 0));
        QCOMPARE(m_editor->clockFormat().value("twelveHour").toBool(), true);
        auto *amPm = themeItem("clockAmPm");
        QVERIFY(amPm);
        QTRY_VERIFY(amPm->isEnabled());
        click(amPm);
        QCOMPARE(m_editor->clockFormat().value("amPm").toBool(), false);
        auto *seconds = themeItem("clockSeconds");
        QVERIFY(seconds);
        click(seconds);
        QCOMPARE(m_editor->clockFormat().value("seconds").toBool(), false);

        // 12-hour with no AM/PM and no seconds: "1:05".
        auto *preview = themeItem("stageTemplatePreview");
        QVERIFY(preview);
        static const QRegularExpression shortClock(QStringLiteral("^(1[0-2]|[1-9]):[0-5][0-9]$"));
        QTRY_VERIFY2(shortClock.match(findItem(preview, "stageText_clock")->property("text").toString()).hasMatch(),
                     qPrintable(findItem(preview, "stageText_clock")->property("text").toString()));

        hours->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(hours, "activated", Q_ARG(int, 1));
        QCOMPARE(m_editor->clockFormat().value("twelveHour").toBool(), false);
        QTRY_VERIFY(!amPm->isEnabled());   // a 24-hour clock has no AM/PM
    }

    // Edits in the background swatch and the fixed-text field update the editor. The text field shows
    // only for a fixed-text box, and the preview draws both (#395).
    void theBackgroundAndFixedTextControlsReachTheEditor()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");

        QQuickItem *swatch = nullptr;
        QTRY_VERIFY((swatch = themeItem("stageBackgroundSwatch")));
        QTRY_VERIFY(swatch->isVisible());
        auto *dialog = m_window->findChild<QObject *>("stageBackgroundDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(swatch, "clicked"));
        dialog->setProperty("selectedColor", QColor("#336699"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(m_editor->backgroundColor(), QStringLiteral("#336699"));
        auto *preview = themeItem("stageTemplatePreview");
        QVERIFY(preview);
        QTRY_COMPARE(findItem(preview, "stageBackground")->property("color").value<QColor>(), QColor("#336699"));

        openTab(1);
        m_editor->selectRegion("title");
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = themeItem("fixedText")));
        QVERIFY(!field->isVisible());
        m_editor->addRegion("fixed_text");
        QTRY_VERIFY(field->isVisible());
        QCOMPARE(field->property("text").toString(), QStringLiteral("Text"));
        field->setProperty("text", "NEXT");
        QVERIFY(QMetaObject::invokeMethod(field, "textEdited"));
        QCOMPARE(m_editor->fixedText(), QStringLiteral("NEXT"));
        QTRY_COMPARE(findItem(preview, "stageText_fixed_text")->property("text").toString(), QStringLiteral("NEXT"));
    }

    // The box for a video's time left (#563) shows a sample on the canvas, with its caption.
    void theVideoTimeLeftBoxShowsASample()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        QQuickItem *preview = nullptr;
        QTRY_VERIFY((preview = themeItem("stageTemplatePreview")));
        m_editor->addRegion("video_time_left");
        QTRY_VERIFY(findItem(preview, "stageText_video_time_left"));
        QTRY_COMPARE(findItem(preview, "stageText_video_time_left")->property("text").toString(), QStringLiteral("1:42"));
        QVERIFY(themeItem("stageCaption_video_time_left")->isVisible());
    }

    // So does the box for the live item's time (#562).
    void theItemTimeBoxShowsASample()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        QQuickItem *preview = nullptr;
        QTRY_VERIFY((preview = themeItem("stageTemplatePreview")));
        m_editor->addRegion("item_time");
        QTRY_VERIFY(findItem(preview, "stageText_item_time"));
        QTRY_COMPARE(findItem(preview, "stageText_item_time")->property("text").toString(), QStringLiteral("3:10 / 5:00"));
        QVERIFY(themeItem("stageCaption_item_time")->isVisible());
    }

    // #217 review: pressing another box takes focus out of a field first, so a value being typed
    // lands on the box it was typed for, and the next Enter can't apply it to the other box.
    void aValueBeingTypedStaysWithItsBox()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        removeMessageBox();
        QCOMPARE(m_editor->regionId(), QStringLiteral("group"));
        const QRectF nextBefore = frameOf("next");
        openTab(1);
        QVERIFY(typeInto(themeItem("boxStepper_x"), "576"));   // 30% of 1920
        click(themeItem("stageBox_next"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("next"));
        QTest::keyClick(m_window, Qt::Key_Return);
        QCOMPARE(frameOf("group").x(), 0.3);
        QCOMPARE(frameOf("next"), nextBefore);
    }

    // A stage box and its text follow a drag before the template changes, once, on release (#200).
    void aStageBoxDragPreviewsUntilRelease()
    {
        QVERIFY(openThemeView());
        createLaidOut("Band", "stage");
        QQuickItem *box = nullptr;
        QTRY_VERIFY((box = themeItem("stageBox_clock")) && box->width() > 0);
        QQuickItem *text = themeItem("stageText_clock");
        auto *canvas = themeItem("templatePreview");
        QVERIFY(text && canvas);
        const QRectF before = frameOf("clock");
        const qreal boxX = box->mapToScene(QPointF(0, 0)).x();
        const qreal textX = text->mapToScene(QPointF(0, 0)).x();

        QSignalSpy edits(m_editor, &TemplateEditor::historyChanged);
        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-int(canvas->width() / 10), 0);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 5);
        QTRY_VERIFY(box->mapToScene(QPointF(0, 0)).x() < boxX - 10);
        QVERIFY(text->mapToScene(QPointF(0, 0)).x() < textX - 10);
        QCOMPARE(edits.count(), 0);
        QCOMPARE(frameOf("clock"), before);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QCOMPARE(edits.count(), 1);   // not templateChanged: the delayed save emits that too (#527)
        QVERIFY(qAbs(frameOf("clock").x() - (before.x() - 0.1)) < 0.01);
    }

    // Choosing another box mid-drag cancels the drag: nothing moves on release.
    void choosingAnotherBoxMidDragCancelsIt()
    {
        QVERIFY(openThemeView());
        createLaidOut("Band", "stage");
        QQuickItem *box = nullptr;
        QTRY_VERIFY((box = themeItem("stageBox_next")) && box->width() > 0);
        auto *frame = themeItem("regionFrame");
        QVERIFY(frame);
        const QRectF next = frameOf("next");
        const QRectF current = frameOf("current");

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window, from + QPoint(20, 10));
        QTest::mouseMove(m_window, from + QPoint(40, 20));
        QTRY_VERIFY(frame->property("dragging").toBool());
        m_editor->selectRegion("current");
        QVERIFY(!frame->property("dragging").toBool());
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, from + QPoint(40, 20));
        QCOMPARE(frameOf("next"), next);
        QCOMPARE(frameOf("current"), current);
    }

    // #217 review: a box inside the selected one can still be picked and dragged; a press
    // goes to the smallest box under it.
    void aBoxInsideTheSelectedOneCanBePicked()
    {
        QVERIFY(openThemeView());
        m_editor->create("Band", "stage");
        removeMessageBox();
        m_editor->addRegion("notes");   // lands inside "current"
        m_editor->selectRegion("current");
        const QRectF current = frameOf("current");
        QVERIFY(current.contains(frameOf("notes")));

        QQuickItem *notes = nullptr;
        QTRY_VERIFY((notes = themeItem("stageBox_notes")));
        click(notes);
        QCOMPARE(m_editor->regionId(), QStringLiteral("notes"));

        // Back to the outer box by pressing it outside the inner one.
        auto *canvas = themeItem("templatePreview");
        QVERIFY(canvas);
        const QPoint outer = canvas->mapToScene(QPointF(canvas->width() * (current.x() + 0.05),
                                                        canvas->height() * (current.y() + 0.05))).toPoint();
        QTest::mouseClick(m_window, Qt::LeftButton, {}, outer);
        QCOMPARE(m_editor->regionId(), QStringLiteral("current"));

        // A drag starting on the inner box moves it, not the selected outer one.
        const QRectF notesBefore = frameOf("notes");
        const QPoint from = notes->mapToScene(QPointF(notes->width() / 2, notes->height() / 2)).toPoint();
        const QPoint to = from + QPoint(int(canvas->width() / 10), 0);
        QTest::mousePress(m_window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(m_window, from + (to - from) * i / 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        QCOMPARE(m_editor->regionId(), QStringLiteral("notes"));
        QCOMPARE(frameOf("current"), current);
        QVERIFY2(qAbs(frameOf("notes").x() - (notesBefore.x() + 0.1)) < 0.01,
                 qPrintable(QString::number(frameOf("notes").x())));

        // Size decides, not list order: a later, larger box over an earlier one leaves the
        // earlier one pickable.
        m_editor->setStyle(map("{'frame': {'x': 0, 'y': 0.6, 'w': 1, 'h': 0.4}}"));
        QVERIFY(frameOf("notes").contains(frameOf("next")));
        click(themeItem("stageBox_next"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("next"));
    }

    // The three panes fit the window side by side, down to its smallest width (#554). Every control
    // fits its pane (#165). The sidebar and the outputs rail are hidden to make room.
    void theLayoutFitsBetween900And1280_data()
    {
        QTest::addColumn<int>("windowWidth");
        QTest::newRow("900") << 900;
        QTest::newRow("1150") << 1150;
        QTest::newRow("1280") << 1280;
    }

    void theLayoutFitsBetween900And1280()
    {
        QFETCH(int, windowWidth);
        QVERIFY(openThemeMode());
        m_window->resize(windowWidth, 800);
        QTRY_COMPARE(m_window->width(), windowWidth);
        for (const QString &hidden : {"sidebar", "rightRail", "toggleRightRail"}) {
            auto *item = m_window->findChild<QQuickItem *>(hidden);
            QVERIFY2(item && !item->isVisible(), qPrintable(hidden));
        }
        auto *view = m_window->findChild<QQuickItem *>("themeView");
        auto *left = themeItem("templateListPane");
        auto *canvas = themeItem("templateCanvas");
        auto *right = themeItem("templateInspector");
        QVERIFY(view && left && canvas && right);
        m_editor->create("Ours");
        // The split view lays out on its own polish, after the window's resize arrives.
        QTRY_COMPARE(qRound(sceneRect(view).width()), windowWidth);
        m_window->grabWindow();   // runs the layouts' polish
        const auto placed = [&] {
            return QStringLiteral("panes at %1..%2, %3..%4, %5..%6")
                .arg(sceneRect(left).left()).arg(sceneRect(left).right()).arg(sceneRect(canvas).left())
                .arg(sceneRect(canvas).right()).arg(sceneRect(right).left()).arg(sceneRect(right).right());
        };
        QVERIFY2(sceneRect(left).right() <= sceneRect(canvas).left() && sceneRect(canvas).right() <= sceneRect(right).left()
                     && sceneRect(right).right() <= windowWidth + 0.5, qPrintable(placed()));
        QVERIFY2(canvas->width() >= 380, qPrintable(placed()));

        const auto fits = [&](QQuickItem *pane, const QStringList &names) {
            QList<QQuickItem *> items;
            for (const QString &name : names)
                items << findItem(pane, name);
            for (qsizetype i = 0; i < items.size(); ++i) {
                QVERIFY2(items[i], qPrintable(names[i]));
                const QRectF r = sceneRect(items[i]), p = sceneRect(pane);
                QVERIFY2(r.width() > 20 && r.left() >= p.left() - 0.5 && r.right() <= p.right() + 0.5,
                         qPrintable(names[i] + QStringLiteral(" at %1..%2, the pane %3..%4")
                                    .arg(r.left()).arg(r.right()).arg(p.left()).arg(p.right())));
                for (qsizetype j = 0; j < i; ++j)
                    QVERIFY2(!r.intersects(sceneRect(items[j])), qPrintable(names[i] + " overlaps " + names[j]));
            }
        };
        fits(left, {"newLowerThirdTemplateButton", "duplicateLowerThirdTemplateButton", "deleteLowerThirdTemplateButton",
                    "addBox", "moveBoxUp", "moveBoxDown", "removeBox"});
        const QList<QStringList> tabs{
            {"templateName", "templateBackground", "safeAreaX", "safeAreaY", "contentTransition", "backgroundTransition", "creditSlides"},
            {"regionName", "alignBox_left", "alignBox_bottom", "boxStepper_x", "boxStepper_y", "boxStepper_w", "boxStepper_h"},
            {"copyStyleButton", "pasteStyleButton", "fontFamily", "formatBoldButton", "typographySettingsButton",
             "textScalingChoice", "textHAlignControl", "textVAlignControl"}};
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        for (int tab = 0; tab < tabs.size(); ++tab) {
            openTab(tab);
            m_window->grabWindow();
            fits(right, tabs[tab]);
            if (QTest::currentTestFailed())
                return;
            if (!dir.isEmpty())
                m_window->grabWindow().save(dir + QStringLiteral("/theme-mode-%1-tab%2.png").arg(windowWidth).arg(tab));
        }
    }

    // A header opens and closes its kind (#554). New works while the kind is closed. A click on a row
    // selects its template.
    void theTemplateListFoldsByKind()
    {
        QVERIFY(openThemeView());
        auto *rows = themeItem("titleTemplateList");
        auto *header = themeItem("titleTemplateHeader");
        QVERIFY(rows && header);
        QVERIFY(themeItem("templateList")->isVisible());   // the selected template's kind
        QVERIFY(!rows->isVisible());
        click(header);
        QTRY_VERIFY(rows->isVisible());
        click(themeItem("titleTemplate_" + idText(builtInTitleTemplateId())));
        QCOMPARE(m_editor->templateId(), idText(builtInTitleTemplateId()));
        click(header);
        QTRY_VERIFY(!rows->isVisible());
        QCOMPARE(m_editor->templateId(), idText(builtInTitleTemplateId()));

        // A disabled button does nothing, and the click doesn't reach the header under it.
        auto *remove = themeItem("deleteTitleTemplateButton");
        QVERIFY(remove && !remove->isEnabled());   // a built-in is selected
        click(remove);
        QVERIFY(!m_editor->openKinds().contains("title"));

        click(themeItem("newTitleTemplateButton"));
        QCOMPARE(m_editor->name(), QStringLiteral("New title template"));
        QTRY_VERIFY(rows->isVisible());
        QVERIFY(themeItem("titleTemplate_" + m_editor->templateId())->isVisible());
    }

    // The Template tab has the template's controls (#554). The Box and Text tabs have the selected
    // box's controls.
    // Picking a box while the Template tab is open switches to Box or Text, whichever was used last.
    // New goes back to the Template tab.
    void eachInspectorTabShowsItsControls()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        const QStringList controls{"templateName", "regionName", "fontFamily"};
        const auto shown = [&] {
            m_window->grabWindow();
            QStringList names;
            for (const QString &name : controls) {
                if (themeItem(name)->isVisible())
                    names << name;
            }
            return names;
        };
        QCOMPARE(shown(), QStringList{"templateName"});

        click(themeItem("templateObject_main"));
        QCOMPARE(shown(), QStringList{"fontFamily"});
        QVERIFY(!themeItem("templateObjectVisibility_main")->isVisible());   // only the stage hides boxes
        openTab(1);
        QCOMPARE(shown(), QStringList{"regionName"});
        openTab(0);
        QCOMPARE(shown(), QStringList{"templateName"});
        click(themeItem("regionFrame"));
        QCOMPARE(shown(), QStringList{"regionName"});
        click(themeItem("newTemplateButton"));
        QCOMPARE(shown(), QStringList{"templateName"});
    }

    // Adding a box opens the Box tab on it. A refused add doesn't change the tab, since the old box is
    // still selected.
    void onlyAnAddedBoxOpensTheBoxTab()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        while (m_editor->regions().size() < templatelimits::kRegions - 1)
            m_editor->addRegion("fixed_text");
        auto *inspector = themeItem("templateInspector");
        QVERIFY(inspector);
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("template"));
        click(themeItem("addBox"));
        QCOMPARE(m_editor->regions().size(), templatelimits::kRegions);
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("box"));

        openTab(0);
        click(themeItem("addBox"));
        QCOMPARE(m_editor->regions().size(), templatelimits::kRegions);
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("template"));
    }

    // Changing tabs applies a value being typed in the tab that hides.
    void aValueBeingTypedIsAppliedWhenItsTabCloses()
    {
        QVERIFY(openThemeView());
        m_editor->create("Ours");
        QVERIFY(typeInto(themeItem("safeAreaX"), "7"));
        openTab(2);
        QCOMPARE(m_editor->safeAreaX(), 0.07);
    }

    void theInspectorsShowButtonReturnsToShow()
    {
        QVERIFY(openThemeMode());
        click(themeItem("editBackToShow"));
        QCOMPARE(m_window->property("mode").toString(), QStringLiteral("show"));
        QTRY_VERIFY(m_window->findChild<QQuickItem *>("sidebar")->isVisible());
        QVERIFY(m_window->findChild<QQuickItem *>("rightRail")->isVisible());
    }

    // The canvas pans when it's zoomed in, but a press on a box drags the box (#554).
    void aStageBoxDragsOnAZoomedCanvas()
    {
        QVERIFY(openThemeView());
        auto *canvas = themeItem("templateCanvas");
        auto *viewport = themeItem("canvasViewport");
        QVERIFY(canvas && viewport);
        m_editor->create("Band", "stage");
        m_editor->selectRegion("next");
        m_editor->setStyle(map("{'frame': {'x': 0.1, 'y': 0.1, 'w': 0.1, 'h': 0.1}}"));
        canvas->setProperty("zoomScale", 1.0);
        QTRY_VERIFY(viewport->property("interactive").toBool());
        m_window->grabWindow();
        const QPointF panned(viewport->property("contentX").toReal(), viewport->property("contentY").toReal());
        const QPoint from = themeItem("stageBox_next")->mapToScene(QPointF(60, 30)).toPoint();
        QVERIFY(sceneRect(viewport).contains(from));
        QTest::mousePress(m_window, Qt::LeftButton, Qt::AltModifier, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseEvent(QTest::MouseMove, m_window, Qt::NoButton, Qt::AltModifier, from + QPoint(96, 0) * i / 10);
        QTest::mouseRelease(m_window, Qt::LeftButton, Qt::AltModifier, from + QPoint(96, 0));
        QVERIFY2(qAbs(frameOf("next").x() - 0.15) < 0.002, qPrintable(QString::number(frameOf("next").x())));
        QCOMPARE(QPointF(viewport->property("contentX").toReal(), viewport->property("contentY").toReal()), panned);
    }

private:
    // The Message box (#373) covers the middle of the "next" box, where a test clicks to pick "next".
    void removeMessageBox()
    {
        m_editor->selectRegion("message");
        m_editor->removeRegion();
        m_editor->selectRegion("group");
    }
    QRectF frameOf(const QString &regionId) const
    {
        for (const QVariant &r : m_editor->regions()) {
            if (r.toMap().value("id").toString() == regionId)
                return r.toMap().value("style").value<RegionStyle>().frame;
        }
        return {};
    }

    // Creates a template and lays the window out. The canvas moves when the built-in template's note
    // disappears, so a test that uses positions on the canvas must call this first.
    void createLaidOut(const QString &name, const QString &kind = QStringLiteral("lyrics"))
    {
        m_editor->create(name, kind);
        m_window->grabWindow();
    }

    // Lays the window out first (grabWindow runs the layouts' polish), so a row just added is
    // where it's drawn.
    void click(QQuickItem *item)
    {
        QVERIFY(item);
        m_window->grabWindow();
        QTest::mouseClick(m_window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }

    // Types `text` into a VStepper's text field to replace its contents. The field keeps focus afterward.
    // Returns the field.
    QQuickItem *typeInto(QQuickItem *stepper, const QString &text)
    {
        auto *input = stepper ? findItem(stepper, QStringLiteral("valueInput")) : nullptr;
        if (!input)
            return nullptr;
        input->forceActiveFocus();
        if (!input->hasActiveFocus())
            return nullptr;
        QMetaObject::invokeMethod(input, "selectAll");
        for (const QChar c : text)
            QTest::keyClick(m_window, c.toLatin1());
        return input->property("text").toString() == text ? input : nullptr;
    }

    // Opens the inspector tab at `index` in Theme mode. 0 is Template, 1 is Box and 2 is Text.
    void openTab(int index)
    {
        QVERIFY(QMetaObject::invokeMethod(themeItem(QStringLiteral("inspectorTabs")), "activated", Q_ARG(int, index)));
    }

    // Scrolls `item`'s inspector tab until `item` is at the top, or as far as the tab can scroll.
    QQuickItem *scrolledTo(QQuickItem *item)
    {
        QQuickItem *flickable = item;
        while (flickable && !flickable->inherits("QQuickFlickable"))
            flickable = flickable->parentItem();
        auto *content = flickable ? flickable->property("contentItem").value<QQuickItem *>() : nullptr;
        if (!content)
            return nullptr;
        m_window->grabWindow();   // lays the tab out
        const qreal bottom = std::max(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        flickable->setProperty("contentY", std::clamp(item->mapToItem(content, QPointF(0, 0)).y(), 0.0, bottom));
        return item;
    }

    // Whether `upper` is drawn over `lower`. This compares the two ancestors that are siblings.
    static bool drawnOver(QQuickItem *upper, QQuickItem *lower)
    {
        QList<QQuickItem *> above;
        for (QQuickItem *i = upper; i; i = i->parentItem())
            above.prepend(i);
        QList<QQuickItem *> below;
        for (QQuickItem *i = lower; i; i = i->parentItem())
            below.prepend(i);
        qsizetype n = 0;
        while (n < above.size() && n < below.size() && above[n] == below[n])
            ++n;
        if (n == 0 || n >= above.size() || n >= below.size())
            return false;   // one holds the other, or they share nothing
        const QList<QQuickItem *> siblings = above[n]->parentItem()->childItems();
        return above[n]->z() > below[n]->z()
            || (above[n]->z() == below[n]->z() && siblings.indexOf(above[n]) > siblings.indexOf(below[n]));
    }

    static QRectF sceneRect(QQuickItem *item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }

    // An item of Theme mode's, by objectName. Searched from the view, not the window: Edit
    // mode has the same style controls and names.
    QQuickItem *themeItem(const QString &name) const
    {
        QQuickItem *view = findItem(m_window->contentItem(), QStringLiteral("themeView"));
        return view ? findItem(view, name) : nullptr;
    }

    // Opens ThemeView alone in a window, which loads faster than the operator window. A test that needs
    // the operator window's modes, menus, app-wide keys or close uses openThemeMode.
    [[nodiscard]] bool openThemeView()
    {
        // DeleteShortcut is here so the Delete key takes the same route as in the app.
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    id: win\n"
                          "    width: 1280; height: 800; visible: true\n"
                          "    DeleteShortcut { target: win }\n"
                          "    ThemeView { anchors.fill: parent }\n"
                          "}\n", {});
        m_themeWindow.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!m_themeWindow) {
            qWarning("%s", qPrintable(component.errorString()));
            return false;
        }
        if (!use(m_themeWindow.get()))
            return false;
        m_window->grabWindow();   // lays the panes out
        return true;
    }

    // Opens the operator window, which starts in Show.
    [[nodiscard]] bool openOperatorWindow() { return use(loadOperatorWindow()); }

    // Opens the operator window in Theme mode.
    [[nodiscard]] bool openThemeMode()
    {
        if (!openOperatorWindow())
            return false;
        QMetaObject::invokeMethod(m_window, "setMode", Q_ARG(QString, "theme"));
        m_window->grabWindow();   // lays the panes out where the sidebar and the rail were
        return m_window->property("mode").toString() == QStringLiteral("theme");
    }

    // Makes `window` active. The helpers then act on it.
    [[nodiscard]] bool use(QQuickWindow *window)
    {
        m_window = window;
        m_editor = window->findChild<TemplateEditor *>();
        window->requestActivate();
        return m_editor && QTest::qWaitForWindowActive(window);
    }

    // Adds 25 stage templates, enough for the list to scroll.
    void makeStageTemplates()
    {
        for (int i = 0; i < 25; ++i) {
            Template t = builtInStageTemplate();
            t.id = QUuid();
            t.name = QStringLiteral("Stage %1").arg(i, 2, 10, QChar('0'));
            QVERIFY(m_templates->save(t).ok);
        }
    }

    // Returns whether the item `name` is fully visible in the list of templates.
    bool inTemplateList(const QString &name) const
    {
        QQuickItem *shown = themeItem(name);
        QQuickItem *list = themeItem("templateSections");
        return shown && shown->isVisible() && list->height() > 0 && sceneRect(list).contains(sceneRect(shown));
    }

    RegionStyle styleOf(const QString &id) const
    {
        return m_templates->templates().value(QUuid::fromString(id)).regions.value(0).style;
    }

    std::unique_ptr<QQuickWindow> m_themeWindow;   // openThemeView's; the engine owns the operator window
    QQuickWindow *m_window = nullptr;              // the open window, and its editor
    TemplateEditor *m_editor = nullptr;
};

QTEST_MAIN(ThemeViewTest)
#include "tst_themeview.moc"
