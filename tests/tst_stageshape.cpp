#include "output/previewlayout.h"
#include "output/stagelayout.h"
#include "template/template.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlProperty>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "templateharness.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QJsonObject object(const QByteArray &json) { return QJsonDocument::fromJson(json).object(); }

// Returns a template file of `kind` with only the required keys, plus the given "shape" unless it's undefined.
QByteArray templateFile(const QString &kind, const QJsonValue &shape = QJsonValue::Undefined)
{
    QJsonObject o{{"format", "visualis-template"}, {"version", 1}, {"name", "Band"}, {"kind", kind}};
    if (!shape.isUndefined())
        o["shape"] = shape;
    return QJsonDocument(o).toJson();
}

} // namespace

// A stage layout can have its own shape, such as 4:3 for a stage monitor (#437).
class StageShapeTest : public TemplateHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initTemplates());
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nTemplateEditor {}", {});
        m_editor.reset(qobject_cast<TemplateEditor *>(component.create()));
        QVERIFY2(m_editor, qPrintable(component.errorString()));
    }

    void cleanup()
    {
        m_editor.reset();
        m_window.reset();
        m_engine.reset();
        QSettings().clear();
    }

    void aShapeRoundTrips_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<double>("aspect");
        QTest::newRow("16:9") << "16:9" << 1.7778;
        QTest::newRow("4:3") << "4:3" << 1.3333;
        QTest::newRow("9:16") << "9:16" << 0.5625;
        QTest::newRow("not in the menu") << "7:5" << 1.4;
        QTest::newRow("a display's pixels") << "1366:768" << 1.7786;
        QTest::newRow("the widest") << "10:1" << 10.0;
        QTest::newRow("the tallest") << "1:10" << 0.1;
    }
    void aShapeRoundTrips()
    {
        QFETCH(QString, name);
        QFETCH(double, aspect);
        const TemplateJsonResult r = templateFromJson(templateFile("stage", name));
        QVERIFY2(r.tmpl && r.warnings.isEmpty() && r.kept.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->shape.name(), name);
        QVERIFY(qAbs(r.tmpl->shape.aspect() - aspect) < 0.0001);

        Template t;   // written from the value, not from the key it was read with
        t.kind = TemplateKind::Stage;
        t.shape = r.tmpl->shape;
        QCOMPARE(object(templateToJson(t))["shape"].toString(), name);
    }

    // A layout with no shape fills the screen it's on, as every layout did before shapes were added. It saves
    // without the key.
    void aLayoutWithNoSizeFillsTheScreen()
    {
        const TemplateJsonResult r = templateFromJson(templateFile("stage"));
        QVERIFY2(r.tmpl && r.warnings.isEmpty() && r.kept.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QVERIFY(r.tmpl->shape.isNull());
        QCOMPARE(TemplateShape{}.aspect(), 0.0);
        QCOMPARE(TemplateShape{}.name(), QString());
        QVERIFY(builtInStageTemplate().shape.isNull());
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("shape"));
    }

    // A shape that can't be read is reported, and the layout fills the screen. The next save removes the shape.
    void aBadSizeIsReportedAndDropped_data()
    {
        QTest::addColumn<QJsonValue>("shape");
        for (const char *bad : {"", "wide", "4", "4:", "4:3:2", "0:3", "4:0", "-4:3", "4.5:3", " 4:3", "4:3\n", "11:1", "1:11",
                                "99999999999:99999999999"})
            QTest::addRow("\"%s\"", bad) << QJsonValue(bad);
        QTest::newRow("a number") << QJsonValue(1.5);
        QTest::newRow("an object") << QJsonValue(QJsonObject{{"w", 4}, {"h", 3}});
    }
    void aBadSizeIsReportedAndDropped()
    {
        QFETCH(QJsonValue, shape);
        const TemplateJsonResult r = templateFromJson(templateFile("stage", shape));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("template.shape"), qPrintable(r.warnings[0]));
        QVERIFY(r.tmpl->shape.isNull());
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("shape"));
    }

    // A lower third always has the output's shape. If it has a shape set, that is reported and the next save removes it.
    void aLowerThirdsSizeIsReportedAndDropped()
    {
        const TemplateJsonResult r = templateFromJson(templateFile("lower_third", "4:3"));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QVERIFY(r.tmpl->shape.isNull());
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("template.shape"), qPrintable(r.warnings[0]));
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("shape"));
    }

    // Picking Stage screen always clears the key, even before the first save. It doesn't matter what the file
    // held or what was picked in between.
    void pickingTheStageScreenClearsTheKey_data()
    {
        QTest::addColumn<QStringList>("picks");
        QTest::newRow("at once") << QStringList{""};
        QTest::newRow("after another shape") << QStringList{"4:3", ""};
    }
    void pickingTheStageScreenClearsTheKey()
    {
        QFETCH(QStringList, picks);
        Template band = stageTemplate({});
        band.shape = {7, 5};
        QVERIFY(m_templates->save(band).ok);
        m_editor->select(idText(band.id));
        QCOMPARE(m_editor->shape(), QStringLiteral("7:5"));   // not in the menu, and still shown
        for (const QString &pick : picks)
            m_editor->setShape(pick);
        QVERIFY(m_editor->flush());
        const Template saved = m_templates->templates().value(band.id);
        QVERIFY(saved.shape.isNull());
        QVERIFY(!object(templateToJson(saved)).contains("shape"));
    }

    // The editor offers Stage screen first. Choosing a shape is one undo step, and it saves.
    void theEditorSetsTheShapeInOneUndoStep()
    {
        QStringList shapes, onStage, onAudience;
        for (const QVariant &v : m_editor->shapes()) {
            shapes << v.toMap().value("shape").toString();
            onStage << v.toMap().value("stageName").toString();
            onAudience << v.toMap().value("audienceName").toString();
        }
        QCOMPARE(shapes, (QStringList{"", "16:9", "16:10", "4:3", "3:2", "5:4", "21:9", "32:9", "9:16"}));
        QCOMPARE(onStage, (QStringList{"Stage screen", "16:9", "16:10", "4:3", "3:2", "5:4", "21:9", "32:9", "9:16"}));
        // An audience template is offered the same shapes (#603).
        QCOMPARE(onAudience, (QStringList{"Audience output", "16:9", "16:10", "4:3", "3:2", "5:4", "21:9", "32:9", "9:16"}));

        const QString band = m_editor->create("Band", "stage");
        QCOMPARE(m_editor->shape(), QString());
        QCOMPARE(m_editor->canvasAspect(), 0.0);
        const QVariantList boxes = m_editor->regions();

        m_editor->setShape("4:3");
        m_editor->setShape("5:4");
        QCOMPARE(m_editor->shape(), QStringLiteral("5:4"));
        QCOMPARE(m_editor->canvasAspect(), 1.25);
        QCOMPARE(m_editor->regions(), boxes);   // every box keeps its shares
        QVERIFY(m_editor->flush());
        QCOMPARE(m_templates->templates().value(QUuid::fromString(band)).shape, (TemplateShape{5, 4}));

        m_editor->undo();   // each choice is its own step
        QCOMPARE(m_editor->shape(), QStringLiteral("4:3"));
        m_editor->undo();
        QCOMPARE(m_editor->shape(), QString());
        m_editor->redo();
        QCOMPARE(m_editor->shape(), QStringLiteral("4:3"));

        m_editor->duplicate();
        QCOMPARE(m_editor->shape(), QStringLiteral("4:3"));
    }

    void choosingTheSameShapeChangesNothing()
    {
        m_editor->create("Band", "stage");
        m_editor->setShape("4:3");
        QVERIFY(m_editor->flush());
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setShape("4:3");
        QCOMPARE(changed.count(), 0);
        m_editor->undo();
        QCOMPARE(m_editor->shape(), QString());
    }

    void aShapeThatCantBeUsedIsRefused()
    {
        m_editor->create("Band", "stage");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setShape("wide");
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(changed.count(), 1);   // the menu goes back
        QCOMPARE(m_editor->shape(), QString());

        m_editor->create("Bar", "lower_third");   // always the output's shape
        m_editor->setShape("4:3");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->shape(), QString());

        m_editor->select(idText(builtInStageTemplateId()));
        m_editor->setShape("4:3");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->shape(), QString());
    }

    // The stage output and the rail's preview both follow the template's shape.
    void theLayoutsGiveTheirTemplatesShape()
    {
        Template band = stageTemplate({});
        QVERIFY(m_templates->save(band).ok);
        StageLayout stage(m_templates);
        PreviewLayout preview(m_songs);
        QCOMPARE(stage.layoutAspect(), 0.0);
        QCOMPARE(preview.layoutAspect(), 0.0);
        stage.choose(idText(band.id));
        preview.choose(idText(band.id));
        QCOMPARE(stage.layoutAspect(), 0.0);

        QSignalSpy stageChanged(&stage, &StageLayout::changed), previewChanged(&preview, &PreviewLayout::changed);
        band.shape = {5, 4};
        QVERIFY(m_templates->save(band).ok);
        QCOMPARE(stageChanged.count(), 1);
        QCOMPARE(previewChanged.count(), 1);
        QCOMPARE(stage.layoutAspect(), 1.25);
        QCOMPARE(preview.layoutAspect(), 1.25);
    }

    // The whole layout is drawn at whole pixels, centered and as large as fits. A layout with no shape fills
    // the view exactly at any size, so nothing moves.
    void theLayoutIsAsLargeAsFitsInTheMiddle_data()
    {
        QTest::addColumn<QSizeF>("screen");
        QTest::addColumn<double>("aspect");
        QTest::addColumn<QRectF>("layout");
        QTest::addColumn<QRectF>("box");   // at 0.25, 0.5, 0.5 by 0.25 of the layout
        QTest::newRow("narrower than the screen") << QSizeF(1920, 1080) << 4.0 / 3.0 << QRectF(240, 0, 1440, 1080) << QRectF(600, 540, 720, 270);
        QTest::newRow("wider than the screen") << QSizeF(1024, 768) << 16.0 / 9.0 << QRectF(0, 96, 1024, 576) << QRectF(256, 384, 512, 144);
        QTest::newRow("the screen's shape") << QSizeF(1024, 768) << 4.0 / 3.0 << QRectF(0, 0, 1024, 768) << QRectF(256, 384, 512, 192);
        QTest::newRow("upright") << QSizeF(1920, 1080) << 9.0 / 16.0 << QRectF(656, 0, 608, 1080) << QRectF(808, 540, 304, 270);
        QTest::newRow("no shape") << QSizeF(1920, 1080) << 0.0 << QRectF(0, 0, 1920, 1080) << QRectF(480, 540, 960, 270);
        QTest::newRow("no shape, odd size") << QSizeF(1367, 769) << 0.0 << QRectF(0, 0, 1367, 769) << QRectF(341.75, 384.5, 683.5, 192.25);
    }
    void theLayoutIsAsLargeAsFitsInTheMiddle()
    {
        QFETCH(QSizeF, screen);
        QFETCH(double, aspect);
        QFETCH(QRectF, layout);
        QFETCH(QRectF, box);
        QQuickItem *view = showLayout(stageTemplate({filled("box", QRectF(0.25, 0.5, 0.5, 0.25))}), screen, aspect);
        QVERIFY(view);
        QCOMPARE(rectIn(view, "stageView"), layout);
        QCOMPARE(rectIn(view, "stageFill_box"), box);
        QCOMPARE(findItem(view, "stageView")->clip(), aspect > 0);
    }

    // Text is sized from the layout's height, not the screen's.
    void textIsSizedFromTheLayout()
    {
        TextRegion current = filled("current", QRectF(0, 0, 1, 0.5));
        current.source = RegionSource::CurrentSlide;
        current.style.maxSize = 0.1;
        QQuickItem *view = showLayout(stageTemplate({current}), QSizeF(1024, 768), 16.0 / 9.0);
        QVERIFY(view);
        QCOMPARE(QQmlProperty::read(findItem(view, "stageText_current"), "font.pixelSize").toInt(), 58);   // of 576
    }

    // A picture box keeps the audience's shape, which is 16:9 here, whatever the layout's shape is.
    void aPictureKeepsTheAudiencesShape()
    {
        QVERIFY(m_songs->createFromPaste("Song", kLyrics));
        m_songs->goLive(0);
        TextRegion picture = filled("picture", QRectF(0, 0, 0.5, 1));
        picture.source = RegionSource::CurrentSlideImage;
        QQuickItem *view = showLayout(stageTemplate({picture}), QSizeF(1920, 1080), 4.0 / 3.0);
        QVERIFY(view);
        QTRY_COMPARE(rectIn(view, "stageImage_picture").size(), QSizeF(720, 405));
    }

    // A box rotated by 90 degrees rotates about its own center.
    void aTurnedBoxStaysOnItsCenter()
    {
        TextRegion turned = filled("box", QRectF(0.25, 0.25, 0.5, 0.5));
        turned.style.rotation = 90;
        QQuickItem *view = showLayout(stageTemplate({turned}), QSizeF(1920, 1080), 4.0 / 3.0);
        QVERIFY(view);
        const QRectF drawn = rectIn(view, "stageFill_box");
        QVERIFY2(qAbs(drawn.x() - 690) < 0.01 && qAbs(drawn.y() - 180) < 0.01 && qAbs(drawn.width() - 540) < 0.01
                     && qAbs(drawn.height() - 720) < 0.01, qPrintable(QDebug::toString(drawn)));
    }

    // A box that runs past the layout's edge is cut off there, so the bars show only the background.
    void nothingIsDrawnBesideTheLayout()
    {
        TextRegion across = filled("box", QRectF(0, 0, 0.1, 1));
        across.style.rotation = 90;   // drawn from 228 px left of the screen to 852
        QQuickItem *view = showLayout(stageTemplate({across}), QSizeF(1920, 1080), 4.0 / 3.0,
                                          {{"backgroundColor", QColor("#203040")}});
        QVERIFY(view);
        const QImage image = m_window->grabWindow().scaled(1920, 1080);
        QCOMPARE(image.pixelColor(300, 540), QColor(Qt::red));
        QCOMPARE(image.pixelColor(200, 540), QColor("#203040"));
        QCOMPARE(image.pixelColor(1800, 540), QColor("#203040"));
    }

    // The stage output draws the chosen template at its shape, and draws Default as it did before.
    void theStageOutputDrawsTheShape()
    {
        Template band = stageTemplate({filled("box", QRectF(0, 0, 1, 1))});
        band.shape = {4, 3};
        QVERIFY(m_templates->save(band).ok);
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputWindow");
        m_window.reset(qobject_cast<QQuickWindow *>(component.createWithInitialProperties({{"role", "stage"}})));
        QVERIFY2(m_window, qPrintable(component.errorString()));
        m_window->setGeometry(0, 0, 1920, 1080);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        QQuickItem *stage = nullptr;
        QTRY_VERIFY((stage = findItem(m_window->contentItem(), "stageDisplay")));
        QTRY_COMPARE(rectIn(stage, "stageView"), QRectF(0, 0, 1920, 1080));

        auto *layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        layout->choose(idText(band.id));
        QTRY_COMPARE(rectIn(stage, "stageView"), QRectF(240, 0, 1440, 1080));
    }

    // The rail's preview shows a layout at the shape the monitor does. That is the layout's own shape, or the
    // stage screen's shape when the layout has none. The preview's frame stays 16:9.
    void theRailsPreviewShowsTheShape()
    {
        QSettings().setValue("outputs/stage-aspect", 1.25);
        Template band = stageTemplate({filled("box", QRectF(0, 0, 1, 1))});
        QVERIFY(m_templates->save(band).ok);
        QQuickWindow *window = liveOperatorWindow();
        auto *preview = m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout");
        preview->choose(idText(band.id));
        QQuickItem *loader = item(window, "stagePreviewLoader");
        QTRY_VERIFY(findItem(loader, "stageView"));
        const auto verifyShape = [&](double aspect) {
            const QRectF r = rectIn(loader, "stageView");
            return qAbs(r.height() - loader->height()) <= 0.5 && qAbs(r.width() - loader->height() * aspect) <= 0.5
                   && qAbs(r.center().x() - loader->width() / 2) <= 1;
        };
        QTRY_VERIFY(verifyShape(1.25));
        band.shape = {9, 16};
        QVERIFY(m_templates->save(band).ok);
        QTRY_VERIFY(verifyShape(0.5625));
        QQuickItem *frame = item(window, "livePreviewFrame");
        QVERIFY(qAbs(frame->width() * 9 / 16 - frame->height()) <= 0.5);
    }

    // For a stage template, Theme mode's canvas has the layout's shape, or the stage screen's if it has none.
    // For other kinds of template, the canvas has the audience's shape.
    void theCanvasHasTheLayoutsShape()
    {
        QSettings().setValue("outputs/stage-aspect", 1.25);
        TemplateEditor *editor = openThemeView();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QQuickItem *canvas = themeItem("templateCanvas");
        QVERIFY(canvas);
        const auto artboardAspect = [&] {
            QQuickItem *artboard = themeItem("editSlideArtboard");
            return artboard->width() / artboard->height();
        };
        QTRY_COMPARE(canvas->property("aspect").toDouble(), 1.25);
        QTRY_VERIFY(qAbs(artboardAspect() - 1.25) < 0.01);
        QCOMPARE(editor->canvasAspect(), 1.25);   // places turned boxes

        // Changing the shape keeps the selected box, the zoom and the history.
        editor->selectRegion("clock");
        canvas->setProperty("zoomScale", 0.5);
        editor->setShape("9:16");
        QTRY_VERIFY(qAbs(artboardAspect() - 0.5625) < 0.01);
        QCOMPARE(editor->canvasAspect(), 0.5625);
        QCOMPARE(canvas->property("refWidth").toInt(), 608);
        QCOMPARE(canvas->property("zoomScale").toDouble(), 0.5);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        // The preview and the boxes' outlines cover the same artboard.
        QCOMPARE(themeItem("stageTemplatePreview")->size(), themeItem("editSlideArtboard")->size());
        editor->undo();
        QTRY_COMPARE(canvas->property("aspect").toDouble(), 1.25);

        // An audience template's canvas has the template's shape (#603), or the audience output's if it has none.
        editor->create("Ours");
        QTRY_COMPARE(canvas->property("aspect").toDouble(), 16.0 / 9.0);
        editor->setShape("4:3");
        QTRY_VERIFY(qAbs(artboardAspect() - 4.0 / 3) < 0.01);
        QCOMPARE(editor->canvasAspect(), 4.0 / 3);
        QCOMPARE(editor->preview().shape, (TemplateShape{4, 3}));
        editor->undo();
        QTRY_COMPARE(canvas->property("aspect").toDouble(), 16.0 / 9.0);
    }

    // The canvas keeps the layout's shape at any size (review of #437). 16:9 is 120 by 68 px at its smallest.
    void aSmallCanvasKeepsTheShape()
    {
        TemplateEditor *editor = openThemeView();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QQuickItem *artboard = themeItem("editSlideArtboard");
        QVERIFY(artboard);
        editor->setShape("1:10");
        QTRY_VERIFY2(qAbs(artboard->width() * 10 - artboard->height()) <= 10,
                     qPrintable(QDebug::toString(artboard->size())));
        editor->setShape("16:9");
        QQuickItem *canvas = themeItem("templateCanvas");
        QQmlProperty(canvas, "anchors.fill").reset();
        canvas->setSize({60, 60});
        QTRY_COMPARE(artboard->size(), QSizeF(120, 68));
    }

    // If the canvas changes shape during a drag, it cancels the drag, because the pixels moved are now a
    // different share of the canvas.
    void aDragStopsWhenTheCanvasChangesShape()
    {
        TemplateEditor *editor = openThemeView();
        QVERIFY(editor);
        editor->create("Band", "stage");
        editor->selectRegion("clock");
        QQuickItem *frame = themeItem("regionFrame");
        QVERIFY(frame);
        const QVariantMap before = editor->style();
        QVERIFY(QMetaObject::invokeMethod(frame, "beginDrag", Q_ARG(QQuickItem *, frame), Q_ARG(double, 5), Q_ARG(double, 5)));
        QVERIFY(QMetaObject::invokeMethod(frame, "updateDrag", Q_ARG(QQuickItem *, frame), Q_ARG(double, 5),
                                          Q_ARG(double, 65), Q_ARG(int, kAllEdges), Q_ARG(int, 0)));
        QVERIFY(frame->property("dragging").toBool());
        editor->setShape("4:3");
        QTRY_VERIFY(!frame->property("dragging").toBool());
        QVERIFY(QMetaObject::invokeMethod(frame, "endDrag"));
        QCOMPARE(editor->style(), before);
    }

    // Picking a shape in the Size menu sets it in the editor. The first entry names the output that the template
    // fills. A lower third has no Size menu (#603).
    void theSizeMenuReachesTheEditor()
    {
        TemplateEditor *editor = openThemeView();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QQuickItem *size = nullptr;
        QTRY_VERIFY((size = themeItem("templateSize")) && size->isVisible());
        QCOMPARE(size->property("currentText").toString(), QStringLiteral("Stage screen"));
        size->setProperty("currentIndex", 3);
        QVERIFY(QMetaObject::invokeMethod(size, "activated", Q_ARG(int, 3)));
        QCOMPARE(editor->shape(), QStringLiteral("4:3"));
        editor->undo();
        QTRY_COMPARE(size->property("displayText").toString(), QStringLiteral("Stage screen"));
        editor->setShape("7:5");
        QTRY_COMPARE(size->property("displayText").toString(), QStringLiteral("7:5"));   // not in the menu

        editor->create("Ours");
        QTRY_COMPARE(size->property("displayText").toString(), QStringLiteral("Audience output"));
        QVERIFY(size->isVisible());
        size->setProperty("currentIndex", 3);
        QVERIFY(QMetaObject::invokeMethod(size, "activated", Q_ARG(int, 3)));
        QCOMPARE(editor->shape(), QStringLiteral("4:3"));
        QTRY_COMPARE(size->property("displayText").toString(), QStringLiteral("4:3"));
        editor->create("Band 2", "stage");
        QTRY_COMPARE(size->property("displayText").toString(), QStringLiteral("Stage screen"));
        editor->setShape("5:4");
        QTRY_COMPARE(size->property("displayText").toString(), QStringLiteral("5:4"));
        editor->create("Bar", "lower_third");
        QTRY_VERIFY(!size->isVisible());
    }

    // The menu shows the right entry when the user goes from a shaped template of one kind to one of another (review
    // of #603).
    void theSizeMenuFollowsATemplateOfAnotherKind()
    {
        Template band = stageTemplate({});
        band.shape = {5, 4};
        QVERIFY(m_templates->save(band).ok);
        Template ours = builtInLyricsTemplate();
        ours.id = QUuid();
        ours.name = "Ours";
        ours.shape = {4, 3};
        QVERIFY(m_templates->save(ours).ok);
        Template plain = ours;
        plain.id = QUuid();
        plain.name = "Plain";
        plain.shape = {};
        QVERIFY(m_templates->save(plain).ok);

        TemplateEditor *editor = openThemeView();
        QVERIFY(editor);
        editor->select(idText(ours.id));
        QQuickItem *size = nullptr;
        QTRY_VERIFY((size = themeItem("templateSize")));
        const auto shown = [size] { return size->property("displayText").toString(); };
        QCOMPARE(shown(), QStringLiteral("4:3"));
        editor->select(idText(band.id));
        QCOMPARE(shown(), QStringLiteral("5:4"));
        editor->select(idText(ours.id));
        QCOMPARE(shown(), QStringLiteral("4:3"));
        editor->select(idText(builtInStageTemplateId()));
        QCOMPARE(shown(), QStringLiteral("Stage screen"));
        editor->select(idText(plain.id));
        QCOMPARE(shown(), QStringLiteral("Audience output"));
        editor->select(idText(band.id));
        QCOMPARE(shown(), QStringLiteral("5:4"));
    }

private:
    static Template stageTemplate(const QList<TextRegion> &regions)
    {
        Template t;
        t.name = "Band";
        t.kind = TemplateKind::Stage;
        t.regions = regions;
        if (regions.isEmpty())
            t.regions = {newStageRegion(RegionSource::Clock)};
        return t;
    }

    // This fixed-text box has a red fill and no shadow, because the offscreen renderer can't draw shadows.
    static TextRegion filled(const QString &id, const QRectF &frame)
    {
        TextRegion r{id, id, RegionStyle{}, {}, RegionSource::FixedText};
        r.text = " ";
        r.style.frame = frame;
        r.style.shadow.enabled = false;
        r.style.fill.enabled = true;
        r.style.fill.color = "#ff0000";
        r.style.fill.opacity = 1;
        return r;
    }

    // Returns a FittedStageView that draws `t` at `aspect` in a window of `size`. The window owns the view.
    QQuickItem *showLayout(const Template &t, const QSizeF &size, double aspect, QVariantMap properties = {})
    {
        m_window = std::make_unique<QQuickWindow>();
        m_window->setGeometry(0, 0, int(size.width()), int(size.height()));
        properties.insert({{"width", size.width()}, {"height", size.height()}, {"layoutAspect", aspect},
                           {"regions", stageRegionMaps(t)}});
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nFittedStageView {}", {});
        auto *view = qobject_cast<QQuickItem *>(component.createWithInitialProperties(properties));
        if (!view) {
            qWarning("%s", qPrintable(component.errorString()));
            return nullptr;
        }
        view->setParent(m_window.get());
        view->setParentItem(m_window->contentItem());
        m_window->show();
        if (!QTest::qWaitForWindowExposed(m_window.get()))
            return nullptr;
        return view;
    }

    // Returns where the item named `name` is drawn in `root`.
    static QRectF rectIn(QQuickItem *root, const QString &name)
    {
        QQuickItem *found = findItem(root, name);
        return found ? found->mapRectToItem(root, QRectF(0, 0, found->width(), found->height())) : QRectF();
    }

    // Opens ThemeView alone in a window and returns its editor.
    TemplateEditor *openThemeView()
    {
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\n"
                          "Window { width: 1280; height: 800; visible: true; ThemeView { anchors.fill: parent } }", {});
        m_window.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!m_window || !QTest::qWaitForWindowExposed(m_window.get())) {
            qWarning("%s", qPrintable(component.errorString()));
            return nullptr;
        }
        return findItem(m_window->contentItem(), "themeView")->property("templateEditor").value<TemplateEditor *>();
    }

    QQuickItem *themeItem(const QString &name) const { return findItem(m_window->contentItem(), name); }

    std::unique_ptr<TemplateEditor> m_editor;
    std::unique_ptr<QQuickWindow> m_window;
};

QTEST_MAIN(StageShapeTest)
#include "tst_stageshape.moc"
