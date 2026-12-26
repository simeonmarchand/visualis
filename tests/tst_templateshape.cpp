#include "library/servicelist.h"
#include "live/textscroll.h"
#include "scripture/biblelibrary.h"
#include "scripture/itempassage.h"
#include "scripture/scriptureexpander.h"
#include "service/servicestore.h"
#include "template/template.h"
#include "template/templatejson.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlProperty>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "outputharness.h"
#include "testbibles.h"

#include <functional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QJsonObject object(const QByteArray &json) { return QJsonDocument::fromJson(json).object(); }

// Returns the built-in template for `kind`, drawn at `shape`, as if the operator had made it.
Template shaped(TemplateKind kind, const TemplateShape &shape)
{
    Template t = builtInTemplateFor(kind);
    t.id = QUuid::createUuid();
    t.name = QStringLiteral("Ours");
    t.shape = shape;
    return t;
}

// Where `part` is on an output, as {x, y, width, height} in pixels.
QRectF rectIn(QQuickItem *root, QQuickItem *part)
{
    return part ? part->mapRectToItem(root, QRectF(0, 0, part->width(), part->height())) : QRectF();
}

// A lyrics template with one box at `frame` and a red fill. The offscreen renderer can't draw shadows.
Template oneBox(const TemplateShape &shape, const QRectF &frame = {0.25, 0.5, 0.5, 0.25})
{
    Template t = shaped(TemplateKind::Lyrics, shape);
    RegionStyle &style = t.regions[0].style;
    style.frame = frame;
    style.shadow.enabled = false;
    style.fill.enabled = true;
    style.fill.color = "#ff0000";
    style.fill.opacity = 1;
    return t;
}

Content contentOf(const Template &t, const QString &words = "Amazing grace, how sweet the sound\nThat saved a wretch like me")
{
    Song song = oneSlide(words);
    song.defaultTemplate = t.id;
    return liveSong(song, {}, templateSet({t}), {}).slides[0].previewContent();
}

// Different ways to draw text. Each one measures or places the text from the size of the template.
QList<std::pair<const char *, std::function<void(RegionStyle &)>>> textStyles()
{
    return {{"shrunk", [](RegionStyle &s) { s.maxSize = 0.2; }},
            {"grown", [](RegionStyle &s) { s.maxSize = 0.04; s.growToFit = true; }},
            {"turned", [](RegionStyle &s) { s.rotation = 25; }},
            {"list", [](RegionStyle &s) { s.list = TextList::Number; }},
            {"fill behind the lines", [](RegionStyle &s) { s.fill.lines = true; s.fill.padding = 0.01; }},
            {"stroke and spacing", [](RegionStyle &s) { s.boxStroke.enabled = true; s.letterSpacing = 0.05; }},
            {"scrolling", [](RegionStyle &s) { s.scroll.direction = ScrollDirection::Left; }}};
}

} // namespace

// An audience template can have its own shape, such as 4:3 (#603). tst_stageshape tests the same for a stage
// layout, and it also tests the Size menu.
class TemplateShapeTest : public QObject, public OutputHarness
{
    Q_OBJECT

    // The picture of a slide that every preview, tile, stage picture box and exported picture uses.
    QImage picture(const Content &content, const QSize &size, double outputAspect = 0, const QColor &background = "#204060")
    {
        if (!m_engine && !startEngine())
            return {};
        QVariantMap properties{{"width", size.width()}, {"height", size.height()}, {"backgroundColor", background.name()},
                               {"content", QVariant::fromValue(content)}};
        if (outputAspect > 0)
            properties["outputAspect"] = outputAspect;
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSlideImage {}", {});
        std::unique_ptr<QQuickItem> image(qobject_cast<QQuickItem *>(component.createWithInitialProperties(properties)));
        if (!image) {
            qWarning().noquote() << component.errorString();
            return {};
        }
        QQuickWindow window;
        window.resize(size);
        image->setParentItem(window.contentItem());
        window.show();
        if (!QTest::qWaitForWindowExposed(&window) || !QTest::qWaitFor([&] { return !image->property("loading").toBool(); }))
            return {};
        return window.grabWindow();
    }

    // The live slide's box on the output `w`, and the box of the slide before it.
    static QRectF liveBox(QQuickWindow *w) { return boxOf(w, true); }
    static QRectF boxOf(QQuickWindow *w, bool shown)
    {
        const bool a = lyricsLayer(w)->property("showingA").toBool() == shown;
        return rectIn(w->contentItem(), findItem(w, a ? "lyricsAFill" : "lyricsBFill"));
    }

    // Two slides, the first in `one` and the second in `two`. The change between them uses `transition`.
    static LiveItem twoSlides(const Template &one, Template two, const Transition &transition)
    {
        two.transitions.content = transition;
        Song song = oneSlide("One");
        song.groups[0].slides = {"One", "Two"};
        song.groups[0].slideOverrides = {QJsonObject{}, QJsonObject{{"template", two.id.toString(QUuid::WithoutBraces)}}};
        song.defaultTemplate = one.id;
        return liveSong(song, {}, templateSet({one, two}), {});
    }

private slots:
    void cleanup() { closeOutputs(); }

    void anAudienceTemplatesShapeRoundTrips_data()
    {
        QTest::addColumn<QString>("kind");
        for (const char *kind : {"lyrics", "scripture", "title"})
            QTest::newRow(kind) << kind;
    }
    void anAudienceTemplatesShapeRoundTrips()
    {
        QFETCH(QString, kind);
        const QByteArray file = QJsonDocument(QJsonObject{{"format", "visualis-template"}, {"version", 1}, {"name", "Ours"},
                                                          {"kind", kind}, {"shape", "4:3"}}).toJson();
        const TemplateJsonResult r = templateFromJson(file);
        QVERIFY2(r.tmpl && r.warnings.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->shape, (TemplateShape{4, 3}));
        QCOMPARE(object(templateToJson(*r.tmpl)).value("shape").toString(), QStringLiteral("4:3"));

        Template none = *r.tmpl;
        none.shape = {};
        QVERIFY(!object(templateToJson(none)).contains("shape"));
    }

    // Each slide has the shape of the template it is drawn with, which can be the slide's own template (#531).
    void aSlideHasItsTemplatesShape()
    {
        const Template four = shaped(TemplateKind::Lyrics, {4, 3});
        const Template wide = shaped(TemplateKind::Lyrics, {21, 9});
        const Template plain = shaped(TemplateKind::Lyrics, {});
        Song song = oneSlide("One");
        song.groups[0].slides = {"One", "Two", "Three"};
        song.groups[0].slideOverrides = {QJsonObject{}, QJsonObject{{"template", wide.id.toString(QUuid::WithoutBraces)}},
                                         QJsonObject{{"template", plain.id.toString(QUuid::WithoutBraces)}}};
        song.defaultTemplate = four.id;
        const LiveItem item = liveSong(song, {}, templateSet({four, wide, plain}), {});
        QCOMPARE(item.slides.size(), 3);
        QCOMPARE(item.slides[0].content->shape, (TemplateShape{4, 3}));
        QCOMPARE(item.slides[1].content->shape, (TemplateShape{21, 9}));
        QVERIFY(item.slides[2].content->shape.isNull());
    }

    // A reading can take its reference box from another template (#417). The box is placed in the shape of the
    // reading's own template.
    void aReadingKeepsItsOwnShapeWithAnotherTemplatesReference()
    {
        const Template four = shaped(TemplateKind::Scripture, {4, 3});
        const Template reference = shaped(TemplateKind::Scripture, {21, 9});
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.overrides = {{"template", four.id.toString(QUuid::WithoutBraces)}};
        itempassage::setReferenceTemplate(reading.passage, reference.id);
        const LiveItem item = liveItem(reading, oneSlide("Verse"), templateSet({four, reference}), {});
        QVERIFY(item.referenceTmpl);
        QCOMPARE(item.slides.value(0).content->shape, (TemplateShape{4, 3}));
    }

    // The boxes are drawn whole, in the middle of the output and as large as fits. A template with no shape
    // fills the output.
    void theBoxesAreInTheMiddleAtTheShape_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<TemplateShape>("shape");
        QTest::addColumn<QRectF>("box");   // at 0.25, 0.5, 0.5 by 0.25 of the template
        QTest::newRow("narrower than the output") << QSize(1920, 1080) << TemplateShape{4, 3} << QRectF(600, 540, 720, 270);
        QTest::newRow("wider than the output") << QSize(1024, 768) << TemplateShape{16, 9} << QRectF(256, 384, 512, 144);
        QTest::newRow("upright") << QSize(1920, 1080) << TemplateShape{9, 16} << QRectF(808, 540, 304, 270);
        QTest::newRow("the output's shape") << QSize(1366, 768) << TemplateShape{1366, 768} << QRectF(341.5, 384, 683, 192);
        QTest::newRow("no shape") << QSize(1366, 768) << TemplateShape{} << QRectF(341.5, 384, 683, 192);
        // 1366 x 768 is slightly wider than 16:9, so a 16:9 template is one pixel narrower than the display.
        QTest::newRow("nearly the output's shape") << QSize(1366, 768) << TemplateShape{16, 9} << QRectF(342.25, 384, 682.5, 192);
    }
    void theBoxesAreInTheMiddleAtTheShape()
    {
        QFETCH(QSize, size);
        QFETCH(TemplateShape, shape);
        QFETCH(QRectF, box);
        QVERIFY(startEngine());
        const Template t = oneBox(shape);
        for (const char *role : {"audience", "livestream"}) {
            QQuickWindow *w = output(role);
            w->setGeometry(0, 0, size.width(), size.height());
            m_live->show(twoSlides(t, t, {}), 0);
            QTRY_COMPARE(liveBox(w), box);
        }
    }

    // On an output of another shape, the text has the same lines, size and fill as on an output of the template's
    // own shape.
    void theTextLooksAsOnAnOutputOfItsShape_data()
    {
        QTest::addColumn<int>("style");
        for (int i = 0; i < textStyles().size(); ++i)
            QTest::newRow(textStyles()[i].first) << i;
    }
    void theTextLooksAsOnAnOutputOfItsShape()
    {
        QFETCH(int, style);
        Template t = oneBox({}, {0.2, 0.3, 0.6, 0.4});
        textStyles()[style].second(t.regions[0].style);
        const QImage own = picture(contentOf(t), {1440, 1080});
        const QImage wideDefault = picture(contentOf(t), {1920, 1080});
        t.shape = {4, 3};
        const QImage wide = picture(contentOf(t), {1920, 1080});
        QCOMPARE(wide.copy(240, 0, 1440, 1080), own);
        QVERIFY(wide != wideDefault);
    }

    // A template set to the output's own shape looks exactly like one with no shape, both on the output and in a
    // 16:9 preview of it.
    void theOutputsOwnShapeChangesNothing_data()
    {
        QTest::addColumn<QSize>("size");
        for (const QSize &size : {QSize(1920, 1080), QSize(1440, 1080), QSize(1366, 768)})
            QTest::addRow("%d x %d", size.width(), size.height()) << size;
    }
    void theOutputsOwnShapeChangesNothing()
    {
        QFETCH(QSize, size);
        for (const auto &[name, edit] : textStyles()) {
            Template t = oneBox({}, {0.21, 0.33, 0.57, 0.41});
            edit(t.regions[0].style);
            const Content plain = contentOf(t);
            t.shape = {size.width(), size.height()};
            const Content same = contentOf(t);
            QVERIFY2(picture(same, size) == picture(plain, size), name);
            const double aspect = double(size.width()) / size.height();
            QVERIFY2(picture(same, {320, 180}, aspect) == picture(plain, {320, 180}, aspect), name);
        }
    }

    // That holds for a view whose size isn't in whole pixels too, such as a picture box on the stage (review of #603).
    void theOutputsOwnShapeFillsAFractionalView()
    {
        QVERIFY(startEngine());
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\nItem { ShapedArea { aspect: 16 / 9 } }", {});
        const std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY2(view, qPrintable(component.errorString()));
        const QQuickItem *area = view->childItems().value(0);
        QVERIFY(area);
        for (int thirds = 300; thirds < 2000; ++thirds) {
            view->setWidth(thirds / 3.0);
            view->setHeight(view->width() / (16.0 / 9.0));   // as StageRegions sizes a picture
            QVERIFY2(area->size() == view->size() && area->position() == QPointF(), qPrintable(QString::number(thirds)));
        }
    }

    // Each picture box on the stage draws a slide for the audience output's shape, not for the shape that the box's own
    // rounded size gives.
    void theStagesPicturesStandForTheAudienceOutput()
    {
        QVERIFY(startEngine());
        openLibrary();
        Template stage;
        stage.name = "Pictures";
        stage.kind = TemplateKind::Stage;
        for (const RegionSource source :
             {RegionSource::CurrentSlideImage, RegionSource::NextSlideImage, RegionSource::AudienceOutput}) {
            stage.regions << newStageRegion(source);
            stage.regions.last().style.frame = QRectF(0.5, 0.02, 0.333, 0.61);
        }
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(stage).ok);
        stageLayout()->choose(stage.id.toString(QUuid::WithoutBraces));
        QQuickWindow *w = output("stage");
        const Template t = oneBox({16, 9});
        m_live->show(twoSlides(t, t, {}), 0);
        QList<QQuickItem *> pictures;
        for (const TextRegion &region : stage.regions) {
            QQuickItem *box = nullptr;
            QTRY_VERIFY((box = findItem(w, qPrintable("stageImage_" + region.id))) && !box->childItems().isEmpty());
            pictures << box->childItems()[0];
        }
        for (int width = 1880; width <= 1920; ++width) {   // some give a box whose width / height isn't quite the shape
            w->resize(width, 1080);
            QTRY_COMPARE(w->contentItem()->width(), double(width));
            for (QQuickItem *picture : std::as_const(pictures)) {
                QVERIFY(picture->property("outputAspect").toDouble() == outputs()->audienceAspect());   // exactly
                QQuickItem *layer = findItem(picture, QLatin1String("lyricsALayer"));
                QQuickItem *area = findItem(picture, QLatin1String("lyricsAArea"));
                QVERIFY(layer && area);
                QVERIFY2(area->size() == layer->size(), qPrintable(QString::number(width)));
            }
        }
    }

    // For a 16:9 template on a 1366 x 768 display, the box is at most one pixel off. The text has the same size and
    // lines.
    void nearlyTheOutputsShapeKeepsTheText()
    {
        QVERIFY(startEngine());
        QQuickWindow *w = output("audience");
        w->setGeometry(0, 0, 1366, 768);
        for (const auto &[name, edit] : textStyles()) {
            Template t = oneBox({}, {0.21, 0.33, 0.57, 0.41});
            edit(t.regions[0].style);
            QList<QList<int>> looks;
            for (const TemplateShape &shape : {TemplateShape{}, TemplateShape{16, 9}}) {
                t.shape = shape;
                m_live->show(throughTemplate(oneSlide("Amazing grace, how sweet the sound\nThat saved a wretch like me"),
                                             [&](Template &made) { made.regions = t.regions; made.shape = t.shape; }), 0);
                QQuickItem *words = visibleLyrics(w);
                words->ensurePolished();
                looks << QList<int>{QQmlProperty::read(words, "fontInfo.pixelSize").toInt(), words->property("lineCount").toInt()};
            }
            QVERIFY2(looks[0] == looks[1], name);
        }
    }

    // The background covers the whole output, and so does a presentation slide's picture. Only the boxes use the
    // template's shape.
    void theBackgroundAndASlidesPictureKeepTheOutputsShape()
    {
        Content content = contentOf(oneBox({4, 3}));
        const QImage slide = picture(content, {1920, 1080});
        QCOMPARE(slide.pixelColor(5, 540), QColor("#204060"));
        QCOMPARE(slide.pixelColor(1914, 540), QColor("#204060"));

        QImage deck(1920, 1080, QImage::Format_RGB32);
        deck.fill("#00ff00");
        content.image = m_files.filePath("slide.png");
        QVERIFY(deck.save(content.image));
        const QImage presented = picture(content, {1920, 1080});
        QCOMPARE(presented.pixelColor(5, 540), QColor("#00ff00"));
        QCOMPARE(presented.pixelColor(1914, 540), QColor("#00ff00"));
        QCOMPARE(presented.pixelColor(610, 550), QColor(Qt::red));   // the box, over the picture
    }

    // A box that extends past the template's edge is cut off only at the output's edge.
    void aBoxCanReachPastTheTemplate()
    {
        Template t = oneBox({4, 3}, {0, 0, 0.1, 1});
        t.regions[0].style.rotation = 90;   // drawn from 228 px left of the output to 852
        const QImage drawn = picture(contentOf(t), {1920, 1080});
        QCOMPARE(drawn.pixelColor(2, 480), QColor(Qt::red));
        QCOMPARE(drawn.pixelColor(845, 480), QColor(Qt::red));
        QCOMPARE(drawn.pixelColor(860, 480), QColor("#204060"));
    }

    // During a fade or a push between two shapes, each slide keeps its own shape. A push still crosses the whole output.
    void eachSlideKeepsItsShapeDuringAChange_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("fade") << TransitionKind::Fade;
        QTest::newRow("dip") << TransitionKind::Dip;
        QTest::newRow("push") << TransitionKind::Push;
    }
    void eachSlideKeepsItsShapeDuringAChange()
    {
        QFETCH(TransitionKind, kind);
        QVERIFY(startEngine());
        QQuickWindow *w = output("audience");
        m_live->show(twoSlides(oneBox({4, 3}), oneBox({}), {kind, kLongFadeMs}), 0);
        QTRY_COMPARE(liveBox(w), QRectF(600, 540, 720, 270));
        m_live->next();
        QTRY_VERIFY_WITH_TIMEOUT(lyricsLayer(w)->property("changing").toBool()
                                     && lyricsLayer(w)->property("progress").toDouble() > 0, kLongFadeMs);
        const double progress = lyricsLayer(w)->property("progress").toDouble();
        const double in = kind == TransitionKind::Push ? 1920 * (1 - progress) : 0;
        const double out = kind == TransitionKind::Push ? -1920 * progress : 0;
        QCOMPARE(boxOf(w, true), QRectF(480 + in, 540, 960, 270));
        QCOMPARE(boxOf(w, false), QRectF(600 + out, 540, 720, 270));
        QTRY_COMPARE_WITH_TIMEOUT(liveBox(w), QRectF(480, 540, 960, 270), 3 * kLongFadeMs);
    }

    // A new shape for the live template shows at once, with no transition, like every other template edit.
    void anEditOfTheLiveTemplateRedrawsInPlace()
    {
        QVERIFY(startEngine());
        QQuickWindow *w = output("audience");
        Template t = oneBox({});
        t.transitions.content = {TransitionKind::Fade, kLongFadeMs};
        Song song = oneSlide("One");
        song.defaultTemplate = t.id;
        m_live->show(liveSong(song, {}, templateSet({t}), {}), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!lyricsLayer(w)->property("changing").toBool(), 3 * kLongFadeMs);
        const QString layer = visibleLyrics(w)->objectName();
        t.shape = {4, 3};
        m_live->show(liveSong(song, {}, templateSet({t}), {}), 0);
        QCOMPARE(liveBox(w), QRectF(600, 540, 720, 270));
        QVERIFY(!lyricsLayer(w)->property("changing").toBool());
        QCOMPARE(visibleLyrics(w)->objectName(), layer);
    }

    // A lower third over a 4:3 slide has the output's shape.
    void aLowerThirdOverAShapedSlideFillsTheOutput()
    {
        QVERIFY(startEngine());
        QQuickWindow *w = output("audience");
        const QRectF frame = builtInLowerThirdTemplate().regions[0].style.frame;
        m_live->show(twoSlides(oneBox({4, 3}), oneBox({4, 3}), {}), 0);
        Song song = oneSlide("Pastor");
        song.defaultTemplate = builtInLowerThirdTemplateId();
        m_live->show(liveSong(song, {}, templateSet({}), {}), 0);
        QTRY_COMPARE(rectIn(w->contentItem(), findItem(w, "lowerThirdBFill")).width(), 1920 * frame.width());
        QCOMPARE(liveBox(w), QRectF(600, 540, 720, 270));
    }

    // Scrolling text takes as long to cross its box as it does on an output of the template's own shape (#599). It
    // keeps its place in the pass when the template's shape changes.
    void scrollingTextCrossesTheTemplatesBox()
    {
        Template t = oneBox({});
        t.regions[0].style.scroll.direction = ScrollDirection::Left;
        Song song = oneSlide("Lunch at noon");
        song.defaultTemplate = t.id;
        LiveState live;
        TextScroll scroll(&live);
        qint64 clock = 1'000'000;
        scroll.setClock([&clock] { return clock; });
        const auto pass = [&] { return scroll.passes("content").value("main").value<ScrollPass>(); };
        live.show(liveSong(song, {}, templateSet({t}), {}), 0);
        const double wide = pass().ms;
        scroll.setOutputAspect(4.0 / 3);
        const double narrow = pass().ms;
        QVERIFY(narrow > wide);
        scroll.setOutputAspect(16.0 / 9);

        clock += 3000;
        const double phase = pass().phaseAt(clock);
        t.shape = {4, 3};
        live.show(liveSong(song, {}, templateSet({t}), {}), 0);
        QCOMPARE(pass().ms, narrow);
        QVERIFY(qAbs(pass().phaseAt(clock) - phase) < 1e-6);
        scroll.setOutputAspect(21.0 / 9);
        QCOMPARE(pass().ms, narrow);   // the output's shape doesn't matter to it
    }

    // A reading is split by what fits its template's boxes, so the split depends on the template's shape and not on
    // the output's shape. The same is true of a reading in two columns.
    void aReadingIsSplitForTheTemplatesShape_data()
    {
        QTest::addColumn<PassageLayout>("layout");
        QTest::newRow("one column") << PassageLayout::Single;
        QTest::newRow("side by side") << PassageLayout::SideBySide;
    }
    void aReadingIsSplitForTheTemplatesShape()
    {
        QFETCH(PassageLayout, layout);
        SongLibrary songs;
        const BibleLibrary bibles(&songs, testBibles());
        ScriptureExpander expander(bibles.texts());
        const bool two = layout == PassageLayout::SideBySide;
        Template big = two ? builtInSideBySideScriptureTemplate() : builtInScriptureTemplate();
        big.id = QUuid::createUuid();
        for (const char *id : {"main", "main_2"}) {
            if (TextRegion *r = big.region(id))
                r->style.maxSize = r->style.minSize = two ? 0.08 : 0.16;
        }
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.body = "Romans 16:24-27";
        reading.overrides = {{"template", big.id.toString(QUuid::WithoutBraces)}};
        itempassage::setLayout(reading.passage, layout);
        if (two)
            itempassage::setTranslations(reading.passage, {"KJV", "WEB"});
        const auto slides = [&](const TemplateShape &shape, const QSize &output) {
            big.shape = shape;
            ++big.revision;   // as a save does
            QStringList texts;
            const ScriptureExpansion made = expander.expand(reading, nullptr, templateSet({big}), output, {});
            for (const Group &g : made.song ? made.song->groups : QList<Group>())
                texts << g.slides;
            return texts;
        };
        const QSize wide(1920, 1080), narrow(1440, 1080);
        const QStringList atFour = slides({}, narrow);
        QVERIFY2(atFour != slides({}, wide), qPrintable(QString::number(atFour.size())));
        QCOMPARE(slides({4, 3}, wide), atFour);
        QCOMPARE(slides({4, 3}, narrow), atFour);
        QCOMPARE(slides({16, 9}, narrow), slides({}, wide));
    }

    // A live reading that is held as it is keeps its verses when its template's shape changes, and is drawn at the
    // new shape. A reading that isn't held is split again, as it is when the font size changes.
    void aHeldLiveReadingKeepsItsVerses()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, testBibles());
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(m_files.filePath("held")));
        Template big = builtInScriptureTemplate();
        big.id = QUuid();
        big.name = "Big";
        big.region("main")->style.maxSize = big.region("main")->style.minSize = 0.16;
        QVERIFY(songs.templateLibrary()->save(big).ok);
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.title = "Reading";
        reading.body = "Romans 16:24-27";
        reading.overrides = {{"template", big.id.toString(QUuid::WithoutBraces)}};
        Service service;
        service.title = "Sunday";
        service.items = {reading};
        QVERIFY(ServiceStore(*songs.library()).save(service).ok);
        QVERIFY(services.openService(service.id.toString(QUuid::WithoutBraces)));
        QVERIFY(services.goLive(0));
        const qsizetype wide = live.item().slides.size();

        big.shape = {4, 3};
        QVERIFY(songs.templateLibrary()->save(big).ok);
        QCOMPARE(live.content().shape, (TemplateShape{4, 3}));
        const qsizetype narrow = live.item().slides.size();
        QVERIFY(narrow > wide);

        services.setAudienceAspect(21.0 / 9);   // the output's shape changed, which holds the live reading
        const Song held = live.item().song;
        big.shape = {};
        QVERIFY(songs.templateLibrary()->save(big).ok);
        QVERIFY(live.content().shape.isNull());
        QCOMPARE(live.item().song, held);
    }

private:
    // A bibles.sqlite that contains the synthetic Romans 16 as two translations.
    QString testBibles()
    {
        const QString path = m_files.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".sqlite");
        return writeTestBiblesFrom(path, FIXTURES_DIR "/scripture/romans_standard_usfx.xml", {"KJV", "WEB"});
    }
};

QTEST_MAIN(TemplateShapeTest)
#include "tst_templateshape.moc"
