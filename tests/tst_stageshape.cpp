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

// A template file of `kind` with only the required keys and, unless it's undefined, the given "aspect".
QByteArray templateFile(const QString &kind, const QJsonValue &aspect = QJsonValue::Undefined)
{
    QJsonObject o{{"format", "visualis-template"}, {"version", 1}, {"name", "Band"}, {"kind", kind}};
    if (!aspect.isUndefined())
        o["aspect"] = aspect;
    return QJsonDocument(o).toJson();
}

} // namespace

// #437: a stage layout can have its own shape, such as 4:3 for a stage monitor.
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
        QTest::newRow("16:10") << "16:10" << 1.6;
        QTest::newRow("4:3") << "4:3" << 1.3333;
        QTest::newRow("3:2") << "3:2" << 1.5;
        QTest::newRow("5:4") << "5:4" << 1.25;
        QTest::newRow("21:9") << "21:9" << 2.3333;
        QTest::newRow("32:9") << "32:9" << 3.5556;
        QTest::newRow("9:16") << "9:16" << 0.5625;
    }
    void aShapeRoundTrips()
    {
        QFETCH(QString, name);
        QFETCH(double, aspect);
        const TemplateJsonResult r = templateFromJson(templateFile("stage", name));
        QVERIFY2(r.tmpl && r.warnings.isEmpty() && r.kept.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(stageShapeName(r.tmpl->stageShape), name);
        QVERIFY(qAbs(stageShapeAspect(r.tmpl->stageShape) - aspect) < 0.0001);

        Template t;   // written from the value, not from the key it was read with
        t.kind = TemplateKind::Stage;
        t.stageShape = r.tmpl->stageShape;
        QCOMPARE(object(templateToJson(t))["aspect"].toString(), name);
    }

    // A layout with no size fills the screen it's on, as every layout did before sizes, and saves with no key.
    void aLayoutWithNoSizeFillsTheScreen()
    {
        const TemplateJsonResult r = templateFromJson(templateFile("stage"));
        QVERIFY2(r.tmpl && r.warnings.isEmpty() && r.kept.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->stageShape, StageShape::Screen);
        QCOMPARE(stageShapeAspect(StageShape::Screen), 0.0);
        QCOMPARE(builtInStageTemplate().stageShape, StageShape::Screen);
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("aspect"));
    }

    // Going back to Stage screen removes the size the file had.
    void goingBackToTheStageScreenRemovesTheKey()
    {
        TemplateJsonResult r = templateFromJson(templateFile("stage", "4:3"));
        QVERIFY(r.tmpl);
        r.tmpl->stageShape = StageShape::Screen;
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("aspect"));
    }

    // A size this version doesn't know is reported and stays in the file, until the user picks another.
    void anUnknownSizeIsReportedAndKept_data()
    {
        QTest::addColumn<QJsonValue>("aspect");
        QTest::newRow("a later version's") << QJsonValue("7:5");
        QTest::newRow("empty") << QJsonValue("");
        QTest::newRow("a number") << QJsonValue(1.5);
        QTest::newRow("an object") << QJsonValue(QJsonObject{{"w", 7}, {"h", 5}});
    }
    void anUnknownSizeIsReportedAndKept()
    {
        QFETCH(QJsonValue, aspect);
        TemplateJsonResult r = templateFromJson(templateFile("stage", aspect));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.kept.size(), 1);
        QVERIFY2(r.kept[0].contains("template.aspect"), qPrintable(r.kept[0]));
        QCOMPARE(r.tmpl->stageShape, StageShape::Screen);
        QCOMPARE(object(templateToJson(*r.tmpl))["aspect"], aspect);
        r.tmpl->stageShape = *stageShapeFromName("4:3");
        QCOMPARE(object(templateToJson(*r.tmpl))["aspect"], QJsonValue("4:3"));
    }

    // Only stage layouts have a size. The key of another kind of template is reported and stays in the file.
    void anotherKindIgnoresTheSize()
    {
        const TemplateJsonResult r = templateFromJson(templateFile("lyrics", "4:3"));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->stageShape, StageShape::Screen);
        QCOMPARE(r.kept.size(), 1);
        QVERIFY2(r.kept[0].contains("template.aspect"), qPrintable(r.kept[0]));
        QCOMPARE(object(templateToJson(*r.tmpl))["aspect"], QJsonValue("4:3"));
    }

    // The editor offers Stage screen first, and choosing a shape is one undo step that saves.
    void theEditorSetsTheShapeInOneUndoStep()
    {
        QStringList shapes, names;
        for (const QVariant &v : m_editor->stageShapes()) {
            shapes << v.toMap().value("shape").toString();
            names << v.toMap().value("name").toString();
        }
        QCOMPARE(names, (QStringList{"Stage screen", "16:9", "16:10", "4:3", "3:2", "5:4", "21:9", "32:9", "9:16"}));
        QCOMPARE(shapes, (QStringList{"screen", "16:9", "16:10", "4:3", "3:2", "5:4", "21:9", "32:9", "9:16"}));

        const QString band = m_editor->create("Band", "stage");
        QCOMPARE(m_editor->stageShape(), QStringLiteral("screen"));
        QCOMPARE(m_editor->layoutAspect(), 0.0);
        const QVariantList boxes = m_editor->regions();

        m_editor->setStageShape("4:3");
        m_editor->setStageShape("5:4");
        QCOMPARE(m_editor->stageShape(), QStringLiteral("5:4"));
        QCOMPARE(m_editor->layoutAspect(), 1.25);
        QCOMPARE(m_editor->regions(), boxes);   // every box keeps its shares
        QVERIFY(m_editor->flush());
        QCOMPARE(stageShapeName(m_templates->templates().value(QUuid::fromString(band)).stageShape), QStringLiteral("5:4"));

        m_editor->undo();   // each choice is its own step
        QCOMPARE(m_editor->stageShape(), QStringLiteral("4:3"));
        m_editor->undo();
        QCOMPARE(m_editor->stageShape(), QStringLiteral("screen"));
        m_editor->redo();
        QCOMPARE(m_editor->stageShape(), QStringLiteral("4:3"));

        m_editor->duplicate();
        QCOMPARE(m_editor->stageShape(), QStringLiteral("4:3"));
    }

    void choosingTheSameShapeChangesNothing()
    {
        m_editor->create("Band", "stage");
        m_editor->setStageShape("4:3");
        QVERIFY(m_editor->flush());
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setStageShape("4:3");
        QCOMPARE(changed.count(), 0);
        m_editor->undo();
        QCOMPARE(m_editor->stageShape(), QStringLiteral("screen"));
    }

    void aShapeThatCantBeUsedIsRefused()
    {
        m_editor->create("Band", "stage");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setStageShape("7:5");
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(changed.count(), 1);   // the menu goes back
        QCOMPARE(m_editor->stageShape(), QStringLiteral("screen"));

        m_editor->create("Ours");   // a lyrics template
        m_editor->setStageShape("4:3");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->stageShape(), QStringLiteral("screen"));

        m_editor->select(idText(builtInStageTemplateId()));
        m_editor->setStageShape("4:3");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->stageShape(), QStringLiteral("screen"));
    }

    // The stage output and the rail's preview both follow the template's shape.
    void theLayoutsGiveTheirTemplatesShape()
    {
        Template band = stageTemplate({});
        band.stageShape = StageShape::Screen;
        QVERIFY(m_templates->save(band).ok);
        StageLayout stage(m_templates);
        PreviewLayout preview(m_songs);
        QCOMPARE(stage.layoutAspect(), 0.0);
        QCOMPARE(preview.layoutAspect(), 0.0);
        stage.choose(idText(band.id));
        preview.choose(idText(band.id));
        QCOMPARE(stage.layoutAspect(), 0.0);

        QSignalSpy stageChanged(&stage, &StageLayout::changed), previewChanged(&preview, &PreviewLayout::changed);
        band.stageShape = StageShape::Ratio5x4;
        QVERIFY(m_templates->save(band).ok);
        QCOMPARE(stageChanged.count(), 1);
        QCOMPARE(previewChanged.count(), 1);
        QCOMPARE(stage.layoutAspect(), 1.25);
        QCOMPARE(preview.layoutAspect(), 1.25);
    }

    // The layout is drawn whole, as large as fits, in the middle, at whole pixels. With no shape it is the
    // view itself, at any size, so nothing moves.
    void theLayoutIsAsLargeAsFitsInTheMiddle_data()
    {
        QTest::addColumn<QSizeF>("view");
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
        QFETCH(QSizeF, view);
        QFETCH(double, aspect);
        QFETCH(QRectF, layout);
        QFETCH(QRectF, box);
        QQuickItem *regions = showRegions(stageTemplate({filled("box", QRectF(0.25, 0.5, 0.5, 0.25))}), view, aspect);
        QVERIFY(regions);
        QCOMPARE(rectIn(regions, "stageLayout"), layout);
        QCOMPARE(rectIn(regions, "stageFill_box"), box);
        QCOMPARE(rectIn(regions, "stageBackground"), QRectF(QPointF(0, 0), view));   // behind the bars too
    }

    // Text, pills and the cleared label are sized from the layout's height, not the screen's.
    void textIsSizedFromTheLayout()
    {
        TextRegion current = filled("current", QRectF(0, 0, 1, 0.5));
        current.source = RegionSource::CurrentSlide;
        current.style.maxSize = 0.1;
        current.style.minSize = 0.05;
        TextRegion group = filled("group", QRectF(0, 0.5, 1, 0.1));
        group.source = RegionSource::GroupName;
        QQuickItem *regions = showRegions(stageTemplate({current, group}), QSizeF(1024, 768), 16.0 / 9.0,
                                          {{"texts", QVariantMap{{"current_slide", "Words"}, {"group_name", "Verse"}}},
                                           {"hasSlide", true}, {"textCleared", true}});
        QVERIFY(regions);
        const auto pixels = [&](const char *name, const char *property) {
            return QQmlProperty::read(findItem(regions, name), property).toInt();
        };
        // 576 px high
        QCOMPARE(pixels("stageText_current", "font.pixelSize"), 58);
        QCOMPARE(pixels("stageText_current", "minimumPixelSize"), 29);
        QCOMPARE(pixels("stageCleared_current", "font.pixelSize"), 20);
        QCOMPARE(findItem(regions, "stagePill_group")->property("radius").toDouble(), 5.76);
        QCOMPARE(findItem(regions, "stageText_group")->x(), 8.64);
    }

    // A picture box keeps the audience's shape, whatever the layout's.
    void aPictureKeepsTheAudiencesShape()
    {
        TextRegion picture = filled("picture", QRectF(0, 0, 0.5, 1));
        picture.source = RegionSource::CurrentSlideImage;
        QQmlComponent image(m_engine.get());
        image.setData("import QtQuick\nRectangle {}", {});
        QQuickItem *regions = showRegions(stageTemplate({picture}), QSizeF(1920, 1080), 4.0 / 3.0,
                                          {{"slideAspect", 16.0 / 9.0},
                                           {"imageViews", QVariantMap{{"current_slide_image", QVariant::fromValue(&image)}}}});
        QVERIFY(regions);
        QCOMPARE(rectIn(regions, "stageImage_picture").size(), QSizeF(720, 405));
    }

    // A box turned a quarter turns about its own center.
    void aTurnedBoxStaysOnItsCenter()
    {
        TextRegion turned = filled("box", QRectF(0.25, 0.25, 0.5, 0.5));
        turned.style.rotation = 90;
        QQuickItem *regions = showRegions(stageTemplate({turned}), QSizeF(1920, 1080), 4.0 / 3.0);
        QVERIFY(regions);
        const QRectF drawn = rectIn(regions, "stageFill_box");
        QVERIFY2(qAbs(drawn.x() - 690) < 0.01 && qAbs(drawn.y() - 180) < 0.01 && qAbs(drawn.width() - 540) < 0.01
                     && qAbs(drawn.height() - 720) < 0.01, qPrintable(QDebug::toString(drawn)));
    }

    // A box that runs past the layout's edge is cut off there, so the bars show only the background.
    void nothingIsDrawnBesideTheLayout()
    {
        TextRegion across = filled("box", QRectF(0, 0, 0.1, 1));
        across.style.rotation = 90;   // drawn from 228 px left of the screen to 852
        QQuickItem *regions = showRegions(stageTemplate({across}), QSizeF(1920, 1080), 4.0 / 3.0,
                                          {{"backgroundColor", QColor("#203040")}});
        QVERIFY(regions);
        const QImage image = m_window->grabWindow().scaled(1920, 1080);
        QCOMPARE(image.pixelColor(300, 540), QColor(Qt::red));
        QCOMPARE(image.pixelColor(200, 540), QColor("#203040"));
        QCOMPARE(image.pixelColor(1800, 540), QColor("#203040"));
    }

    // The stage output draws the chosen template at its shape, and Default as before.
    void theStageOutputDrawsTheShape()
    {
        Template band = stageTemplate({filled("box", QRectF(0, 0, 1, 1))});
        band.stageShape = StageShape::Ratio4x3;
        QVERIFY(m_templates->save(band).ok);
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputWindow");
        m_window.reset(qobject_cast<QQuickWindow *>(component.createWithInitialProperties({{"role", "stage"}})));
        QVERIFY2(m_window, qPrintable(component.errorString()));
        m_window->setGeometry(0, 0, 1920, 1080);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        QQuickItem *stage = nullptr;
        QTRY_VERIFY((stage = findItem(m_window->contentItem(), "stageDisplay")));
        QTRY_COMPARE(rectIn(stage, "stageLayout"), QRectF(0, 0, 1920, 1080));

        auto *layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        layout->choose(idText(band.id));
        QTRY_COMPARE(rectIn(stage, "stageLayout"), QRectF(240, 0, 1440, 1080));
    }

    // The rail's preview shows a layout as the monitor does: at its own shape, or at the shape of the stage's
    // screen when it has none. The preview's frame stays 16:9.
    void theRailsPreviewShowsTheShape()
    {
        QSettings().setValue("outputs/stage-aspect", 1.25);
        Template band = stageTemplate({filled("box", QRectF(0, 0, 1, 1))});
        QVERIFY(m_templates->save(band).ok);
        QQuickWindow *window = liveOperatorWindow();
        auto *preview = m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout");
        preview->choose(idText(band.id));
        QQuickItem *loader = item(window, "stagePreviewLoader");
        QTRY_VERIFY(findItem(loader, "stageLayout"));
        const auto verifyShape = [&](double aspect) {
            const QRectF r = rectIn(loader, "stageLayout");
            return qAbs(r.height() - loader->height()) <= 0.5 && qAbs(r.width() - loader->height() * aspect) <= 0.5
                   && qAbs(r.center().x() - loader->width() / 2) <= 1;
        };
        QTRY_VERIFY(verifyShape(1.25));
        band.stageShape = StageShape::Ratio9x16;
        QVERIFY(m_templates->save(band).ok);
        QTRY_VERIFY(verifyShape(0.5625));
        QQuickItem *frame = item(window, "livePreviewFrame");
        QVERIFY(qAbs(frame->width() * 9 / 16 - frame->height()) <= 0.5);
    }

    // Theme mode's canvas has the layout's shape, or the stage screen's. The audience's shape is for the others.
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
        QCOMPARE(editor->outputAspect(), 1.25);   // places turned boxes

        // Changing the shape keeps the selected box, the zoom and the history.
        editor->selectRegion("clock");
        canvas->setProperty("zoomScale", 0.5);
        editor->setStageShape("9:16");
        QTRY_VERIFY(qAbs(artboardAspect() - 0.5625) < 0.01);
        QCOMPARE(editor->outputAspect(), 0.5625);
        QCOMPARE(canvas->property("refWidth").toInt(), 608);
        QCOMPARE(canvas->property("zoomScale").toDouble(), 0.5);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        // The preview and the boxes' outlines cover the same artboard.
        QCOMPARE(rectIn(themeItem("stageTemplatePreview"), "stageLayout").size(), themeItem("editSlideArtboard")->size());
        editor->undo();
        QTRY_COMPARE(canvas->property("aspect").toDouble(), 1.25);

        editor->create("Ours");
        QTRY_COMPARE(canvas->property("aspect").toDouble(), 16.0 / 9.0);   // the view's own, from the audience
    }

    // A canvas that changes shape under the mouse gives up the drag: the pixels moved mean another share now.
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
        editor->setStageShape("4:3");
        QTRY_VERIFY(!frame->property("dragging").toBool());
        QVERIFY(QMetaObject::invokeMethod(frame, "endDrag"));
        QCOMPARE(editor->style(), before);
    }

    // The Size menu shows only for stage templates, and picking a shape reaches the editor.
    void theSizeMenuReachesTheEditor()
    {
        TemplateEditor *editor = openThemeView();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QQuickItem *size = nullptr;
        QTRY_VERIFY((size = themeItem("stageSize")) && size->isVisible());
        QCOMPARE(size->property("currentText").toString(), QStringLiteral("Stage screen"));
        size->setProperty("currentIndex", 3);
        QVERIFY(QMetaObject::invokeMethod(size, "activated", Q_ARG(int, 3)));
        QCOMPARE(editor->stageShape(), QStringLiteral("4:3"));
        editor->undo();
        QTRY_COMPARE(size->property("currentText").toString(), QStringLiteral("Stage screen"));
        editor->create("Ours");
        QTRY_VERIFY(!size->isVisible());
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

    // A fixed-text box with a red fill and no shadow, because the offscreen renderer can't draw shadows.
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

    // StageRegions drawing `t` in a window of `size`, with no live state. The window owns it.
    QQuickItem *showRegions(const Template &t, const QSizeF &size, double aspect, QVariantMap properties = {})
    {
        m_window = std::make_unique<QQuickWindow>();
        m_window->setGeometry(0, 0, int(size.width()), int(size.height()));
        properties.insert({{"width", size.width()}, {"height", size.height()}, {"layoutAspect", aspect},
                           {"regions", stageRegionMaps(t)}});
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nStageRegions {}", {});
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

    // Where the item named `name` is drawn, in `root`.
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
