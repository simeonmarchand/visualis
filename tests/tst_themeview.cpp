#include "library/library.h"
#include "output/stagelayout.h"
#include "template/templatejson.h"

#include <QElapsedTimer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>

#include <functional>

#include "otherprogram.h"
#include "quickitems.h"
#include "templateharness.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Theme mode's window. TemplateEditor's own behavior is tested in tst_templateeditor, with no window.
class ThemeViewTest : public TemplateHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup()
    {
        m_window.reset();
        resetHarness();
    }

    // #362: the Credit line choice reaches the editor.
    void theCreditLineChoiceTurnsTheCreditOn()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        auto *combo = themeItem(window, "creditSlides");
        QVERIFY(combo);
        QCOMPARE(combo->property("currentValue").toString(), QStringLiteral("none"));
        combo->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2)));
        QCOMPARE(editor->creditSlides(), QStringLiteral("last"));
        QVERIFY(editor->flush());
        QVERIFY(m_templates->templates().value(QUuid::fromString(editor->templateId())).region("credit"));

        editor->select(builtInScriptureTemplateId().toString(QUuid::WithoutBraces));   // not offered
        QTRY_VERIFY(!themeItem(window, "creditLine")->isVisible());
    }

    // #535: the Background button opens the shared picker, and its choice reaches the editor.
    void theBackgroundButtonSetsTheTemplatesBackground()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        QQuickItem *button = nullptr;
        QTRY_VERIFY((button = themeItem(window, "templateBackground")));
        QTRY_VERIFY(button->isVisible());
        auto *picker = window->findChild<QObject *>("templateBackgroundPicker");
        QVERIFY(picker);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, QStringLiteral("#336699"))));
        QCOMPARE(editor->backgroundId(), QStringLiteral("#336699"));
        // The preview shows the slides over it.
        auto *preview = themeItem(window, "templatePreview");
        QVERIFY(preview);
        QQuickItem *color = nullptr;
        QTRY_VERIFY((color = findItem(preview, "slideColor")) && color->isVisible());
        QCOMPARE(color->property("color").value<QColor>(), QColor("#336699"));

        editor->create("Band", "stage");   // the stage has its color swatch instead
        QTRY_VERIFY(!button->isVisible());
    }

    // In Theme mode, Edit > Undo and Redo act on the template editor (#404).
    void theEditMenusUndoReachesTheTemplateEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        window->contentItem()->forceActiveFocus();
        QObject *undo = window->findChild<QObject *>("undoAction");
        QObject *redo = window->findChild<QObject *>("redoAction");
        QVERIFY(undo && redo);
        QTRY_VERIFY(undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(undo, "trigger"));
        QCOMPARE(editor->style().value("color").toString(), QStringLiteral("#ffffff"));
        QVERIFY(QMetaObject::invokeMethod(redo, "trigger"));
        QCOMPARE(editor->style().value("color").toString(), QStringLiteral("#ffcc00"));

        // A modal dialog doesn't block the native menu bar, so Undo is off while one is open.
        auto *dialog = window->findChild<QObject *>("styleColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(window->property("dialogOpen").toBool());
        QVERIFY(!undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(undo->property("enabled").toBool());
    }

    void themeModeLoadsAndAFrameDragMovesTheRegion()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);
        QTRY_VERIFY(frame->width() > 0);
        const QPointF centre = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2));
        auto *stage = themeItem(window, "templatePreview");
        QVERIFY(stage);
        const QPoint from = centre.toPoint();
        const QPoint to = from + QPoint(int(stage->width() / 4), 0);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        // A quarter of the width to the right, stopped at the edge (the frame is 0.88 wide).
        QTRY_VERIFY(editor->style()["frame"].toMap()["x"].toDouble() > 0.1);
        editor->flush();
        const QRectF f = m_templates->templates().value(QUuid::fromString(editor->templateId())).regions[0].style.frame;
        QVERIFY(qAbs(f.right() - 1) < 1e-6);
        QCOMPARE(f.y(), builtInLyricsTemplate().regions[0].style.frame.y());   // a level drag

        auto *background = themeItem(window, "backgroundTransition");
        QVERIFY(background);
        const QVariant fadeKind = QVariantMap{{"kind", "fade"}};
        QMetaObject::invokeMethod(background, "edited", Q_ARG(QVariant, fadeKind));
        QCOMPARE(editor->transitions()["background"].toMap()["kind"].toString(), QStringLiteral("fade"));

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            editor->setStyle(map("{'shadow': {'enabled': false}}"));   // the offscreen renderer can't draw shadowed text
            QTest::qWait(300);
            window->grabWindow().save(dir + "/template-editor.png");
        }
    }

    // Each handle resizes its edges. The frame follows the mouse without editing the template,
    // which changes once, on release (#200).
    void eachThemeHandleResizesItsEdges_data()
    {
        QTest::addColumn<QString>("handle");
        QTest::addColumn<QRectF>("expected");
        // From (0.3, 0.3, 0.4, 0.4), dragged 0.05 right and down.
        QTest::newRow("nw") << "handle_nw" << QRectF(0.35, 0.35, 0.35, 0.35);
        QTest::newRow("n") << "handle_n" << QRectF(0.3, 0.35, 0.4, 0.35);
        QTest::newRow("ne") << "handle_ne" << QRectF(0.3, 0.35, 0.45, 0.35);
        QTest::newRow("e") << "handle_e" << QRectF(0.3, 0.3, 0.45, 0.4);
        QTest::newRow("se") << "handle_se" << QRectF(0.3, 0.3, 0.45, 0.45);
        QTest::newRow("s") << "handle_s" << QRectF(0.3, 0.3, 0.4, 0.45);
        QTest::newRow("sw") << "handle_sw" << QRectF(0.35, 0.3, 0.35, 0.45);
        QTest::newRow("w") << "handle_w" << QRectF(0.35, 0.3, 0.35, 0.4);
    }

    void eachThemeHandleResizesItsEdges()
    {
        QFETCH(QString, handle);
        QFETCH(QRectF, expected);
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        editor->dragFrame(QRectF(0.3, 0.3, 0.4, 0.4), kAllEdges, 0, 0);
        QVERIFY(editor->flush());
        auto *frame = themeItem(window, "regionFrame");
        auto *stage = themeItem(window, "templatePreview");
        QVERIFY(frame && stage);
        QQuickItem *grip = findItem(frame, handle);
        QVERIFY(grip);
        QTRY_VERIFY(grip->isVisible() && frame->width() > 0);   // laid out

        const QPoint from = grip->mapToScene(QPointF(grip->width() / 2, grip->height() / 2)).toPoint();
        const QPoint to = from + QPoint(qRound(stage->width() * 0.05), qRound(stage->height() * 0.05));
        const QRectF before = QRectF(frame->position(), frame->size());
        QSignalSpy edits(editor, &TemplateEditor::historyChanged);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 5);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(QRectF(frame->position(), frame->size()) != before);   // the preview
        QCOMPARE(edits.count(), 0);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(edits.count(), 1);   // not templateChanged: the delayed save emits that too (#527)

        const QVariantMap f = editor->style()["frame"].toMap();
        const QRectF got(f["x"].toDouble(), f["y"].toDouble(), f["w"].toDouble(), f["h"].toDouble());
        const double px = 1.5 / stage->width();   // the mouse moves in whole pixels
        QVERIFY2(qAbs(got.x() - expected.x()) < px && qAbs(got.y() - expected.y()) < px
                     && qAbs(got.width() - expected.width()) < px && qAbs(got.height() - expected.height()) < px,
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(got.x()).arg(got.y()).arg(got.width()).arg(got.height())));
    }

    // Dragged near the middle, the frame snaps to it with the guides showing; Option drags freely.
    void aThemeFrameDragSnapsToTheCentre()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        editor->dragFrame(QRectF(0.1, 0.1, 0.4, 0.3), kAllEdges, 0, 0);
        auto *frame = themeItem(window, "regionFrame");
        auto *stage = themeItem(window, "templatePreview");
        QVERIFY(frame && stage);
        QQuickItem *guideX = findItem(frame, "snapGuideX");
        QQuickItem *guideY = findItem(frame, "snapGuideY");
        QVERIFY(guideX && guideY);
        QTRY_VERIFY(frame->width() > 0);   // laid out

        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        const QPoint mid = stage->mapToScene(QPointF(stage->width() / 2, stage->height() / 2)).toPoint();
        const QPoint near = mid + QPoint(2, -2);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + (near - from) / 2);
        QTest::mouseMove(window, near);
        QTRY_VERIFY(guideX->isVisible());
        QVERIFY(guideY->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, {}, near);
        QVERIFY(!guideX->isVisible());
        QVariantMap f = editor->style()["frame"].toMap();
        QCOMPARE(f["x"].toDouble(), 0.3);
        QCOMPARE(f["y"].toDouble(), 0.35);

        // The same drag with Option held stays off the centre.
        editor->dragFrame(QRectF(0.1, 0.1, 0.4, 0.3), kAllEdges, 0, 0);
        QTRY_COMPARE(frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint(), from);
        QTest::mousePress(window, Qt::LeftButton, Qt::AltModifier, from);
        QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::AltModifier, from + (near - from) / 2);
        QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::AltModifier, near);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(!guideX->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::AltModifier, near);
        f = editor->style()["frame"].toMap();
        QVERIFY(f["x"].toDouble() != 0.3);
    }

    // Theme mode has Edit mode's text and box controls (#390). This test checks that each control
    // reaches the editor. The TemplateEditor tests above cover what each control does.
    void themeModesStyleButtonsReachTheEditor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");

        openTab(window, 2);
        click(window, themeItem(window, "copyStyleButton"));
        QVERIFY(editor->hasCopiedStyle());
        click(window, themeItem(window, "formatBoldButton"));
        QCOMPARE(editor->style().value("weight").toInt(), 700);   // from the built-in's semibold
        click(window, themeItem(window, "formatItalicButton"));
        QVERIFY(editor->style().value("italic").toBool());
        click(window, themeItem(window, "formatUnderlineButton"));
        QVERIFY(editor->style().value("underline").toBool());
        click(window, themeItem(window, "formatStrikeoutButton"));
        QVERIFY(editor->style().value("strikeout").toBool());
        click(window, themeItem(window, "pasteStyleButton"));
        QVERIFY(!editor->style().value("italic").toBool());
        QCOMPARE(editor->style().value("weight").toInt(), 600);

        openTab(window, 1);
        editor->setStyle(map("{'frame': {'x': 0.2, 'w': 0.4}}"));
        click(window, scrolledTo(window, themeItem(window, "alignBox_left")));
        QCOMPARE(editor->style().value("frame").toMap().value("x").toDouble(), editor->safeAreaX());

        click(window, scrolledTo(window, themeItem(window, "fillSectionHeader")));
        click(window, scrolledTo(window, themeItem(window, "fillEnabledCheck")));
        QVERIFY(editor->style().value("fill").toMap().value("enabled").toBool());
        QVERIFY(!themeItem(window, "resetBoxFrame")->isVisible());   // a template has nothing to reset to
    }

    // In Theme mode, the Box controls' lock makes the size fields keep the box's aspect ratio, and the
    // Stroke and Shadow sections edit the box's stroke and shadow (#400).
    void theThemeBoxLockStrokeAndShadowEditTheTemplate()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        editor->setStyle(map("{'frame': {'x': 0.2, 'y': 0.2, 'w': 0.4, 'h': 0.2}}"));

        openTab(window, 1);
        click(window, scrolledTo(window, themeItem(window, "boxAspectLock")));
        QTRY_VERIFY(themeItem(window, "boxAspectLock")->property("active").toBool());
        QMetaObject::invokeMethod(themeItem(window, "boxStepper_w"), "valueEdited", Q_ARG(double, 960));   // of 1920
        QCOMPARE(editor->style().value("frame").toMap().value("h").toDouble(), 0.25);

        click(window, scrolledTo(window, themeItem(window, "strokeSectionHeader")));
        click(window, scrolledTo(window, themeItem(window, "strokeEnabledCheck")));
        QVERIFY(editor->style().value("boxStroke").toMap().value("enabled").toBool());
        click(window, scrolledTo(window, themeItem(window, "boxShadowSectionHeader")));
        click(window, scrolledTo(window, themeItem(window, "boxShadowEnabledCheck")));
        QVERIFY(editor->style().value("boxShadow").toMap().value("enabled").toBool());
    }

    // A built-in template can't be edited, but its look can be copied for a template that can.
    void aBuiltInsStyleCanBeCopiedInThemeMode()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        QVERIFY(editor->builtIn());   // Lyrics, at startup

        QQuickItem *copy = themeItem(window, "copyStyleButton");
        QVERIFY(copy && copy->isEnabled());
        QVERIFY(!themeItem(window, "formatBoldButton")->isEnabled());
        QVERIFY(!themeItem(window, "boxStepper_x")->isEnabled());
        QVERIFY(!themeItem(window, "safeAreaX")->isEnabled());
        openTab(window, 2);
        click(window, copy);
        QVERIFY(editor->hasCopiedStyle());
        QVERIFY(!themeItem(window, "pasteStyleButton")->isEnabled());   // nothing can be pasted onto it
    }

    void themeModesStyleChoicesReachTheEditor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");

        QQuickItem *caps = themeItem(window, "capitalizationChoice");
        QVERIFY(caps);
        caps->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(caps, "activated", Q_ARG(int, 1));
        QCOMPARE(editor->style().value("capitalization").toString(), QStringLiteral("all_caps"));

        QQuickItem *align = themeItem(window, "textHAlignControl");
        QVERIFY(align);
        QMetaObject::invokeMethod(align, "activated", Q_ARG(int, 3));
        QCOMPARE(editor->style().value("align").toString(), QStringLiteral("justify"));

        QQuickItem *size = themeItem(window, "textSizeStepper");
        QVERIFY(size);
        QMetaObject::invokeMethod(size, "valueEdited", Q_ARG(double, 108));
        QCOMPARE(editor->style().value("maxSize").toDouble(), 0.1);

        QQuickItem *scaling = themeItem(window, "textScalingChoice");
        QVERIFY(scaling);
        QMetaObject::invokeMethod(scaling, "activated", Q_ARG(int, 1));
        QCOMPARE(editor->style().value("minSize").toDouble(), 0.1);

        QQuickItem *opacity = themeItem(window, "boxOpacitySlider");
        QVERIFY(opacity);
        opacity->setProperty("value", 0.4);
        QMetaObject::invokeMethod(opacity, "moved");
        QCOMPARE(editor->style().value("opacity").toDouble(), 0.4);

        // The letter spacing control is in a popup. Once the popup opens, the test finds it in the window's overlay.
        openTab(window, 2);
        click(window, themeItem(window, "typographySettingsButton"));
        QQuickItem *spacing = nullptr;
        QTRY_VERIFY((spacing = findItem(window->contentItem(), "letterSpacingStepper")));
        QMetaObject::invokeMethod(spacing, "valueEdited", Q_ARG(double, 0.1));
        QCOMPARE(editor->style().value("letterSpacing").toDouble(), 0.1);
    }

    // Escape mid-drag puts the frame back and leaves the template as it was.
    void escapeCancelsAThemeFrameDrag()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        QVERIFY(editor->flush());
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);
        QTRY_VERIFY(frame->width() > 0);
        const QRectF before = QRectF(frame->position(), frame->size());
        const QVariantMap styleBefore = editor->style();
        auto *fieldX = themeItem(window, "boxStepper_x");
        QVERIFY(fieldX);
        const double xBefore = fieldX->property("value").toDouble();

        QSignalSpy changed(editor, &TemplateEditor::templateChanged);
        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-40, 20);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + QPoint(-20, 10));
        QTest::mouseMove(window, to);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(fieldX->property("value").toDouble() < xBefore);   // the X field follows the drag
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!frame->property("dragging").toBool());
        QCOMPARE(QRectF(frame->position(), frame->size()), before);
        QCOMPARE(fieldX->property("value").toDouble(), xBefore);
        QTest::mouseMove(window, to + QPoint(-10, 0));   // still held: stays cancelled
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(editor->style(), styleBefore);
        QCOMPARE(QRectF(frame->position(), frame->size()), before);
    }

    // The lyrics preview draws only the main region, so dragging another one doesn't move it.
    void draggingAnotherLyricsRegionLeavesTheLyricsWhereTheyAre()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        QVERIFY(editor->flush());
        Template t = m_templates->templates().value(QUuid::fromString(editor->templateId()));
        TextRegion extra = t.regions[0];
        extra.id = QStringLiteral("extra");
        extra.name = QStringLiteral("Extra");
        extra.style.frame = QRectF(0.1, 0.1, 0.3, 0.2);
        t.regions << extra;
        QVERIFY(m_templates->save(t).ok);
        QTRY_COMPARE(editor->regions().size(), 2);
        editor->selectRegion("extra");
        auto *frame = themeItem(window, "regionFrame");
        auto *lyrics = themeItem(window, "lyricsA");
        QVERIFY(frame && lyrics);
        QTRY_VERIFY(frame->width() > 0 && lyrics->width() > 0);
        const QPointF lyricsAt = lyrics->mapToScene(QPointF(0, 0));

        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + QPoint(20, 10));
        QTest::mouseMove(window, from + QPoint(40, 20));
        QTRY_VERIFY(frame->property("dragging").toBool());
        QCOMPARE(lyrics->mapToScene(QPointF(0, 0)), lyricsAt);
        QTest::mouseRelease(window, Qt::LeftButton, {}, from + QPoint(40, 20));
    }

    void theSampleTextFieldKeepsItsPlaceWhateverItHolds()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *frame = themeItem(window, "sampleTextFrame");
        auto *scroll = themeItem(window, "sampleTextScroll");
        auto *sample = themeItem(window, "sampleText");
        auto *longLines = themeItem(window, "longLinesButton");
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && frame && scroll && sample && longLines && name);
        QVERIFY(!frame->isVisible());   // the drawer starts closed
        click(window, themeItem(window, "sampleTextToggle"));
        QTRY_VERIFY(frame->isVisible());
        // A grab runs the layouts' polish, so every geometry read below is settled. The frame is
        // measured, not the text inside it, which moves when it scrolls.
        const auto place = [&] {
            window->grabWindow();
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
            QTest::keyClick(window, c.toLatin1());
        QCOMPARE(sample->property("text").toString(), QStringLiteral("Amazing grace"));
        QCOMPARE(editor->sampleText(), QStringLiteral("Amazing grace"));   // what the preview shows
        QCOMPARE(place(), before);

        sample->setProperty("text", QStringLiteral("How sweet the sound ").repeated(40));
        QCOMPARE(place(), before);
        sample->setProperty("text", QString(600, QLatin1Char('w')));   // one word, no break
        QCOMPARE(place(), before);

        QTest::mouseClick(window, Qt::LeftButton, {}, longLines->mapToScene(QPointF(10, 10)).toPoint());
        QVERIFY(sample->property("text").toString().endsWith(QStringLiteral("as long as life endures")));
        QCOMPARE(place(), before);
        QCOMPARE(name->mapToScene(QPointF(name->width(), 0)).x(), nameRight);

        // The last line is below the frame until the field scrolls to it.
        const auto lastLineInFrame = [&] {
            window->grabWindow();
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
            window->grabWindow().save(dir + "/template-editor-sample.png");
    }

    // The toolbar's and the outputs' Templates buttons open Theme mode.
    void theTemplatesButtonsOpenThemeMode()
    {
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *toolbar = window->findChild<QQuickItem *>("toolbarTemplatesButton");
        QVERIFY(toolbar);
        QVERIFY(QMetaObject::invokeMethod(toolbar, "clicked"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        auto *rail = window->findChild<QQuickItem *>("rightRail");
        QVERIFY(rail);
        QVERIFY(QMetaObject::invokeMethod(rail, "templatesRequested"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
    }

    // Edit Stage… (#559) opens Theme mode on the stage output's template. It does this from Show and
    // from another template in Theme mode. The list scrolls to the stage output's template.
    void theEditStageButtonOpensTheStageTemplate()
    {
        for (int i = 0; i < 25; ++i)
            QVERIFY(!m_editor->create(QStringLiteral("Stage %1").arg(i, 2, 10, QChar('0')), "stage").isEmpty());
        // The template is in the middle of the list, so scrolling to the end doesn't bring it into view.
        const QString chosen = m_templates->stageEntries().value(17).toMap().value("id").toString();
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        stage->choose(chosen);
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *button = findItem(window->contentItem(), "toolbarEditStageButton");
        QVERIFY(editor && button);
        const auto inView = [&](const QString &id) {
            QQuickItem *row = themeItem(window, "stageTemplate_" + id);
            QQuickItem *list = themeItem(window, "templateSections");
            return row && row->isVisible() && list->height() > 0 && sceneRect(list).contains(sceneRect(row));
        };

        window->resize(1100, 640);   // while Theme mode's panes are hidden
        QTRY_COMPARE(window->contentItem()->height(), 640.0);
        click(window, button);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QCOMPARE(editor->templateId(), chosen);
        QTRY_VERIFY(inView(chosen));
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            window->grabWindow().save(dir + "/edit-stage.png");

        editor->select(idText(builtInLyricsTemplateId()));
        editor->setKindOpen("stage", false);
        stage->choose({});
        click(window, button);
        QCOMPARE(editor->templateId(), idText(builtInStageTemplateId()));
        QTRY_VERIFY(inView(idText(builtInStageTemplateId())));
    }

    // The list scrolls by the pane's height as it is now, not as it was when Theme mode last showed (#559).
    void theEditStageButtonScrollsByThePanesHeightNow()
    {
        for (int i = 0; i < 25; ++i)
            QVERIFY(!m_editor->create(QStringLiteral("Stage %1").arg(i, 2, 10, QChar('0')), "stage").isEmpty());
        const auto stageId = [&](int i) { return m_templates->stageEntries().value(i).toMap().value("id").toString(); };
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *button = findItem(window->contentItem(), "toolbarEditStageButton");
        QVERIFY(button);
        const auto inView = [&](const QString &name) {
            QQuickItem *shown = themeItem(window, name);
            return shown && shown->isVisible() && sceneRect(themeItem(window, "templateSections")).contains(sceneRect(shown));
        };

        // The first visit. The section's header fits above a row near the top of the list.
        stage->choose(stageId(5));
        click(window, button);
        QTRY_VERIFY(inView("stageTemplate_" + stageId(5)));
        QTRY_VERIFY(inView("stageTemplateHeader"));

        // Already on that template, with the list scrolled away from it.
        themeItem(window, "templateSections")->setProperty("contentY", 480);
        QTRY_VERIFY(!inView("stageTemplate_" + stageId(5)));
        click(window, button);
        QTRY_VERIFY(inView("stageTemplate_" + stageId(5)));

        // The window gets shorter while Theme mode is hidden.
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        window->resize(1100, 640);
        QTRY_COMPARE(window->contentItem()->height(), 640.0);
        window->grabWindow();
        stage->choose(stageId(17));
        click(window, button);
        QTRY_VERIFY(inView("stageTemplate_" + stageId(17)));
    }

    // The delete confirmation takes the keys, like any dialog.
    void theDeleteConfirmationTakesTheKeys()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *remove = themeItem(window, "deleteTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && remove && confirm);
        QVERIFY(!remove->isEnabled());   // the built-in
        editor->create("Ours");
        QVERIFY(remove->isEnabled());
        QVERIFY(window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY(window->property("dialogOpen").toBool());
        QVERIFY(!window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
        QTRY_VERIFY(window->property("keysEnabled").toBool());
    }

    // #363: the New, row, Duplicate and Delete controls in Theme mode's Title section call the editor.
    void theTitleSectionMakesPicksCopiesAndDeletesTitleTemplates()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *create = themeItem(window, "newTitleTemplateButton");
        auto *duplicate = themeItem(window, "duplicateTitleTemplateButton");
        auto *remove = themeItem(window, "deleteTitleTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && create && duplicate && remove && confirm);
        QVERIFY(!duplicate->isEnabled());   // a lyrics template is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(editor->kind(), QStringLiteral("title"));
        const QString made = editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !editor->builtIn());

        QQuickItem *builtIn = nullptr;
        QTRY_VERIFY((builtIn = themeItem(window, "titleTemplate_" + idText(builtInTitleTemplateId()))));
        QVERIFY(!themeItem(window, "template_" + idText(builtInTitleTemplateId())));   // not among the lyrics
        click(window, builtIn);
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(editor->name(), QStringLiteral("Title copy"));
        QCOMPARE(editor->kind(), QStringLiteral("title"));
        const QString copy = editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY2(confirm->property("message").toString().contains("Text items"),
                 qPrintable(confirm->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));
    }

    // #385: the New, row, Duplicate and Delete controls in Theme mode's Lower Thirds section call
    // the editor, and lower thirds hide the full-screen background controls.
    void theLowerThirdSectionMakesPicksCopiesAndDeletesLowerThirdTemplates()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *create = themeItem(window, "newLowerThirdTemplateButton");
        auto *duplicate = themeItem(window, "duplicateLowerThirdTemplateButton");
        auto *remove = themeItem(window, "deleteLowerThirdTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && create && duplicate && remove && confirm);
        QVERIFY(!duplicate->isEnabled());   // a lyrics template is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(editor->kind(), QStringLiteral("lower_third"));
        QCOMPARE(editor->name(), QStringLiteral("New lower third"));
        const QString made = editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !editor->builtIn());
        QVERIFY(!themeItem(window, "templateBackground")->isVisible());
        QVERIFY(!themeItem(window, "backgroundTransition")->isVisible());
        // #387: Theme mode's Show on combo edits the lower-third template's route.
        auto *routeCombo = themeItem(window, "lowerThirdRoute");
        QVERIFY(routeCombo && routeCombo->isVisible());
        routeCombo->setProperty("currentIndex", 2);   // Livestream only
        QMetaObject::invokeMethod(routeCombo, "activated", Q_ARG(int, 2));
        QCOMPARE(editor->lowerThirdRoute(), QStringLiteral("livestream"));

        QQuickItem *builtIn = nullptr;
        const QString builtInId = idText(builtInLowerThirdTemplateId());
        QTRY_VERIFY((builtIn = themeItem(window, "lowerThirdTemplate_" + builtInId)));
        QVERIFY(!themeItem(window, "template_" + builtInId));   // not among the lyrics
        click(window, builtIn);
        QCOMPARE(editor->templateId(), builtInId);
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(editor->name(), QStringLiteral("Lower Third copy"));
        QCOMPARE(editor->kind(), QStringLiteral("lower_third"));
        const QString copy = editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(editor->kind(), QStringLiteral("lower_third"));
    }

    // #509: the New, row, Duplicate and Delete controls in Theme mode's Scripture section call the editor.
    void theScriptureSectionMakesPicksCopiesAndDeletesScriptureTemplates()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *create = themeItem(window, "newScriptureTemplateButton");
        auto *duplicate = themeItem(window, "duplicateScriptureTemplateButton");
        auto *remove = themeItem(window, "deleteScriptureTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && create && duplicate && remove && confirm);
        QVERIFY(!duplicate->isEnabled());   // a lyrics template is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(editor->kind(), QStringLiteral("scripture"));
        QCOMPARE(editor->name(), QStringLiteral("New scripture template"));
        const QString made = editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !editor->builtIn());

        QQuickItem *builtIn = nullptr;
        const QString sideBySide = idText(builtInSideBySideScriptureTemplateId());
        QTRY_VERIFY((builtIn = themeItem(window, "scriptureTemplate_" + sideBySide)));
        QVERIFY(!themeItem(window, "template_" + sideBySide));   // not among the lyrics
        click(window, builtIn);
        QCOMPARE(editor->templateId(), sideBySide);
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(editor->name(), QStringLiteral("Scripture side by side copy"));
        QCOMPARE(editor->kind(), QStringLiteral("scripture"));
        const QString copy = editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY2(confirm->property("message").toString().contains("Readings"),
                 qPrintable(confirm->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(editor->kind(), QStringLiteral("scripture"));
    }

    // While a Theme combo box's popup is open, Main's app-wide keys are blocked. Cmd+1 doesn't
    // leave Theme, and Esc closes the popup (#457).
    void everyThemeComboBoxHoldsTheAppKeys()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *view = findItem(window->contentItem(), QStringLiteral("themeView"));
        QVERIFY(view);
        QList<QQuickItem *> seen;
        for (int tab = 0; tab < 4; ++tab) {
            if (tab == 3)   // a stage box's Box tab has a source to choose
                window->findChild<TemplateEditor *>()->create("Band", "stage");
            openTab(window, tab == 3 ? 1 : tab);
            for (QQuickItem *combo : visibleComboBoxes(view)) {
                const QString failure = popupHoldsModeKeys(window, combo->property("popup").value<QObject *>(), "theme");
                QVERIFY2(failure.isEmpty(), qPrintable(itemName(combo) + ": " + failure));
                seen << combo;
            }
        }
        for (const char *name : {"fontFamily", "transitionKind", "creditSlides", "regionSource"})
            QVERIFY2(seen.contains(themeItem(window, name)), name);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);   // works again once they close
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

    // Leaving Theme saves the edit at once, not when the save timer would have.
    void leavingThemeModeSavesTheEdit()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString id = editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QCOMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));
    }

    // Leaving Theme while another program holds the library doesn't wait: the edit stays
    // and saves once the library is free.
    void leavingThemeModeWhileTheLibraryIsBusyDoesntWait()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString id = editor->create("Ours");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            editor->setStyle(map("{'color': '#ffcc00'}"));
            QElapsedTimer t;
            t.start();
            QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
            QVERIFY2(editor->error().contains("in use"), qPrintable(editor->error()));
            QCOMPARE(styleOf(id).color, QStringLiteral("#ffffff"));
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));
    }

    // Closing while the library stays busy: the last save at quit waits, then logs the loss.
    void anEditThatCantBeSavedAtCloseIsLogged()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        editor->setStyle(map("{'color': '#ffcc00'}"));
        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        window->close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Ours.*not saved"));
        m_engine.reset();
    }

    // Closing the window saves the edit and a name still being typed.
    void closingTheWindowSavesTheEditAndTheNameBeingTyped()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && name);
        const QString id = editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(window, c.toLatin1());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));

        // Closing quits the app; a test has nothing to quit.
        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        window->close();
        const Template saved = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(saved.name, QStringLiteral("Ours Christmas"));
        QCOMPARE(saved.regions.value(0).style.color, QStringLiteral("#ffcc00"));
    }

    // #265: the picked template's row has the sidebar's 2px accent bar, and a disabled row is muted.
    void thePickedTemplateRowHasTheAccentBar()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString other = editor->create("Other");
        const QString ours = editor->create("Ours");
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");

        QQuickItem *picked = nullptr, *rest = nullptr;
        QTRY_VERIFY((picked = themeItem(window, "template_" + ours)) && (rest = themeItem(window, "template_" + other)));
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
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && name);
        const QString other = editor->create("Other");
        const QString ours = editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(window, c.toLatin1());

        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = themeItem(window, "template_" + other)));
        QTest::mouseClick(window, Qt::LeftButton, {}, entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint());
        QCOMPARE(editor->templateId(), other);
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
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        auto *duplicate = themeItem(window, "duplicateTemplateButton");
        auto *create = themeItem(window, "newTemplateButton");
        QVERIFY(editor && name && duplicate && create);
        const QString ours = editor->create("Ours");
        const auto typeAfterTheName = [&](const QString &suffix) {
            name->forceActiveFocus();
            QTRY_VERIFY(name->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_End);
            for (const QChar c : suffix)
                QTest::keyClick(window, c.toLatin1());
        };
        const auto clickOn = [&](QQuickItem *item) {
            QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        };

        typeAfterTheName(" Christmas");
        clickOn(duplicate);
        QCOMPARE(m_templates->templates().value(QUuid::fromString(ours)).name, QStringLiteral("Ours Christmas"));
        QCOMPARE(editor->name(), QStringLiteral("Ours Christmas copy"));
        QVERIFY(!name->hasActiveFocus());

        const QString copy = editor->templateId();
        typeAfterTheName(" Eve");
        clickOn(create);
        QCOMPARE(m_templates->templates().value(QUuid::fromString(copy)).name, QStringLiteral("Ours Christmas copy Eve"));
        QVERIFY(!name->hasActiveFocus());
    }

    // An edit made while the name is being typed (a drag, a colour, the save that follows)
    // doesn't put the old name back in the field.
    void editingTheStyleKeepsTheNameBeingTyped()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && name);
        const QString id = editor->create("Ours");
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(window, c.toLatin1());

        editor->setStyle(map("{'color': '#ffcc00'}"));
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));   // saved, and the library re-read
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).name, QStringLiteral("Ours Christmas"));
    }

    // A number being typed survives a style save landing meanwhile, and is saved on leaving.
    void aFadeLengthBeingTypedSurvivesASaveAndIsKept()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *background = themeItem(window, "backgroundTransition");
        QVERIFY(editor && background);
        const QString id = editor->create("Ours");
        editor->setTransition("background", {{"kind", "fade"}});
        QQuickItem *input = typeInto(window, findItem(background, "transitionMs"), "1250");
        QVERIFY(input);

        editor->setStyle(map("{'color': '#ffcc00'}"));
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));   // saved, and the library re-read
        QCOMPARE(input->property("text").toString(), QStringLiteral("1250"));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).transitions.background.ms, 1250);
    }

    // Closing doesn't take focus out of a field, so the close does: a number being typed is saved.
    void aSafeAreaBeingTypedIsSavedOnClose()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString id = editor->create("Ours");
        QVERIFY(typeInto(window, themeItem(window, "safeAreaX"), "7"));

        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        window->close();
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).safeAreaX, 0.07);
    }

    // #161: a stage template picked in the list is edited on a stage-shaped canvas: one frame
    // per box, a click on a box selects it, and Add box adds one.
    void aStageTemplateIsEditedOnItsOwnCanvas()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString band = editor->create("Band", "stage");
        editor->create("Ours");
        QVERIFY(!themeItem(window, "template_" + band));   // not among the lyrics

        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = themeItem(window, "stageTemplate_" + band)));
        QVERIFY(entry->isEnabled());
        click(window, entry);
        QCOMPARE(editor->templateId(), band);
        auto *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY(preview);
        QTRY_VERIFY(preview->isVisible());
        QTRY_COMPARE(findItem(preview, "stageText_current")->property("text").toString(), editor->sampleText());

        // Default's first box is selected; another box is a click away.
        QVERIFY(themeItem(window, "regionFrame"));
        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = themeItem(window, "stageBox_title")));
        click(window, title);
        QCOMPARE(editor->regionId(), QStringLiteral("title"));

        // One press on a box that isn't selected selects it and drags it.
        auto *clock = themeItem(window, "stageBox_clock");
        auto *canvas = themeItem(window, "templatePreview");
        QVERIFY(clock && canvas);
        const QPoint from = clock->mapToScene(QPointF(clock->width() / 2, clock->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-int(canvas->width() / 10), int(canvas->height() / 10));
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        const QRectF moved = editor->regions()[2].toMap().value("style").value<RegionStyle>().frame;
        const QRectF before = builtInStageTemplate().region("clock")->style.frame;
        QVERIFY2(qAbs(moved.x() - (before.x() - 0.1)) < 0.01 && qAbs(moved.y() - (before.y() + 0.1)) < 0.01,
                 qPrintable(QStringLiteral("%1, %2").arg(moved.x()).arg(moved.y())));

        auto *add = themeItem(window, "addBox");
        QVERIFY(add);
        QCOMPARE(add->property("tooltipText").toString(), QStringLiteral("Add box"));
        click(window, add);
        QQuickItem *notes = nullptr;
        QTRY_VERIFY((notes = findItem(window->contentItem(), "addStageBox_notes")) && notes->isVisible());
        click(window, notes);
        QTRY_COMPARE(editor->regionId(), QStringLiteral("notes"));
        QCOMPARE(editor->regions().size(), builtInStageTemplate().regions.size() + 1);
        QVERIFY(themeItem(window, "stageBox_notes"));

        auto *remove = themeItem(window, "removeBox");
        QVERIFY(remove && remove->isEnabled());
        click(window, remove);
        QCOMPARE(editor->regions().size(), builtInStageTemplate().regions.size());
        click(window, themeItem(window, "stageBox_clock"));
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        QTest::keyClick(window, Qt::Key_Delete);   // as the trash button (#553)
        QCOMPARE(editor->regions().size(), builtInStageTemplate().regions.size() - 1);
        QVERIFY(!themeItem(window, "stageBox_clock"));

        // A lyrics template goes back to the lyrics preview with its one frame.
        click(window, themeItem(window, "template_" + idText(builtInLyricsTemplateId())));
        QCOMPARE(editor->kind(), QStringLiteral("lyrics"));
        QTRY_VERIFY(!themeItem(window, "stageTemplatePreview"));
        QVERIFY(themeItem(window, "canvasSafeAreaGuide"));
        QVERIFY(!themeItem(window, "regionSource")->isVisible());

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            click(window, themeItem(window, "stageTemplate_" + band));
            QTest::qWait(300);
            window->grabWindow().save(dir + "/stage-template-editor.png");
        }
    }

    // In a stage template's Objects list, a click selects a box, the eye button hides it, a
    // double-click renames it, and a drag moves it (#522).
    void theStageObjectsListReachesTheEditor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QQuickItem *objects = nullptr;
        QTRY_VERIFY((objects = themeItem(window, "templateObjects")) && objects->isVisible());

        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = themeItem(window, "templateObject_title")));
        click(window, title);
        QCOMPARE(editor->regionId(), QStringLiteral("title"));

        // Once the box is hidden, the stage preview doesn't draw it, and its caption says it's hidden.
        click(window, themeItem(window, "templateObjectVisibility_clock"));
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        QTRY_VERIFY(!findItem(themeItem(window, "stageTemplatePreview"), "stageText_clock"));
        QVERIFY(themeItem(window, "stageCaption_clock")->property("text").toString().endsWith("hidden"));
        click(window, themeItem(window, "templateObjectVisibility_clock"));
        QTRY_VERIFY(findItem(themeItem(window, "stageTemplatePreview"), "stageText_clock"));

        title = themeItem(window, "templateObject_title");
        QTest::mouseDClick(window, Qt::LeftButton, {}, title->mapToScene(QPointF(20, title->height() / 2)).toPoint());
        QQuickItem *rename = nullptr;
        QTRY_VERIFY((rename = themeItem(window, "templateObjectRename_title")) && rename->hasActiveFocus());
        for (const QChar c : QStringLiteral("Song"))
            QTest::keyClick(window, c.toLatin1());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(editor->regionName(), QStringLiteral("Song"));
        QCOMPARE(editor->regionId(), QStringLiteral("title"));

        // A rename open while an undo from the menu bar reorders the rows is saved to the box
        // that was double-clicked, not the one that moves into its row.
        editor->selectRegion("clock");
        editor->moveRegion(-1);
        QCOMPARE(regionIds(*editor), (QStringList{"group", "clock", "title", "current", "next"}));
        QQuickItem *clockRow = nullptr;
        QTRY_VERIFY((clockRow = themeItem(window, "templateObject_clock")));
        QTest::mouseDClick(window, Qt::LeftButton, {}, clockRow->mapToScene(QPointF(20, clockRow->height() / 2)).toPoint());
        QTRY_VERIFY((rename = themeItem(window, "templateObjectRename_clock")) && rename->hasActiveFocus());
        for (const QChar c : QStringLiteral("Time"))
            QTest::keyClick(window, c.toLatin1());
        editor->undo();
        QCOMPARE(regionIds(*editor), (QStringList{"group", "title", "clock", "current", "next"}));
        auto nameOf = [editor](const QString &id) {
            for (const QVariant &r : editor->regions()) {
                if (r.toMap().value("id") == id)
                    return r.toMap().value("name").toString();
            }
            return QString();
        };
        QTRY_COMPARE(nameOf("clock"), QStringLiteral("Time"));
        QCOMPARE(nameOf("title"), QStringLiteral("Song"));

        // After a drag up one row, "current" no longer draws under the clock box.
        QCOMPARE(regionIds(*editor), (QStringList{"group", "title", "clock", "current", "next"}));
        QQuickItem *current = themeItem(window, "templateObject_current");
        QVERIFY(current);
        const QPoint from = current->mapToScene(QPointF(30, current->height() / 2)).toPoint();
        const QPoint to = from - QPoint(0, int(current->height()));
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QTRY_COMPARE(regionIds(*editor), (QStringList{"group", "title", "current", "clock", "next"}));
        QCOMPARE(editor->regionId(), QStringLiteral("current"));
    }

    // In an Objects list long enough to scroll, a row drag still moves the box, not the list (#522).
    void aRowDragReordersALongObjectsList()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        for (int i = 0; i < 5; ++i)
            editor->addRegion("fixed_text");
        QCOMPARE(editor->regions().size(), 10);
        QQuickItem *list = nullptr;
        QTRY_VERIFY((list = themeItem(window, "templateObjectsList")) && list->height() > 0);
        window->grabWindow();
        QVERIFY2(list->property("contentHeight").toReal() > list->height(), "the list doesn't scroll");
        QCOMPARE(list->property("contentY").toReal(), 0.0);

        const QStringList before = regionIds(*editor);
        QQuickItem *title = themeItem(window, "templateObject_title");
        QVERIFY(title);
        const QPoint from = title->mapToScene(QPointF(30, title->height() / 2)).toPoint();
        const QPoint to = from + QPoint(0, int(title->height()));
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QStringList expected = before;
        expected.move(1, 2);
        QTRY_COMPARE(regionIds(*editor), expected);
        QCOMPARE(list->property("contentY").toReal(), 0.0);
    }

    // A group pill sets its own text color and has no outline, so a note explaining why replaces
    // those controls (#519).
    void aPillBoxShowsWhyItHasNoTextColor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        openTab(window, 2);
        editor->selectRegion("group");
        QQuickItem *note = nullptr;
        QTRY_VERIFY((note = themeItem(window, "textColorNote")) && note->isVisible());
        QVERIFY(!themeItem(window, "textColorRow")->isVisible());
        QVERIFY(!themeItem(window, "outlineSectionHeader")->isVisible());

        editor->selectRegion("title");
        QTRY_VERIFY(themeItem(window, "textColorRow")->isVisible());
        QVERIFY(themeItem(window, "outlineSectionHeader")->isVisible());
        QVERIFY(!note->isVisible());
    }

    // A box at the screen's edge keeps its handles and caption visible on the pasteboard (#522).
    // A stage template shows the safe area that the align buttons use, and the user can set it.
    void theStageCanvasShowsItsEdgesAndSafeArea()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        editor->selectRegion("group");
        editor->setStyle(map("{'frame': {'x': 0, 'y': 0}}"));
        QVERIFY(editor->warnings().isEmpty());

        auto *pasteboard = themeItem(window, "canvasViewport");
        auto *screen = themeItem(window, "templatePreview");
        QQuickItem *handle = nullptr;
        QTRY_VERIFY((handle = findItem(themeItem(window, "regionFrame"), "handle_nw")));
        window->grabWindow();
        QVERIFY(!sceneRect(screen).contains(sceneRect(handle)));
        QVERIFY(sceneRect(pasteboard).contains(sceneRect(handle)));
        auto *caption = themeItem(window, "stageCaption_group");
        QVERIFY(caption);
        QVERIFY(sceneRect(caption).bottom() <= sceneRect(screen).top() + 0.5);
        QVERIFY(sceneRect(pasteboard).contains(sceneRect(caption)));

        // A hidden box's outline and caption draw over the stage's opaque background, and a press
        // where no shown box covers it selects it.
        editor->selectRegion("clock");
        editor->setRegionHidden(true);
        editor->selectRegion("title");
        QQuickItem *clock = nullptr;
        QTRY_VERIFY((clock = themeItem(window, "stageBox_clock")) && clock->property("hidden").toBool());
        QQuickItem *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY2(drawnOver(clock, preview), "a hidden box is drawn under the stage preview");
        click(window, clock);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));

        // The guide draws on top of the stage's opaque background, not under it.
        auto *guide = themeItem(window, "canvasSafeAreaGuide");
        QVERIFY(guide && guide->isVisible());
        QVERIFY2(drawnOver(guide, preview), "the safe-area guide is drawn under the stage preview");
        openTab(window, 0);
        QQuickItem *sides = scrolledTo(window, themeItem(window, "safeAreaX"));
        QVERIFY(sides && sides->isVisible());
        QVERIFY(typeInto(window, sides, "5"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(editor->safeAreaX(), 0.05);
    }

    // Theme mode's box controls add, name, move and delete a lyrics template's text boxes (#397).
    // A stage box's source and clock controls stay hidden.
    void aLyricsTemplatesBoxControlsReachTheEditor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");

        QQuickItem *add = nullptr;
        QTRY_VERIFY((add = themeItem(window, "addBox")) && add->isVisible());
        QCOMPARE(add->property("tooltipText").toString(), QStringLiteral("Add text box"));
        QVERIFY(!themeItem(window, "regionSource")->isVisible());
        auto *remove = themeItem(window, "removeBox");
        QVERIFY(remove && !remove->isEnabled());   // "main" stays
        click(window, add);
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text"));
        QTRY_VERIFY(remove->isEnabled());

        auto *text = themeItem(window, "fixedText");
        QTRY_VERIFY(text->isVisible());   // adding a box opens the Box tab
        text->setProperty("text", "Sing along");
        QVERIFY(QMetaObject::invokeMethod(text, "textEdited"));
        QCOMPARE(editor->fixedText(), QStringLiteral("Sing along"));

        // A name being typed survives the last edit's save, and a button commits it.
        auto *name = themeItem(window, "regionName");
        QVERIFY(name);
        QCOMPARE(name->property("text").toString(), QStringLiteral("Text"));
        name->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        for (const char c : QByteArray("Label"))
            QTest::keyClick(window, c);
        editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(editor->flush());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Label"));

        auto *up = themeItem(window, "moveBoxUp");
        auto *down = themeItem(window, "moveBoxDown");
        QVERIFY(up && down);
        QTRY_VERIFY(up->isEnabled() && !down->isEnabled());
        click(window, up);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        QCOMPARE(editor->regionName(), QStringLiteral("Label"));
        QTRY_VERIFY(down->isEnabled() && !up->isEnabled());
        click(window, down);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // Picking another box commits the name being typed to the box it was typed for.
        name->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        for (const char c : QByteArray("Footer"))
            QTest::keyClick(window, c);
        auto *panel = themeItem(window, "textStylePanel");
        QVERIFY(panel);
        QVERIFY(QMetaObject::invokeMethod(panel, "regionChosen", Q_ARG(QString, "main")));
        QCOMPARE(editor->regionId(), QStringLiteral("main"));
        QCOMPARE(editor->regions().last().toMap().value("name").toString(), QStringLiteral("Footer"));
        QTRY_COMPARE(name->property("text").toString(), QStringLiteral("Lyrics"));
        editor->selectRegion("text");

        click(window, remove);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // Edit Stage… (#559) picks the template, not a box, even if it was selected already with a box the
    // user picked earlier.
    void theEditStageButtonDisarmsTheDeleteKey()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        stage->choose(editor->create("Band", "stage"));
        editor->addRegion("clock");
        const QStringList boxes = regionIds(*editor);
        window->grabWindow();
        click(window, themeItem(window, "regionFrame"));
        QVERIFY(themeItem(window, "themeView")->property("boxArmed").toBool());

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        click(window, findItem(window->contentItem(), "toolbarEditStageButton"));
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(regionIds(*editor), boxes);
    }

    // Delete or Backspace on the canvas removes the selected box, as the trash button does (#553).
    // The key doesn't remove a box that can't be removed. A key typed in a field goes to the field.
    void theDeleteKeyRemovesTheSelectedBox()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString ours = editor->create("Ours");
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);

        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text"));
        click(window, frame);
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(regionIds(*editor), QStringList{"main"});

        // The key can't remove "main", so it removes nothing and logs no warning.
        QCOMPARE(editor->regionId(), QStringLiteral("main"));
        click(window, frame);
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
        QVERIFY(editor->warnings().isEmpty());

        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text"));
        openTab(window, 1);
        auto *name = themeItem(window, "regionName");
        QVERIFY(name);
        QTRY_VERIFY(name->isVisible());
        name->forceActiveFocus();
        QVERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Delete);      // nothing after the caret
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(name->property("text").toString(), QStringLiteral("Tex"));
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        // When a focused control doesn't accept the key, the view receives it.
        openTab(window, 2);
        auto *font = themeItem(window, "fontFamily");
        QVERIFY(font);
        font->forceActiveFocus();
        QVERIFY(font->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // The key pressed with a modifier belongs to another command and removes nothing.
        click(window, frame);
        QTest::keyClick(window, Qt::Key_Backspace, Qt::ControlModifier);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // Holding the key removes only the selected box. The box selected after it stays.
        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regions().size(), 3);
        click(window, frame);
        QTest::keyPress(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, {}, true);
        QCoreApplication::sendEvent(window, &repeat);
        QTest::keyRelease(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        // A second press leaves the box the removal selected: the user didn't pick it.
        QCOMPARE(editor->regionId(), QStringLiteral("text"));
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        // A box added with the removed box's id wasn't picked either.
        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text2"));
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text", "text2"}));
        editor->removeRegion();
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // Opening a template selects its first box, which the user didn't pick, so the key
        // leaves it until a box is pressed.
        editor->moveRegion(-1);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        editor->create("Other");
        click(window, themeItem(window, "template_" + ours));
        QTRY_COMPARE(editor->templateId(), ours);
        QVERIFY(editor->regionRemovable());
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        // The template was picked, so the key asks about the template instead (#557).
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QTRY_VERIFY(confirm->property("opened").toBool());
        QCOMPARE(confirm->property("title").toString(), QStringLiteral("Delete \"Ours\"?"));
        QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
        QTRY_VERIFY(!confirm->property("visible").toBool());
        const QString builtIn = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);
        click(window, themeItem(window, "template_" + builtIn));
        QTRY_COMPARE(editor->templateId(), builtIn);
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!confirm->property("visible").toBool());
        QVERIFY(editor->setProperty("templateId", ours));
        click(window, themeItem(window, "duplicateTemplateButton"));
        QTRY_VERIFY(editor->templateId() != ours);
        QVERIFY(editor->regionRemovable());
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        click(window, frame);
        click(window, themeItem(window, "template_" + editor->templateId()));   // already open
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // Changing tabs, or opening or closing the sample text, disarms the Delete key: the user has moved
    // on from the box. Picking a box also leaves the Template tab, and that keeps the key armed.
    void aTabOrDrawerChangeDisarmsTheDeleteKey()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        editor->addRegion("fixed_text");
        const QStringList both{"main", "text"};
        QCOMPARE(regionIds(*editor), both);
        auto *toggle = themeItem(window, "sampleTextToggle");
        auto *inspector = themeItem(window, "templateInspector");
        QVERIFY(toggle && inspector);

        const auto pickThen = [&](const std::function<void()> &change) {
            click(window, themeItem(window, "templateObject_text"));
            change();
            QTest::keyClick(window, Qt::Key_Delete);
        };
        pickThen([&] { openTab(window, 1); });
        QCOMPARE(regionIds(*editor), both);
        pickThen([&] { click(window, toggle); });   // opens the drawer
        QCOMPARE(regionIds(*editor), both);
        pickThen([&] { click(window, toggle); });   // closes it
        QCOMPARE(regionIds(*editor), both);

        openTab(window, 0);
        pickThen([&] { QCOMPARE(inspector->property("tab").toString(), QStringLiteral("box")); });
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // The clock format controls call the editor, show only for a clock box, and update the
    // preview's clock (#394).
    void theClockControlsReachTheEditor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        openTab(window, 1);
        editor->selectRegion("title");
        QQuickItem *hours = nullptr;
        QTRY_VERIFY((hours = themeItem(window, "clockHoursChoice")));
        QVERIFY(!hours->isVisible());
        editor->selectRegion("clock");
        QTRY_VERIFY(hours->isVisible());

        hours->setProperty("currentIndex", 0);
        QMetaObject::invokeMethod(hours, "activated", Q_ARG(int, 0));
        QCOMPARE(editor->clockFormat().value("twelveHour").toBool(), true);
        auto *amPm = themeItem(window, "clockAmPm");
        QVERIFY(amPm);
        QTRY_VERIFY(amPm->isEnabled());
        click(window, amPm);
        QCOMPARE(editor->clockFormat().value("amPm").toBool(), false);
        auto *seconds = themeItem(window, "clockSeconds");
        QVERIFY(seconds);
        click(window, seconds);
        QCOMPARE(editor->clockFormat().value("seconds").toBool(), false);

        // 12-hour with no AM/PM and no seconds: "1:05".
        auto *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY(preview);
        static const QRegularExpression shortClock(QStringLiteral("^(1[0-2]|[1-9]):[0-5][0-9]$"));
        QTRY_VERIFY2(shortClock.match(findItem(preview, "stageText_clock")->property("text").toString()).hasMatch(),
                     qPrintable(findItem(preview, "stageText_clock")->property("text").toString()));

        hours->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(hours, "activated", Q_ARG(int, 1));
        QCOMPARE(editor->clockFormat().value("twelveHour").toBool(), false);
        QTRY_VERIFY(!amPm->isEnabled());   // a 24-hour clock has no AM/PM
    }

    // Edits in the background swatch and the fixed-text field update the editor. The text field shows
    // only for a fixed-text box, and the preview draws both (#395).
    void theBackgroundAndFixedTextControlsReachTheEditor()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");

        QQuickItem *swatch = nullptr;
        QTRY_VERIFY((swatch = themeItem(window, "stageBackgroundSwatch")));
        QTRY_VERIFY(swatch->isVisible());
        auto *dialog = window->findChild<QObject *>("stageBackgroundDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(swatch, "clicked"));
        dialog->setProperty("selectedColor", QColor("#336699"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(editor->backgroundColor(), QStringLiteral("#336699"));
        auto *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY(preview);
        QTRY_COMPARE(findItem(preview, "stageBackground")->property("color").value<QColor>(), QColor("#336699"));

        openTab(window, 1);
        editor->selectRegion("title");
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = themeItem(window, "fixedText")));
        QVERIFY(!field->isVisible());
        editor->addRegion("fixed_text");
        QTRY_VERIFY(field->isVisible());
        QCOMPARE(field->property("text").toString(), QStringLiteral("Text"));
        field->setProperty("text", "NEXT");
        QVERIFY(QMetaObject::invokeMethod(field, "textEdited"));
        QCOMPARE(editor->fixedText(), QStringLiteral("NEXT"));
        QTRY_COMPARE(findItem(preview, "stageText_fixed_text")->property("text").toString(), QStringLiteral("NEXT"));
    }

    // #217 review: pressing another box takes focus out of a field first, so a value being typed
    // lands on the box it was typed for, and the next Enter can't apply it to the other box.
    void aValueBeingTypedStaysWithItsBox()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QCOMPARE(editor->regionId(), QStringLiteral("group"));
        const QRectF nextBefore = frameOf(editor, "next");
        openTab(window, 1);
        QVERIFY(typeInto(window, themeItem(window, "boxStepper_x"), "576"));   // 30% of 1920
        click(window, themeItem(window, "stageBox_next"));
        QCOMPARE(editor->regionId(), QStringLiteral("next"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(frameOf(editor, "group").x(), 0.3);
        QCOMPARE(frameOf(editor, "next"), nextBefore);
    }

    // A stage box and its text follow a drag before the template changes, once, on release (#200).
    void aStageBoxDragPreviewsUntilRelease()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Band", "stage");
        QQuickItem *box = nullptr;
        QTRY_VERIFY((box = themeItem(window, "stageBox_clock")) && box->width() > 0);
        QQuickItem *text = themeItem(window, "stageText_clock");
        auto *canvas = themeItem(window, "templatePreview");
        QVERIFY(text && canvas);
        const QRectF before = frameOf(editor, "clock");
        const qreal boxX = box->mapToScene(QPointF(0, 0)).x();
        const qreal textX = text->mapToScene(QPointF(0, 0)).x();

        QSignalSpy edits(editor, &TemplateEditor::historyChanged);
        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-int(canvas->width() / 10), 0);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 5);
        QTRY_VERIFY(box->mapToScene(QPointF(0, 0)).x() < boxX - 10);
        QVERIFY(text->mapToScene(QPointF(0, 0)).x() < textX - 10);
        QCOMPARE(edits.count(), 0);
        QCOMPARE(frameOf(editor, "clock"), before);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(edits.count(), 1);   // not templateChanged: the delayed save emits that too (#527)
        QVERIFY(qAbs(frameOf(editor, "clock").x() - (before.x() - 0.1)) < 0.01);
    }

    // Choosing another box mid-drag cancels the drag: nothing moves on release.
    void choosingAnotherBoxMidDragCancelsIt()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Band", "stage");
        QQuickItem *box = nullptr;
        QTRY_VERIFY((box = themeItem(window, "stageBox_next")) && box->width() > 0);
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);
        const QRectF next = frameOf(editor, "next");
        const QRectF current = frameOf(editor, "current");

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + QPoint(20, 10));
        QTest::mouseMove(window, from + QPoint(40, 20));
        QTRY_VERIFY(frame->property("dragging").toBool());
        editor->selectRegion("current");
        QVERIFY(!frame->property("dragging").toBool());
        QTest::mouseRelease(window, Qt::LeftButton, {}, from + QPoint(40, 20));
        QCOMPARE(frameOf(editor, "next"), next);
        QCOMPARE(frameOf(editor, "current"), current);
    }

    // #217 review: a box inside the selected one can still be picked and dragged; a press
    // goes to the smallest box under it.
    void aBoxInsideTheSelectedOneCanBePicked()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        editor->addRegion("notes");   // lands inside "current"
        editor->selectRegion("current");
        const QRectF current = frameOf(editor, "current");
        QVERIFY(current.contains(frameOf(editor, "notes")));

        QQuickItem *notes = nullptr;
        QTRY_VERIFY((notes = themeItem(window, "stageBox_notes")));
        click(window, notes);
        QCOMPARE(editor->regionId(), QStringLiteral("notes"));

        // Back to the outer box by pressing it outside the inner one.
        auto *canvas = themeItem(window, "templatePreview");
        QVERIFY(canvas);
        const QPoint outer = canvas->mapToScene(QPointF(canvas->width() * (current.x() + 0.05),
                                                        canvas->height() * (current.y() + 0.05))).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, {}, outer);
        QCOMPARE(editor->regionId(), QStringLiteral("current"));

        // A drag starting on the inner box moves it, not the selected outer one.
        const QRectF notesBefore = frameOf(editor, "notes");
        const QPoint from = notes->mapToScene(QPointF(notes->width() / 2, notes->height() / 2)).toPoint();
        const QPoint to = from + QPoint(int(canvas->width() / 10), 0);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(editor->regionId(), QStringLiteral("notes"));
        QCOMPARE(frameOf(editor, "current"), current);
        QVERIFY2(qAbs(frameOf(editor, "notes").x() - (notesBefore.x() + 0.1)) < 0.01,
                 qPrintable(QString::number(frameOf(editor, "notes").x())));

        // Size decides, not list order: a later, larger box over an earlier one leaves the
        // earlier one pickable.
        editor->setStyle(map("{'frame': {'x': 0, 'y': 0.6, 'w': 1, 'h': 0.4}}"));
        QVERIFY(frameOf(editor, "notes").contains(frameOf(editor, "next")));
        click(window, themeItem(window, "stageBox_next"));
        QCOMPARE(editor->regionId(), QStringLiteral("next"));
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
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->resize(windowWidth, 800);
        QTRY_COMPARE(window->width(), windowWidth);
        auto *editor = window->findChild<TemplateEditor *>();
        for (const QString &hidden : {"sidebar", "rightRail", "toggleRightRail"}) {
            auto *item = window->findChild<QQuickItem *>(hidden);
            QVERIFY2(item && !item->isVisible(), qPrintable(hidden));
        }
        auto *view = window->findChild<QQuickItem *>("themeView");
        auto *left = themeItem(window, "templateListPane");
        auto *canvas = themeItem(window, "templateCanvas");
        auto *right = themeItem(window, "templateInspector");
        QVERIFY(editor && view && left && canvas && right);
        editor->create("Ours");
        // The split view lays out on its own polish, after the window's resize arrives.
        QTRY_COMPARE(qRound(sceneRect(view).width()), windowWidth);
        window->grabWindow();   // runs the layouts' polish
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
             "textHAlignControl", "textVAlignControl"}};
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        for (int tab = 0; tab < tabs.size(); ++tab) {
            openTab(window, tab);
            window->grabWindow();
            fits(right, tabs[tab]);
            if (QTest::currentTestFailed())
                return;
            if (!dir.isEmpty())
                window->grabWindow().save(dir + QStringLiteral("/theme-mode-%1-tab%2.png").arg(windowWidth).arg(tab));
        }
    }

    // A header opens and closes its kind (#554). New works while the kind is closed. A click on a row
    // selects its template.
    void theTemplateListFoldsByKind()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *rows = themeItem(window, "titleTemplateList");
        auto *header = themeItem(window, "titleTemplateHeader");
        QVERIFY(editor && rows && header);
        QVERIFY(themeItem(window, "templateList")->isVisible());   // the selected template's kind
        QVERIFY(!rows->isVisible());
        click(window, header);
        QTRY_VERIFY(rows->isVisible());
        click(window, themeItem(window, "titleTemplate_" + idText(builtInTitleTemplateId())));
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));
        click(window, header);
        QTRY_VERIFY(!rows->isVisible());
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));

        // A disabled button does nothing, and the click doesn't reach the header under it.
        auto *remove = themeItem(window, "deleteTitleTemplateButton");
        QVERIFY(remove && !remove->isEnabled());   // a built-in is selected
        click(window, remove);
        QVERIFY(!editor->openKinds().contains("title"));

        click(window, themeItem(window, "newTitleTemplateButton"));
        QCOMPARE(editor->name(), QStringLiteral("New title template"));
        QTRY_VERIFY(rows->isVisible());
        QVERIFY(themeItem(window, "titleTemplate_" + editor->templateId())->isVisible());
    }

    // The Template tab has the template's controls (#554). The Box and Text tabs have the selected
    // box's controls.
    // Picking a box while the Template tab is open switches to Box or Text, whichever was used last.
    // New goes back to the Template tab.
    void eachInspectorTabShowsItsControls()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        const QStringList controls{"templateName", "regionName", "fontFamily"};
        const auto shown = [&] {
            window->grabWindow();
            QStringList names;
            for (const QString &name : controls) {
                if (themeItem(window, name)->isVisible())
                    names << name;
            }
            return names;
        };
        QCOMPARE(shown(), QStringList{"templateName"});

        click(window, themeItem(window, "templateObject_main"));
        QCOMPARE(shown(), QStringList{"fontFamily"});
        QVERIFY(!themeItem(window, "templateObjectVisibility_main")->isVisible());   // only the stage hides boxes
        openTab(window, 1);
        QCOMPARE(shown(), QStringList{"regionName"});
        openTab(window, 0);
        QCOMPARE(shown(), QStringList{"templateName"});
        click(window, themeItem(window, "regionFrame"));
        QCOMPARE(shown(), QStringList{"regionName"});
        click(window, themeItem(window, "newTemplateButton"));
        QCOMPARE(shown(), QStringList{"templateName"});
    }

    // Adding a box opens the Box tab on it. A refused add doesn't change the tab, since the old box is
    // still selected.
    void onlyAnAddedBoxOpensTheBoxTab()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        while (editor->regions().size() < templatelimits::kRegions - 1)
            editor->addRegion("fixed_text");
        auto *inspector = themeItem(window, "templateInspector");
        QVERIFY(inspector);
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("template"));
        click(window, themeItem(window, "addBox"));
        QCOMPARE(editor->regions().size(), templatelimits::kRegions);
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("box"));

        openTab(window, 0);
        click(window, themeItem(window, "addBox"));
        QCOMPARE(editor->regions().size(), templatelimits::kRegions);
        QVERIFY(!editor->warnings().isEmpty());
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("template"));
    }

    // Changing tabs applies a value being typed in the tab that hides.
    void aValueBeingTypedIsAppliedWhenItsTabCloses()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        QVERIFY(typeInto(window, themeItem(window, "safeAreaX"), "7"));
        openTab(window, 2);
        QCOMPARE(editor->safeAreaX(), 0.07);
    }

    void theInspectorsShowButtonReturnsToShow()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        click(window, themeItem(window, "editBackToShow"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QTRY_VERIFY(window->findChild<QQuickItem *>("sidebar")->isVisible());
        QVERIFY(window->findChild<QQuickItem *>("rightRail")->isVisible());
    }

    // The canvas pans when it's zoomed in, but a press on a box drags the box (#554).
    void aStageBoxDragsOnAZoomedCanvas()
    {
        QQuickWindow *window = themeViewAlone();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *canvas = themeItem(window, "templateCanvas");
        auto *viewport = themeItem(window, "canvasViewport");
        QVERIFY(editor && canvas && viewport);
        editor->create("Band", "stage");
        editor->selectRegion("next");
        editor->setStyle(map("{'frame': {'x': 0.1, 'y': 0.1, 'w': 0.1, 'h': 0.1}}"));
        canvas->setProperty("zoomScale", 1.0);
        QTRY_VERIFY(viewport->property("interactive").toBool());
        window->grabWindow();
        const QPointF panned(viewport->property("contentX").toReal(), viewport->property("contentY").toReal());
        const QPoint from = themeItem(window, "stageBox_next")->mapToScene(QPointF(60, 30)).toPoint();
        QVERIFY(sceneRect(viewport).contains(from));
        QTest::mousePress(window, Qt::LeftButton, Qt::AltModifier, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::AltModifier, from + QPoint(96, 0) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::AltModifier, from + QPoint(96, 0));
        QVERIFY2(qAbs(frameOf(editor, "next").x() - 0.15) < 0.002, qPrintable(QString::number(frameOf(editor, "next").x())));
        QCOMPARE(QPointF(viewport->property("contentX").toReal(), viewport->property("contentY").toReal()), panned);
    }

private:
    static QRectF frameOf(TemplateEditor *editor, const QString &regionId)
    {
        for (const QVariant &r : editor->regions()) {
            if (r.toMap().value("id").toString() == regionId)
                return r.toMap().value("style").value<RegionStyle>().frame;
        }
        return {};
    }

    // Creates a template and lays the window out. The canvas moves when the built-in template's note
    // disappears, so a test that uses positions on the canvas must call this first.
    static void createLaidOut(QQuickWindow *window, TemplateEditor *editor, const QString &name,
                              const QString &kind = QStringLiteral("lyrics"))
    {
        editor->create(name, kind);
        window->grabWindow();
    }

    // Lays the window out first (grabWindow runs the layouts' polish), so a row just added is
    // where it's drawn.
    static void click(QQuickWindow *window, QQuickItem *item)
    {
        QVERIFY(item);
        window->grabWindow();
        QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }

    // Types `text` into a VStepper's text field to replace its contents. The field keeps focus afterward.
    // Returns the field.
    static QQuickItem *typeInto(QQuickWindow *window, QQuickItem *stepper, const QString &text)
    {
        auto *input = stepper ? findItem(stepper, QStringLiteral("valueInput")) : nullptr;
        if (!input)
            return nullptr;
        input->forceActiveFocus();
        if (!input->hasActiveFocus())
            return nullptr;
        QMetaObject::invokeMethod(input, "selectAll");
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
        return input->property("text").toString() == text ? input : nullptr;
    }

    // Opens the inspector tab at `index` in Theme mode. 0 is Template, 1 is Box and 2 is Text.
    static void openTab(QQuickWindow *window, int index)
    {
        QVERIFY(QMetaObject::invokeMethod(themeItem(window, QStringLiteral("inspectorTabs")), "activated", Q_ARG(int, index)));
    }

    // Scrolls `item`'s inspector tab until `item` is at the top, or as far as the tab can scroll.
    static QQuickItem *scrolledTo(QQuickWindow *window, QQuickItem *item)
    {
        QQuickItem *flickable = item;
        while (flickable && !flickable->inherits("QQuickFlickable"))
            flickable = flickable->parentItem();
        auto *content = flickable ? flickable->property("contentItem").value<QQuickItem *>() : nullptr;
        if (!content)
            return nullptr;
        window->grabWindow();   // lays the tab out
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
    static QQuickItem *themeItem(QQuickWindow *window, const QString &name)
    {
        QQuickItem *view = findItem(window->contentItem(), QStringLiteral("themeView"));
        return view ? findItem(view, name) : nullptr;
    }

    // ThemeView alone in a window, or null. It loads faster than the operator window. A test that
    // needs the operator window's modes, keys, menus or close uses themeMode.
    QQuickWindow *themeViewAlone()
    {
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    id: win\n"
                          "    width: 1280; height: 800; visible: true\n"
                          "    DeleteShortcut { target: win }\n"
                          "    ThemeView { anchors.fill: parent }\n"
                          "}\n", {});
        m_window.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!m_window || !QTest::qWaitForWindowExposed(m_window.get())) {
            qWarning("%s", qPrintable(component.errorString()));
            return nullptr;
        }
        m_window->grabWindow();   // lays the panes out
        return m_window.get();
    }

    // The operator window in Theme mode, or null.
    QQuickWindow *themeMode()
    {
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            return nullptr;
        QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "theme"));
        window->grabWindow();   // lays the panes out where the sidebar and the rail were
        return window->property("mode").toString() == QStringLiteral("theme") ? window : nullptr;
    }

    std::unique_ptr<QQuickWindow> m_window;   // themeViewAlone's
};

QTEST_MAIN(ThemeViewTest)
#include "tst_themeview.moc"
