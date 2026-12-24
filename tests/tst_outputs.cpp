#include "fakevideo.h"
#include "live/livestate.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "output/latencyprobe.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/performancestats.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"
#include "service/servicestore.h"
#include "background/backgroundplayer.h"
#include "library/library.h"
#include "library/medialibrary.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "template/overrides.h"

#include <QElapsedTimer>
#include <QFont>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QScreen>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <algorithm>
#include <memory>
#include <mutex>

#include "testbuild.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// Best of the samples after the cold warm-up (#173, #499, #551): on a loaded runner, several
// individual frames can be preempted past 50 ms even when the code itself takes under 10 ms,
// whereas a real synchronous stall slows every sample.
double bestAfterWarmUp(const QList<double> &times)
{
    Q_ASSERT(times.size() > 1);
    return *std::min_element(times.cbegin() + 1, times.cend());
}

// A song taken live from the library, through the built-in template.
LiveItem libraryItem(const Song &song, const QUuid &arrangement = {})
{
    return liveSong(song, arrangement, templateSet({}), {});
}

// Joy to the World (public domain): a blank intro, a two-slide verse, and a chorus.
Song sample()
{
    Song s;
    s.title = "Joy to the World";
    s.groups = {
        Group{QUuid::createUuid(), "Intro", "#b3a624", {""}},
        Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"Joy to the world\nThe Lord is come", "Let earth receive her King"}},
        Group{QUuid::createUuid(), "Chorus", "#cc004f", {"And heaven and nature sing"}},
    };
    const auto &g = s.groups;
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {g[0].id, g[1].id, g[2].id}, {}}};
    return s;
}

Song oneSlide(const QString &text)
{
    Song s;
    s.title = "Test";
    s.groups = {Group{QUuid::createUuid(), "Verse", "#0078cc", {text}}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id}, {}}};
    return s;
}

// `song` through a template of its own, made with `edit` from the built-in.
template <typename Edit>
LiveItem throughTemplate(Song song, Edit edit)
{
    Template t = builtInLyricsTemplate();
    t.id = QUuid::createUuid();
    t.name = "Test";
    edit(t);
    song.defaultTemplate = t.id;
    return liveSong(song, {}, templateSet({t}), {});
}

// A scripture item through `tmpl` (#205), as its expansion makes it: each slide's passage
// styled in "main", with its reference and attribution.
LiveItem scriptureReading(const Template &tmpl = builtInScriptureTemplate())
{
    Song s;
    s.title = "John 3:16-17";
    s.defaultTemplate = tmpl.id;
    for (const auto &[verse, text] : {std::pair{16, "For God so loved the world"}, std::pair{17, "For God sent not"}}) {
        Group g{QUuid::createUuid(), QStringLiteral("John 3:%1").arg(verse), {}, {QStringLiteral("%1 %2").arg(verse).arg(text)}};
        g.regionText = {{"main", QStringLiteral("<font size=\"1\">%1</font> <i>%2</i>").arg(verse).arg(text)},
                        {"reference", g.label}, {"attribution", "KJV"}};
        s.groups << g;
    }
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Scripture;
    item.title = s.title;
    item.body = s.title;
    return liveItem(item, s, templateSet({tmpl}), {});
}

int pixelSize(const QObject *text)
{
    return text->property("fontInfo").value<QJSValue>().property("pixelSize").toInt();
}

QString fontFamily(const QObject *text)
{
    return text->property("fontInfo").value<QJSValue>().property("family").toString();
}

} // namespace

// Renders real output windows offscreen at 1920x1080 and checks what they show. Set
// VISUALIS_SNAPSHOT_DIR to save a PNG of each check for a look by eye.
class OutputsTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_live);
        // Media is checked against the files made here, not a library.
        m_live->setMediaCheck([this](const QUuid &id) {
            MediaCheck c;
            c.status = m_media.contains(id) ? MediaStatus::Ok : MediaStatus::UnknownId;
            c.kind = m_media.value(id).first;
            c.path = m_media.value(id).second;
            c.scaling = m_scaling.value(id, MediaAsset::Scaling::Default);
            return c;
        });
    }

    void cleanup()
    {
        m_windows.clear();
        m_engine.reset();
        m_fakePlayer.reset();
        m_media.clear();
        m_scaling.clear();
        m_boxStage = {};
        m_boxWindow = nullptr;
        QSettings().clear();
    }

    void audienceShowsTheCurrentSlide()
    {
        QQuickWindow *w = output("audience");
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy to the world\nThe Lord is come"));
        m_live->next();
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Let earth receive her King"));
        snapshot(w, "audience");
    }

    // The checks above read the Text items; this one checks the pixels, since an effect
    // that fails to render leaves the text "there" but invisible. MultiEffect draws
    // nothing under the offscreen platform, so run it with QT_QPA_PLATFORM=cocoa.
    void lyricsReachTheScreen()
    {
        if (QGuiApplication::platformName() == "offscreen")
            QSKIP("MultiEffect doesn't render offscreen; run with QT_QPA_PLATFORM=cocoa");
        QQuickWindow *w = output("audience");
        m_live->show(libraryItem(oneSlide("Joy to the world")), 0);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy to the world"));
        QTest::qWait(LyricsFadeWaitMs);
        const QImage image = w->grabWindow();
        int bright = 0;
        for (int y = 0; y < image.height(); y += 4) {
            for (int x = 0; x < image.width(); x += 4)
                bright += qGray(image.pixel(x, y)) > 200;
        }
        QVERIFY2(bright > 100, qPrintable(QStringLiteral("%1 bright pixels").arg(bright)));
    }

    void slidesCutByDefault()
    {
        QQuickWindow *w = output("audience");
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy to the world\nThe Lord is come"));
        QSignalSpy aChanged(w->findChild<QObject *>("lyricsA"), SIGNAL(opacityChanged()));
        QSignalSpy bChanged(w->findChild<QObject *>("lyricsB"), SIGNAL(opacityChanged()));
        m_live->next();
        // No waiting: the new slide is fully shown and the old one gone at once.
        QCOMPARE(visibleLyrics(w)->opacity(), 1.0);
        QCOMPARE(hiddenLyrics(w)->opacity(), 0.0);
        // #96: a cut has no animation frames: each Text's opacity changed once, straight to its end.
        QVERIFY(!change(w)->property("running").toBool());
        QTest::qWait(100);
        QCOMPARE(aChanged.count(), 1);
        QCOMPARE(bChanged.count(), 1);
    }

    // #93: the audience text renders from the live slide's template: font, size, alignment
    // and place.
    void theTextRendersFromTheTemplate()
    {
        QQuickWindow *w = output("audience");
        QCOMPARE(w->size(), QSize(1920, 1080));
        m_live->show(throughTemplate(oneSlide("short"), [](Template &t) {
            RegionStyle &s = t.regions[0].style;
            s.fontFamily = "Courier New";
            s.maxSize = 0.05;
            s.weight = 700;
            s.hAlign = HAlign::Left;
            s.vAlign = VAlign::Bottom;
            s.frame = QRectF(0.1, 0.6, 0.8, 0.3);
        }), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString() == "short");
        QQuickItem *text = visibleLyrics(w);
        const QFont font = text->property("font").value<QFont>();
        QCOMPARE(font.family(), QStringLiteral("Courier New"));
        QCOMPARE(font.weight(), QFont::Bold);
        QCOMPARE(pixelSize(text), 54);   // 5% of 1080
        QCOMPARE(text->property("horizontalAlignment").toInt(), int(Qt::AlignLeft));
        QCOMPARE(text->property("verticalAlignment").toInt(), int(Qt::AlignBottom));
        QCOMPARE(text->mapRectToScene(QRectF(0, 0, text->width(), text->height())), QRectF(192, 648, 1536, 324));
        snapshot(w, "audience-template");
    }

    // #180: Extended typography (B/I/U/S, capitalization, letterSpacing, Justify, opacity) and BoxFill render.
    void extendedTypographyAndBoxFillRenderOnAudience()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(oneSlide("All caps italic"), [](Template &t) {
            RegionStyle &s = t.regions[0].style;
            s.italic = true;
            s.underline = true;
            s.strikeout = true;
            s.capitalization = Capitalization::AllCaps;
            s.letterSpacing = 0.1;
            s.hAlign = HAlign::Justify;
            s.opacity = 0.75;
            s.fill = {true, QStringLiteral("#223344"), 0.8, 0.03, 0.02};
        }), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString() == "All caps italic");
        QQuickItem *text = visibleLyrics(w);
        const QFont font = text->property("font").value<QFont>();
        QVERIFY(font.italic());
        QVERIFY(font.underline());
        QVERIFY(font.strikeOut());
        QCOMPARE(font.capitalization(), QFont::AllUppercase);
        QVERIFY(font.letterSpacing() > 0.0);
        QCOMPARE(text->property("horizontalAlignment").toInt(), int(Qt::AlignJustify));
        QCOMPARE(text->opacity(), 0.75);

        const QString fillName = text->objectName() + QStringLiteral("Fill");
        QQuickItem *fillRect = findItem(w, qPrintable(fillName));
        QVERIFY(fillRect && fillRect->isVisible());
        QCOMPARE(fillRect->property("color").value<QColor>(), QColor("#223344"));
        QVERIFY(qAbs(fillRect->opacity() - (0.75 * 0.8)) < 1e-4);
        QCOMPARE(qRound(fillRect->property("radius").toReal()), qRound(1080 * 0.03));
    }

    // A box draws its stroke separately from the text's outline (#400). The stroke sits inside the
    // frame, uses the fill's corner radius, and dims with the text.
    void aBoxDrawsItsStroke()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(oneSlide("Stroked"), [](Template &t) {
            RegionStyle &s = t.regions[0].style;
            s.opacity = 0.5;
            s.fill = {false, QStringLiteral("#223344"), 0.8, 0.03, 0.02};   // a stroke alone
            s.boxStroke = {true, QStringLiteral("#ff8800"), 0.005};
        }), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString() == "Stroked");
        const QString name = visibleLyrics(w)->objectName();
        QQuickItem *fill = findItem(w, qPrintable(name + "Fill"));
        QQuickItem *stroke = findItem(w, qPrintable(name + "Stroke"));
        QVERIFY(fill && stroke && stroke->isVisible() && !fill->isVisible());
        QCOMPARE(stroke->property("border").value<QObject *>()->property("color").value<QColor>(), QColor("#ff8800"));
        QCOMPARE(qRound(stroke->property("border").value<QObject *>()->property("width").toReal()), qRound(1080 * 0.005));
        QCOMPARE(stroke->property("radius").toReal(), fill->property("radius").toReal());
        QCOMPARE(stroke->opacity(), 0.5);
        QCOMPARE(stroke->mapRectToScene(QRectF(0, 0, stroke->width(), stroke->height())),
                 fill->mapRectToScene(QRectF(0, 0, fill->width(), fill->height())));
        // The box's left edge is orange at 50% opacity.
        QTRY_VERIFY2(edgeIsOrange(w, stroke), qPrintable(edgeColor(w, stroke).name()));
        // The text sits inside the padding, which is 2% of 1080, or 22 pixels, with no fill behind it.
        const QRectF frame = stroke->mapRectToScene(QRectF(0, 0, stroke->width(), stroke->height()));
        QQuickItem *lyric = visibleLyrics(w);
        QCOMPARE(lyric->mapRectToScene(QRectF(0, 0, lyric->width(), lyric->height())), frame.adjusted(22, 22, -22, -22));
        QVERIFY(!findItem(w, qPrintable(name + "BoxShadow")));   // made only while it's on

        // Off, as in every template saved before #400.
        m_live->show(throughTemplate(oneSlide("Plain"), [](Template &t) {
            t.regions[0].style.fill = {true, QStringLiteral("#223344"), 0.8, 0.03, 0.02};
        }), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString() == "Plain");
        const QString plain = visibleLyrics(w)->objectName();
        QVERIFY(!findItem(w, qPrintable(plain + "Stroke"))->isVisible());
        QVERIFY(findItem(w, qPrintable(plain + "Fill"))->isVisible());
    }

    // The box's fill and stroke cast the box's shadow, and the box draws them through the shadow effect (#400).
    void aBoxDrawsItsShadow()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(oneSlide("Shadowed"), [](Template &t) {
            RegionStyle &s = t.regions[0].style;
            s.opacity = 0.5;
            s.fill = {true, QStringLiteral("#223344"), 0.8, 0.03, 0.02};
            s.boxStroke = {true, QStringLiteral("#ff8800"), 0.005};
            s.boxShadow = {true, QStringLiteral("#102030"), 0.6, 0.3, 0.01};
        }), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString() == "Shadowed");
        const QString name = visibleLyrics(w)->objectName();
        QQuickItem *boxShadow = findItem(w, qPrintable(name + "BoxShadow"));
        QVERIFY(boxShadow && boxShadow->isVisible());
        QCOMPARE(boxShadow->property("shadowColor").value<QColor>(), QColor("#102030"));
        QCOMPARE(boxShadow->property("shadowOpacity").toReal(), 0.6);
        QCOMPARE(boxShadow->property("shadowBlur").toReal(), 0.3);
        QCOMPARE(boxShadow->property("shadowVerticalOffset").toReal(), 1080 * 0.01);
        snapshot(w, "audience-box-stroke-shadow");
        // The offscreen tests use the software renderer, which runs no shader effects, so the box
        // drawn through its shadow shows only on a GPU.
        if (w->rendererInterface()->graphicsApi() != QSGRendererInterface::Software) {
            QQuickItem *stroke = findItem(w, qPrintable(name + "Stroke"));
            QTRY_VERIFY2(edgeIsOrange(w, stroke), qPrintable(edgeColor(w, stroke).name()));
        }
    }

    // On a GPU, a fill or stroke turned on inside a hidden parent is never drawn, not even by the shadow
    // effect (#402). So the box stays visible while its shadow is on, and the effect alone draws it.
    void aFillTurnedOnUnderTheBoxShadowIsShown()
    {
        RegionStyle style = lineFill();
        style.fill.enabled = false;
        style.boxShadow.enabled = true;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy"));
        QVERIFY(w);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy"));
        const QString name = visibleLyrics(w)->objectName();
        QVERIFY(!findItem(w, qPrintable(name + "Fill"))->isVisible());

        style.fill.enabled = true;
        style.fill.lines = false;
        style.boxStroke.enabled = true;
        showBox("audience", style, QStringLiteral("Joy"));
        QTRY_VERIFY(findItem(w, qPrintable(name + "Fill"))->isVisible());
        QVERIFY(findItem(w, qPrintable(name + "Stroke"))->isVisible());
        QVERIFY(findItem(w, qPrintable(name + "BoxShadow"))->isVisible());

        style.fill.lines = true;
        showBox("audience", style, QStringLiteral("Joy"));
        QTRY_VERIFY(findItem(w, qPrintable(name + "FillLines")) && findItem(w, qPrintable(name + "FillLines"))->isVisible());
        QVERIFY(!findItem(w, qPrintable(name + "Fill"))->isVisible());
    }

    // #205: every text region of the template draws, each in its own frame and style, and
    // scripture's passage draws its markup. A lyric stays plain text.
    void everyRegionDrawsAndScriptureKeepsItsMarkup()
    {
        QQuickWindow *w = output("audience");
        m_live->show(scriptureReading(), 0);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("<font size=\"1\">16</font> <i>For God so loved the world</i>"));
        QCOMPARE(visibleLyrics(w)->property("textFormat").toInt(), 4);   // Text.StyledText
        const QString layer = visibleLyrics(w)->objectName();
        QQuickItem *reference = findItem(w, qPrintable(layer + "_reference"));
        QQuickItem *attribution = findItem(w, qPrintable(layer + "_attribution"));
        QVERIFY(reference && attribution);
        QCOMPARE(reference->property("text").toString(), QStringLiteral("John 3:16"));
        QCOMPARE(attribution->property("text").toString(), QStringLiteral("KJV"));
        const RegionStyle style = builtInScriptureTemplate().region("attribution")->style;
        QCOMPARE(attribution->mapToScene(QPointF(0, 0)).y(), 1080 * style.frame.y());
        QCOMPARE(attribution->property("horizontalAlignment").toInt(), int(Qt::AlignRight));
        snapshot(w, "audience-scripture");

        // A template edit restyles the other regions in place, as it does the passage.
        Template gold = builtInScriptureTemplate();
        gold.id = QUuid::createUuid();
        gold.region("reference")->style.color = "#ffcc00";
        m_live->show(scriptureReading(gold), 0);
        QTRY_COMPARE(findItem(w, qPrintable(visibleLyrics(w)->objectName() + "_reference"))->property("color").value<QColor>(),
                     QColor("#ffcc00"));

        m_live->next();
        QTRY_COMPARE(findItem(w, qPrintable(visibleLyrics(w)->objectName() + "_reference"))->property("text").toString(),
                     QStringLiteral("John 3:17"));

        // Cleared, every region goes.
        m_live->clearText();
        QTRY_COMPARE(shownLyrics(w), QString());
        QVERIFY(!findItem(w, qPrintable(visibleLyrics(w)->objectName() + "_reference")));

        m_live->show(libraryItem(oneSlide("1 < 2")), 0);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("1 < 2"));
        QCOMPARE(visibleLyrics(w)->property("textFormat").toInt(), 0);   // Text.PlainText
        QVERIFY(!findItem(w, qPrintable(visibleLyrics(w)->objectName() + "_reference")));
    }

    // A lyrics template's text box draws its fixed text, and the boxes draw in the template's
    // order, later ones on top (#397). Moving a box changes its stacking in place.
    void aTextBoxDrawsInTheTemplatesOrder()
    {
        QQuickWindow *w = output("audience");
        auto boxUnder = [](Template &t) {
            TextRegion box = newRegion(t, RegionSource::FixedText);
            box.text = "Sing along";
            t.regions.prepend(box);
        };
        m_live->show(throughTemplate(oneSlide("Joy"), boxUnder), 0);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy"));
        auto slotOf = [w](QQuickItem *text) { return findItem(w, qPrintable(text->objectName() + "Slot")); };
        QQuickItem *box = findItem(w, qPrintable(visibleLyrics(w)->objectName() + "_text"));
        QVERIFY(box);
        QCOMPARE(box->property("text").toString(), QStringLiteral("Sing along"));
        QVERIFY(slotOf(box)->z() < slotOf(visibleLyrics(w))->z());

        m_live->show(throughTemplate(oneSlide("Joy"), [](Template &t) {
            TextRegion box = newRegion(t, RegionSource::FixedText);
            box.text = "Sing along";
            t.regions << box;
        }), 0);
        QTRY_VERIFY((box = findItem(w, qPrintable(visibleLyrics(w)->objectName() + "_text")))
                    && slotOf(box)->z() > slotOf(visibleLyrics(w))->z());
    }

    // #180: Stage display templates with a Notes region render LiveState.currentNotes.
    void stageDisplayRendersSlideNotes()
    {
        openLibrary();
        Template t;
        t.name = "Notes stage";
        t.kind = TemplateKind::Stage;
        RegionStyle notesStyle;
        notesStyle.frame = QRectF(0.05, 0.75, 0.9, 0.2);
        TextRegion notesReg{"notes", "Notes", notesStyle, {}};
        notesReg.source = RegionSource::Notes;
        t.regions << notesReg;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);

        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        Song s = sample();
        s.groups[1].fitSlideOverrides();
        s.groups[1].slideOverrides[0]["notes"] = QStringLiteral("Acoustic solo on bridge");
        m_live->show(libraryItem(s), 1);
        QTRY_COMPARE(text(stage, "stageText_notes"), QStringLiteral("Acoustic solo on bridge"));

        m_live->next();
        QTRY_COMPARE(text(stage, "stageText_notes"), QString());
    }

    // A stage box draws its template's fill and shadow, as the audience output does (#390).
    void aStageBoxDrawsItsFillAndShadow()
    {
        openLibrary();
        Template t;
        t.name = "Filled stage";
        t.kind = TemplateKind::Stage;
        RegionStyle style;
        style.frame = QRectF(0.05, 0.1, 0.9, 0.5);
        style.opacity = 0.5;
        style.fill = {true, QStringLiteral("#223344"), 0.8, 0.03, 0.02};
        style.shadow = {true, QStringLiteral("#102030"), 0.7, 0.4, 0.01};
        TextRegion current{"current", "Current", style, {}};
        t.regions << current;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Joy to the world\nThe Lord is come"));
        QQuickItem *fill = findItem(stage, "stageFill_current");
        QVERIFY(fill && fill->isVisible());
        QCOMPARE(fill->property("color").value<QColor>(), QColor("#223344"));
        QVERIFY(qAbs(fill->opacity() - 0.5 * 0.8) < 1e-4);
        QCOMPARE(qRound(fill->property("radius").toReal()), qRound(1080 * 0.03));
        QCOMPARE(fill->mapRectToScene(QRectF(0, 0, fill->width(), fill->height())), QRectF(96, 108, 1728, 540));
        // The text sits inside the fill's padding, which is 2% of 1080, or 22 px.
        QQuickItem *label = findItem(stage, "stageText_current");
        QCOMPARE(label->mapRectToScene(QRectF(0, 0, label->width(), label->height())), QRectF(118, 130, 1684, 496));
        QQuickItem *shadow = findItem(stage, "stageShadow_current");
        QVERIFY(shadow && shadow->isVisible());
        QCOMPARE(shadow->property("shadowColor").value<QColor>(), QColor("#102030"));
        QCOMPARE(shadow->property("shadowOpacity").toReal(), 0.7);
        QVERIFY(!label->parentItem()->isVisible());   // drawn through the shadow instead
        snapshot(stage, "stage-fill-shadow");
        QVERIFY(!findItem(stage, "stageStroke_current")->isVisible());

        // And the box's stroke and shadow (#400).
        t.region("current")->style.boxStroke = {true, QStringLiteral("#ff8800"), 0.005};
        t.region("current")->style.boxShadow = {true, QStringLiteral("#000000"), 1.0, 0.5, 0.01};
        QVERIFY(templates->save(t).ok);
        QTRY_VERIFY(findItem(stage, "stageBoxShadow_current") && findItem(stage, "stageBoxShadow_current")->isVisible());
        QQuickItem *stroke = findItem(stage, "stageStroke_current");
        QCOMPARE(stroke->property("border").value<QObject *>()->property("color").value<QColor>(), QColor("#ff8800"));
        // Switched on while the box shows, the shadow draws the box through it. The software renderer
        // the offscreen tests use runs no shader effects.
        if (stage->rendererInterface()->graphicsApi() != QSGRendererInterface::Software)
            QTRY_VERIFY2(edgeIsOrange(stage, stroke), qPrintable(edgeColor(stage, stroke).name()));
        fill = findItem(stage, "stageFill_current");

        // Cleared text stays on the stage, dimmed, and its fill dims with it.
        m_live->clearText();
        QTRY_VERIFY(qAbs(fill->opacity() - 0.35 * 0.5 * 0.8) < 1e-4);
    }

    // A turned box is drawn turned about its center, on the audience output and on the stage (#401).
    void aTurnedBoxIsDrawnTurned_data() { bothOutputs(); }
    void aTurnedBoxIsDrawnTurned()
    {
        QFETCH(QString, window);
        // The box is 960 by 108 around the middle, so at 90 degrees it covers (960, 200) but not (600, 540).
        RegionStyle style = plainBox();
        style.frame = QRectF(0.25, 0.45, 0.5, 0.1);
        style.fill = {true, QStringLiteral("#ff8800"), 1.0, 0.0, 0.0};
        const auto orangeAt = [](QQuickWindow *w, QPoint at) {
            const QImage shot = w->grabWindow();
            const QColor c = shot.pixelColor(at * shot.devicePixelRatio());
            return c.red() > 200 && c.blue() < 60;
        };
        QQuickWindow *w = showBox(window, style, QStringLiteral("i"));
        QVERIFY(w);
        QTRY_VERIFY(orangeAt(w, {600, 540}));
        QVERIFY(!orangeAt(w, {960, 200}));
        snapshot(w, window + "-turned-0");

        style.rotation = 90;
        showBox(window, style, QStringLiteral("i"));
        QTRY_VERIFY(orangeAt(w, {960, 200}));
        QVERIFY(orangeAt(w, {960, 900}));
        QVERIFY(!orangeAt(w, {600, 540}));
        snapshot(w, window + "-turned-90");

        // The turn is clockwise, so at 15 degrees the right end is lower than the left end.
        style.rotation = 15;
        showBox(window, style, QStringLiteral("i"));
        QTRY_VERIFY(orangeAt(w, {1346, 644}));
        QVERIFY(orangeAt(w, {574, 436}));
        QVERIFY(!orangeAt(w, {1346, 436}));
        snapshot(w, window + "-turned-15");
    }

    // The fill goes behind each line that has words, and the output shows between and beside them (#402).
    void aLineFillLeavesTheRestOfTheBoxClear()
    {
        QQuickWindow *w = showBox("audience", lineFill(), QStringLiteral("Joy\n\nWorld of wonders"));
        QVERIFY(w);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy\n\nWorld of wonders"));
        const QList<QRect> bars = barsIn(w);
        QCOMPARE(bars.size(), 2);   // the empty line has none
        const int line = visibleLyrics(w)->property("contentHeight").toInt() / 3;
        const int words = visibleLyrics(w)->property("contentWidth").toInt();
        QVERIFY2(qAbs(bars[1].width() - (words + 2 * 11)) <= 2, qPrintable(QString::number(bars[1].width())));
        QVERIFY(bars[0].width() < bars[1].width() / 2);
        for (const QRect &bar : bars) {
            QVERIFY(qAbs(bar.center().x() - 960) <= 1);
            QVERIFY2(qAbs(bar.height() - (line + 2 * 11)) <= 2, qPrintable(QString::number(bar.height())));
        }
        QVERIFY(qAbs(bars[1].top() - bars[0].top() - 2 * line) <= 2);
        snapshot(w, "audience-line-fill");

        // Cleared, the bars go with the words.
        m_live->clearText();
        QTRY_COMPARE(barsIn(w).size(), 0);
    }

    // Bars that overlap are one shade, and their opacity is the fill's times the text's (#402).
    void overlappingBarsAreOneShade()
    {
        RegionStyle style = lineFill();
        style.fill.padding = 0.03;   // 32 pixels, so two lines' bars overlap by 64
        style.opacity = 0.5;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy\nJoy"));
        QVERIFY(w);
        QTRY_COMPARE(barsIn(w).size(), 1);
        const QRect bars = barsIn(w).first();
        QVERIFY(bars.height() < 2 * (visibleLyrics(w)->property("contentHeight").toInt() / 2 + 64) - 60);
        const QImage shot = w->grabWindow();
        for (int y = bars.top() + 1; y < bars.bottom(); ++y) {
            const QColor c = shot.pixelColor(QPoint(bars.left() + 10, y) * shot.devicePixelRatio());
            QVERIFY2(qAbs(c.red() - 64) <= 2 && qAbs(c.green() - 34) <= 2 && c.blue() <= 2, qPrintable(c.name()));
        }
    }

    // The bars are where the words are, and never past the frame's sides (#402).
    void barsFollowTheTextsAlignment()
    {
        RegionStyle style = lineFill();
        style.hAlign = HAlign::Right;
        style.vAlign = VAlign::Bottom;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy\n\nWorld"));
        QVERIFY(w);
        const auto right = [](const QRect &bar) { return bar.right() + 1; };
        QTRY_COMPARE(barsIn(w).size(), 2);
        QTRY_COMPARE(right(barsIn(w).first()), 1440);
        QCOMPARE(right(barsIn(w).last()), 1440);
        QVERIFY(qAbs(barsIn(w).last().bottom() + 1 - 756) <= 1);

        style.hAlign = HAlign::Left;
        style.vAlign = VAlign::Top;
        showBox("audience", style, QStringLiteral("Joy\n\nWorld"));
        QTRY_COMPARE(barsIn(w).first().topLeft(), QPoint(480, 324));
        QCOMPARE(barsIn(w).last().left(), 480);

        // Text that wraps to the full width, and text too long for the box, stay inside it as well.
        showBox("audience", style, QStringLiteral("World of wonders ").repeated(20));
        QTRY_VERIFY(visibleLyrics(w)->property("truncated").toBool());
        for (const QRect &bar : barsIn(w))
            QVERIFY(QRect(480, 324, 960, 432).contains(bar));
    }

    // The bars turn and flip with the box (#401, #402).
    void barsTurnAndFlipWithTheBox()
    {
        RegionStyle style = lineFill();
        style.hAlign = HAlign::Left;
        style.vAlign = VAlign::Top;
        style.flipH = true;
        QQuickWindow *w = showBox("audience", style, QStringLiteral("Joy"));
        QVERIFY(w);
        QTRY_COMPARE(barsIn(w).size(), 1);
        QTRY_COMPARE(barsIn(w).first().topRight(), QPoint(1439, 324));

        // Turned a quarter clockwise about (960, 540), the box's top left corner is at the top right.
        style.flipH = false;
        const QSize upright = barsIn(w).first().size();
        QVERIFY(upright.width() < 300 && upright.height() < 150);   // the bar, not the 960 by 432 box
        style.rotation = 90;
        showBox("audience", style, QStringLiteral("Joy"));
        QTRY_VERIFY(barsIn(w).size() == 1 && qAbs(barsIn(w).first().top() - 60) <= 1);
        const QRect turned = barsIn(w).first();
        QVERIFY(qAbs(turned.right() + 1 - 1176) <= 1);
        QVERIFY(qAbs(turned.height() - upright.width()) <= 2 && qAbs(turned.width() - upright.height()) <= 2);
        snapshot(w, "audience-line-fill-turned");
    }

    // The first frame after a cut has the new slide's bars, at the size its text shrank to (#402).
    void theBarsCutWithTheText()
    {
        RegionStyle style = lineFill();
        style.minSize = 0.03;
        Song song = oneSlide(QStringLiteral("Joy"));
        const QString longSlide = QStringLiteral("Let every heart prepare him room ").repeated(5);
        song.groups[0].slides << longSlide << QStringLiteral("World");
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(song, [&](Template &t) { t.regions[0].style = style; }), 0);
        QTRY_COMPARE(barsIn(w).size(), 1);
        for (const QString &slide : {longSlide, QStringLiteral("World")}) {
            m_live->next();
            const QImage first = w->grabWindow();
            QCOMPARE(shownLyrics(w), slide);
            QTest::qWait(100);
            QCOMPARE(w->grabWindow(), first);
            const int words = visibleLyrics(w)->property("contentWidth").toInt();
            int widest = 0;
            for (const QRect &bar : barsIn(w))
                widest = std::max(widest, bar.width());
            QVERIFY2(qAbs(widest - (words + 2 * 11)) <= 2, qPrintable(QStringLiteral("%1, words %2").arg(widest).arg(words)));
        }
    }

    // During a fade the bars are as faint as their words (#402).
    void theBarsFadeWithTheText()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) {
            t.regions[0].style = lineFill();
            t.transitions.content = {TransitionKind::Fade, kLongFadeMs};
        }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        m_live->next();
        QTRY_VERIFY(visibleLyrics(w)->opacity() > 0.2);
        for (const char *name : {"lyricsA", "lyricsB"}) {
            QQuickItem *bars = findItem(w, qPrintable(QString(name) + "FillLines"));
            QVERIFY(bars);
            QVERIFY(qAbs(bars->opacity() - 0.5 * findItem(w, name)->opacity()) < 1e-4);
        }
    }

    // A lower third's bars show on the audience output and on the livestream (#402).
    void aLowerThirdHasBarsOnBothOutputs()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        Template t = builtInLowerThirdTemplate();
        t.id = QUuid::createUuid();
        const QRectF frame = t.regions[0].style.frame;
        t.regions[0].style = lineFill();
        t.regions[0].style.frame = frame;
        t.regions[0].style.maxSize = t.regions[0].style.minSize = 0.04;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Text;
        item.title = item.body = QStringLiteral("Pastor Jane Doe\nWelcome");
        overrides::setTemplate(item.overrides, t.id);
        m_live->show(liveItem(item, std::nullopt, templateSet({t}), {}), 0);
        QTRY_COMPARE(barsIn(audience).size(), 2);
        for (const QRect &bar : barsIn(audience))
            QVERIFY(bar.width() < 0.5 * 1920 * frame.width());
        snapshot(audience, "audience-line-fill-lower-third");
        for (QQuickWindow *w : {audience, livestream}) {
            QObject *layer = findItem(w, w == audience ? "audienceLowerThird" : "livestreamLowerThird");
            QVERIFY(layer);
            QQuickItem *bars = findItem(w, "lowerThirdAFillLines");
            if (!bars || !bars->isVisible())
                bars = findItem(w, "lowerThirdBFillLines");
            QVERIFY2(bars && bars->isVisible(), qPrintable(w->title()));
        }
    }

    // The stage has no lines to put a fill behind, so a file that asks for it gets a filled box (#402).
    void aStageBoxFillsTheWholeBox()
    {
        QQuickWindow *w = showBox("stage", lineFill(), QStringLiteral("Joy"));
        QVERIFY(w);
        QTRY_COMPARE(text(w, "stageText_current"), QStringLiteral("Joy"));
        QTRY_VERIFY(findItem(w, "stageFill_current") && findItem(w, "stageFill_current")->isVisible());
        QTRY_VERIFY(qAbs(w->grabWindow().pixelColor(490, 334).red() - 128) <= 1);
    }

    // A flip mirrors the text with its box. The flip applies before the rotation. Text on the left is
    // mirrored to the right, and turning it 90 degrees clockwise puts it at the bottom (#401).
    void aFlipComesBeforeTheRotation_data() { bothOutputs(); }
    void aFlipComesBeforeTheRotation()
    {
        QFETCH(QString, window);
        RegionStyle style = plainBox();
        style.frame = QRectF(0.25, 0.4, 0.5, 0.2);
        style.maxSize = style.minSize = 0.1;
        style.hAlign = HAlign::Left;
        // Returns the middle of the text's light pixels, relative to the middle of the output. Returns null
        // if there are none.
        const auto textAt = [](QQuickWindow *w) {
            const QImage shot = w->grabWindow();
            QPointF sum;
            int n = 0;
            for (int y = 0; y < shot.height(); y += 4) {
                for (int x = 0; x < shot.width(); x += 4) {
                    if (qGray(shot.pixel(x, y)) > 200) {
                        sum += QPointF(x, y);
                        ++n;
                    }
                }
            }
            return n < 20 ? QPointF() : sum / n / shot.devicePixelRatio() - QPointF(960, 540);
        };
        const QString words = QStringLiteral("MMM");
        QQuickWindow *w = showBox(window, style, words);
        QVERIFY(w);
        QTRY_VERIFY(textAt(w).x() < -200);

        style.flipH = true;
        showBox(window, style, words);
        QTRY_VERIFY(textAt(w).x() > 200);
        snapshot(w, window + "-flipped");

        style.rotation = 90;
        showBox(window, style, words);
        QTRY_VERIFY(textAt(w).y() > 200);
        QVERIFY(qAbs(textAt(w).x()) < 60);

        // Flipping the box vertically moves text at the top to the bottom.
        style = plainBox();
        style.frame = QRectF(0.25, 0.1, 0.5, 0.8);
        style.maxSize = style.minSize = 0.1;
        style.vAlign = VAlign::Top;
        style.flipV = true;
        showBox(window, style, words);
        QTRY_VERIFY(textAt(w).y() > 200);
    }

    // A stage box with a shadow that starts empty draws its box once text arrives (#400). The stage
    // window opens with nothing live, so the box is hidden when its shadow effect is made.
    void aStageBoxThatStartsEmptyDrawsThroughItsShadow()
    {
        openLibrary();
        Template t;
        t.name = "Shadowed stage";
        t.kind = TemplateKind::Stage;
        RegionStyle style;
        style.frame = QRectF(0.05, 0.1, 0.9, 0.5);
        style.boxStroke = {true, QStringLiteral("#ff8800"), 0.005};
        style.boxShadow = {true, QStringLiteral("#000000"), 1.0, 0.5, 0.01};
        t.regions << TextRegion{"current", "Current", style, {}};
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        QQuickItem *stroke = findItem(stage, "stageStroke_current");
        QTRY_VERIFY(stroke);
        QVERIFY(!stroke->isVisible());   // nothing live yet
        QTest::qWait(200);   // a frame or two drawn with the box hidden
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Joy to the world\nThe Lord is come"));
        QVERIFY(findItem(stage, "stageBoxShadow_current"));
        // The software renderer the offscreen tests use runs no shader effects.
        if (stage->rendererInterface()->graphicsApi() != QSGRendererInterface::Software)
            QTRY_VERIFY2(edgeIsOrange(stage, stroke), qPrintable(edgeColor(stage, stroke).name()));
    }

    void theFadeTransitionCrossfades()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Fade, 300}; }), 1);
        QTRY_COMPARE(visibleLyrics(w)->opacity(), 1.0);
        m_live->next();
        QTest::qWait(50);
        QVERIFY(visibleLyrics(w)->opacity() < 1.0);   // still fading in
        QTRY_COMPARE(visibleLyrics(w)->opacity(), 1.0);
        QTRY_COMPARE(hiddenLyrics(w)->opacity(), 0.0);
    }

    // AudienceLyrics skips rebuilding regions whose style hasn't changed by comparing styles
    // with ==, so QML must compare them by value.
    void qmlComparesRegionStylesByValue()
    {
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\nQtObject {\n"
                          "    property regionStyle a\n    property regionStyle b\n"
                          "    function same(): bool { return a == b }\n}",
                          QUrl());
        std::unique_ptr<QObject> o(component.create());
        QVERIFY2(o, qPrintable(component.errorString()));
        RegionStyle style = builtInScriptureTemplate().region("reference")->style;
        o->setProperty("a", QVariant::fromValue(style));
        o->setProperty("b", QVariant::fromValue(style));
        bool same = false;
        QVERIFY(QMetaObject::invokeMethod(o.get(), "same", Q_RETURN_ARG(bool, same)));
        QVERIFY(same);
        style.color = "#ffcc00";
        o->setProperty("b", QVariant::fromValue(style));
        QVERIFY(QMetaObject::invokeMethod(o.get(), "same", Q_RETURN_ARG(bool, same)));
        QVERIFY(!same);
    }

    // #205 review: in a fade between two readings' slides, each layer keeps its own reference,
    // so the old one fades out with its passage rather than take the new one's.
    void eachFadingLayerKeepsItsOwnRegions()
    {
        QQuickWindow *w = output("audience");
        Template t = builtInScriptureTemplate();
        t.id = QUuid::createUuid();
        t.name = "Fading";
        t.transitions.content = {TransitionKind::Fade, kLongFadeMs};
        m_live->show(scriptureReading(t), 0);
        QTRY_COMPARE(visibleLyrics(w)->opacity(), 1.0);
        m_live->next();
        QTRY_VERIFY(visibleLyrics(w)->opacity() > 0 && visibleLyrics(w)->opacity() < 1);
        const QString in = visibleLyrics(w)->objectName(), out = hiddenLyrics(w)->objectName();
        QCOMPARE(findItem(w, qPrintable(in + "_reference"))->property("text").toString(), QStringLiteral("John 3:17"));
        QCOMPARE(findItem(w, qPrintable(out + "_reference"))->property("text").toString(), QStringLiteral("John 3:16"));
        QVERIFY(hiddenLyrics(w)->opacity() > 0);   // still fading out
        QTRY_COMPARE_WITH_TIMEOUT(hiddenLyrics(w)->opacity(), 0.0, 3 * kLongFadeMs);
    }

    // #96: Next mid-fade ends on the newest slide. The slide that was fading out goes at
    // once, so no more than two slides ever show and none changes its text while visible.
    void aFadeInterruptedByNextEndsOnTheNewSlide()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Fade, kLongFadeMs}; }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        m_live->next();
        QTest::qWait(150);
        QQuickItem *second = visibleLyrics(w);
        const double secondAt = second->opacity();
        QVERIFY(secondAt > 0 && secondAt < 1);
        m_live->next();
        QQuickItem *third = visibleLyrics(w);
        QCOMPARE(third->property("text").toString(), QStringLiteral("And heaven and nature sing"));
        QCOMPARE(third->opacity(), 0.0);   // fades in from nothing, not from where the first slide was
        QCOMPARE(second->opacity(), secondAt);   // fades out from where it was
        QTRY_COMPARE_WITH_TIMEOUT(third->opacity(), 1.0, 3 * kLongFadeMs);
        QTRY_COMPARE_WITH_TIMEOUT(second->opacity(), 0.0, 3 * kLongFadeMs);
        QCOMPARE(shownLyrics(w), QStringLiteral("And heaven and nature sing"));
    }

    void clearingDuringAFadeEndsCleared()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Fade, kLongFadeMs}; }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        m_live->next();
        QTest::qWait(150);
        m_live->clearText();
        QTRY_VERIFY_WITH_TIMEOUT(!change(w)->property("running").toBool(), 3 * kLongFadeMs);
        QCOMPARE(shownLyrics(w), QString());
        QCOMPARE(hiddenLyrics(w)->opacity(), 0.0);
    }

    // #414: a push slides the new slide in from the right as the old one leaves to the left, side
    // by side and both opaque, and ends with the new one in place.
    void aPushMovesTheNewTextInFromTheRight()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Push, kLongFadeMs}; }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        m_live->next();
        QTRY_VERIFY_WITH_TIMEOUT(visibleLayer(w)->x() > 0 && visibleLayer(w)->x() < w->width(), kLongFadeMs);
        QCOMPARE(hiddenLayer(w)->x(), visibleLayer(w)->x() - visibleLayer(w)->width());
        QCOMPARE(visibleLyrics(w)->opacity(), 1.0);
        QCOMPARE(hiddenLyrics(w)->opacity(), 1.0);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLayer(w)->x(), 0.0, 3 * kLongFadeMs);
        QCOMPARE(hiddenLyrics(w)->opacity(), 0.0);
        QCOMPARE(hiddenLayer(w)->x(), 0.0);
    }

    // #414: Next mid-push ends with the newest slide in place; the one cut short doesn't stay
    // off to one side.
    void aPushInterruptedByNextEndsInPlace()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Push, kLongFadeMs}; }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        m_live->next();
        QTRY_VERIFY_WITH_TIMEOUT(visibleLayer(w)->x() > 0, kLongFadeMs);
        m_live->next();
        QTRY_COMPARE_WITH_TIMEOUT(visibleLayer(w)->x(), 0.0, 3 * kLongFadeMs);
        QCOMPARE(shownLyrics(w), QStringLiteral("And heaven and nature sing"));
        QCOMPARE(hiddenLyrics(w)->opacity(), 0.0);
        QCOMPARE(hiddenLayer(w)->x(), 0.0);
    }

    // Clearing uses the layer's transition: the live slide's.
    void clearingTheTextFadesWithTheSlidesTransition()
    {
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Fade, kLongFadeMs}; }), 1);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 3 * kLongFadeMs);
        QQuickItem *shown = visibleLyrics(w);
        m_live->clearText();
        // Fading out, not cut: seen partway within the fade. Polled, since a slow runner may
        // not have run a frame of it yet after any fixed wait.
        QTRY_VERIFY_WITH_TIMEOUT(shown->opacity() > 0 && shown->opacity() < 1, kLongFadeMs);
        QTRY_COMPARE_WITH_TIMEOUT(shown->opacity(), 0.0, 3 * kLongFadeMs);
    }

    // During a fade each slide keeps its own look: the outgoing one isn't restyled as the new one.
    void eachSlideFadesWithItsOwnStyle()
    {
        Song song = sample();
        song.groups[2].slideOverrides = {{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}}};
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(song, [](Template &t) { t.transitions.content = {TransitionKind::Fade, 300}; }), 2);
        QTRY_COMPARE(visibleLyrics(w)->opacity(), 1.0);
        QQuickItem *verse = visibleLyrics(w);
        m_live->next();
        QCOMPARE(visibleLyrics(w)->property("color").value<QColor>(), QColor("#ffcc00"));
        QCOMPARE(verse->property("color").value<QColor>(), QColor("#ffffff"));
        QCOMPARE(verse->property("text").toString(), QStringLiteral("Let earth receive her King"));
    }

    void clearedTextLeavesTheAudienceAndStaysOnStage()
    {
        QQuickWindow *audience = output("audience");
        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(sample()), 1);
        m_live->clearText();
        QTRY_COMPARE(shownLyrics(audience), QString());
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Joy to the world\nThe Lord is come"));
        QCOMPARE(findItem(stage, "stageText_current")->opacity(), 0.35);   // dimmed
        QVERIFY(findItem(stage, "stageCleared_current")->isVisible());
        snapshot(stage, "stage-cleared");
    }

    void longSlidesShrinkToFit()
    {
        QQuickWindow *w = output("audience");
        m_live->show(libraryItem(oneSlide("short")), 0);
        QTRY_VERIFY(visibleLyrics(w));
        const int full = pixelSize(visibleLyrics(w));

        m_live->show(libraryItem(oneSlide(QStringList(8, "A line of a long verse that keeps going").join('\n'))), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString().startsWith("A line"));
        QQuickItem *text = visibleLyrics(w);
        QVERIFY2(pixelSize(text) < full, qPrintable(QString::number(pixelSize(text))));
        QVERIFY(text->property("contentHeight").toReal() <= text->height());
        snapshot(w, "audience-long");
    }

    void textNeverOverflowsTheSafeArea()
    {
        QQuickWindow *w = output("audience");
        m_live->show(libraryItem(oneSlide(QStringList(60, "far too many words for one slide").join('\n'))), 0);
        QTRY_VERIFY(visibleLyrics(w) && visibleLyrics(w)->property("text").toString().startsWith("far"));
        QQuickItem *text = visibleLyrics(w);
        QVERIFY(text->property("contentHeight").toReal() <= text->height());
        QVERIFY(text->property("truncated").toBool());   // elided at the smallest size
        // Inside the safe area, not just inside the window.
        const QRectF box = text->mapRectToScene(QRectF(0, 0, text->width(), text->height()));
        QVERIFY(box.top() >= 1080 * 0.08 - 1 && box.bottom() <= 1080 * 0.92 + 1);
        QVERIFY(box.left() >= 1920 * 0.06 - 1 && box.right() <= 1920 * 0.94 + 1);
    }

    void stageShowsGroupPositionNextAndClock()
    {
        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_next"), QStringLiteral("Let earth receive her King"));
        QCOMPARE(text(stage, "stageText_current"), QStringLiteral("Joy to the world\nThe Lord is come"));
        QCOMPARE(findItem(stage, "stageText_current")->opacity(), 1.0);
        QVERIFY(!findItem(stage, "stageCleared_current")->isVisible());
        QCOMPARE(text(stage, "stageText_title"), QStringLiteral("Joy to the World   2 / 4"));
        QCOMPARE(text(stage, "stageText_group"), QStringLiteral("Verse 1"));
        QCOMPARE(findItem(stage, "stagePill_group")->property("color").value<QColor>(), QColor("#0078cc"));
        QVERIFY(QTime::fromString(text(stage, "stageText_clock"), "h:mm:ss").isValid());
        snapshot(stage, "stage");

        m_live->goToSlide(3);
        QTRY_COMPARE(text(stage, "stageText_next"), QStringLiteral("(end of song)"));
    }

    // A clock box draws in its template's format (#394): 12-hour, AM/PM, no seconds.
    void stageClockFollowsItsFormat()
    {
        openLibrary();
        Template t;
        t.name = "Clock";
        t.kind = TemplateKind::Stage;
        t.regions << TextRegion{"clock", "Clock", RegionStyle{}, {}, RegionSource::Clock,
                                ClockFormat{true, true, false}};
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        // The test reads both sides again on each try, so a minute changing during the check
        // doesn't fail it.
        QTRY_COMPARE(text(stage, "stageText_clock"), formatClock(QTime::currentTime(), t.regions[0].clock, QLocale()));
    }

    // A stage message (#373) appears in the stage's Message box and on no other output.
    void aStageMessageShowsOnTheStageOnly()
    {
        openLibrary();
        QQuickWindow *stage = output("stage");
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        QTRY_VERIFY(findItem(stage, "stageText_message"));
        QCOMPARE(text(stage, "stageText_message"), QString());
        QVERIFY(!findItem(stage, "stageFill_message")->isVisible());

        const StageMessage message{QUuid::createUuid(), "Wrap up, it's {clock}", 0};
        m_live->stageMessage()->setSaved({message});
        QVERIFY(m_live->stageMessage()->show(message.id));
        // Each try reads both sides again, so the check still passes if the second changes during it.
        const auto expected = [] {
            return QStringLiteral("Wrap up, it's ") + formatClock(QTime::currentTime(), ClockFormat{}, QLocale());
        };
        QTRY_COMPARE(text(stage, "stageText_message"), expected());
        QVERIFY(findItem(stage, "stageFill_message")->isVisible());
        QVERIFY(anyTextContains(stage->contentItem(), "Wrap up"));
        QVERIFY(!anyTextContains(audience->contentItem(), "Wrap up"));
        QVERIFY(!anyTextContains(livestream->contentItem(), "Wrap up"));

        m_live->stageMessage()->clear();
        QTRY_COMPARE(text(stage, "stageText_message"), QString());
        QVERIFY(!findItem(stage, "stageFill_message")->isVisible());
    }

    // The stage timer (#372) appears in the stage's Timer box and in a message with {timer}. It appears
    // on no other output.
    void aStageTimerShowsOnTheStageOnly()
    {
        openLibrary();
        QQuickWindow *stage = output("stage");
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        QTRY_VERIFY(findItem(stage, "stageText_timer"));
        QCOMPARE(text(stage, "stageText_timer"), QString());
        QVERIFY(!findItem(stage, "stageFill_timer")->isVisible());

        const StageMessage message{QUuid::createUuid(), "Left: {timer}", 0};
        m_live->stageMessage()->setSaved({message});
        QVERIFY(m_live->stageMessage()->show(message.id));
        QTRY_COMPARE(text(stage, "stageText_message"), QStringLiteral("Left: --:--"));

        // The timer is paused, so its text can't change during the checks.
        const StageTimer sermon{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 754, {}, {}};
        const QDateTime now = QDateTime::currentDateTime();
        QVERIFY(m_live->stageTimer()->restore(startStageTimer(sermon, now).paused(now)));
        QTRY_COMPARE(text(stage, "stageText_timer"), QStringLiteral("12:34"));
        QTRY_COMPARE(text(stage, "stageText_message"), QStringLiteral("Left: 12:34"));
        QVERIFY(findItem(stage, "stageFill_timer")->isVisible());
        QVERIFY(!anyTextContains(audience->contentItem(), "12:34"));
        QVERIFY(!anyTextContains(livestream->contentItem(), "12:34"));

        // The timer counts from the Mac's clock, and passed zero 15 seconds ago.
        QVERIFY(m_live->stageTimer()->restore(startStageTimer(sermon, QDateTime::currentDateTime().addSecs(-769))));
        QTRY_VERIFY(text(stage, "stageText_timer").startsWith("-0:1"));

        QVERIFY(m_live->stageTimer()->clear());
        QTRY_COMPARE(text(stage, "stageText_timer"), QString());
        QVERIFY(!findItem(stage, "stageFill_timer")->isVisible());
    }

    // The time left in the audience's video (#563) appears in its box on the stage and on no other
    // output. When no video has an end, the box draws nothing, not even its fill.
    void aVideosTimeLeftShowsOnTheStageOnly()
    {
        m_fakePlayer = std::make_unique<BackgroundPlayer>(
            m_live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); });
        QVERIFY(m_engine->setExternalSingletonInstance("Visualis.Ui", "BackgroundPlayer", m_fakePlayer.get()));
        openLibrary();
        Template t;
        t.name = "Walk on";
        t.kind = TemplateKind::Stage;
        TextRegion box = newStageRegion(RegionSource::VideoTimeLeft);
        box.style.fill.enabled = true;
        t.regions << box;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        const QUuid video = addMedia(MediaAsset::Kind::Video, "/synthetic/opener.mp4");
        QVERIFY(m_live->setBackground(BackgroundRef::media(video), {}));
        QTRY_COMPARE(m_fakePlayer->showing().mediaAsset(), video);
        m_fakePlayer->seek(18'000);
        QTRY_VERIFY(findItem(stage, "stageText_video_time_left"));
        QCOMPARE(text(stage, "stageText_video_time_left"), QString());   // it loops
        QVERIFY(!findItem(stage, "stageFill_video_time_left")->isVisible());

        m_fakePlayer->setAtEnd(video, MediaAsset::AtEnd::Hold);
        QTRY_COMPARE(text(stage, "stageText_video_time_left"), QStringLiteral("1:42"));
        QVERIFY(findItem(stage, "stageFill_video_time_left")->isVisible());
        QVERIFY(!anyTextContains(audience->contentItem(), "1:42"));
        QVERIFY(!anyTextContains(livestream->contentItem(), "1:42"));

        m_live->clearBackground();
        QTRY_COMPARE(text(stage, "stageText_video_time_left"), QString());
        QVERIFY(!findItem(stage, "stageFill_video_time_left")->isVisible());
    }

    // The live service item's time (#562) appears in its box on the stage, even over black. It
    // appears on no other output.
    void anItemsTimeShowsOnTheStageOnly()
    {
        openLibrary();
        Template t;
        t.name = "On time";
        t.kind = TemplateKind::Stage;
        TextRegion box = newStageRegion(RegionSource::ItemTime);
        box.style.fill.enabled = true;
        t.regions << box;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        QTRY_VERIFY(findItem(stage, "stageText_item_time"));
        QCOMPARE(text(stage, "stageText_item_time"), QString());
        QVERIFY(!findItem(stage, "stageFill_item_time")->isVisible());

        // The item went live 3:10 ago. The checks must finish before its time reaches 3:20.
        ServiceItem welcome{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Text, .title = "Welcome"};
        welcome.body = "Good morning";
        welcome.importSnapshot = {{"lengthSeconds", 300}};
        const QDateTime start = QDateTime::currentDateTimeUtc().addSecs(-190);
        m_live->setClock([start] { return start; });
        m_live->setService(QUuid::createUuid(), {liveItem(welcome, std::nullopt, templateSet({}), {})});
        QVERIFY(m_live->goToItem(0));
        const QRegularExpression reading("^3:1\\d / 5:00$");
        QTRY_VERIFY(reading.match(text(stage, "stageText_item_time")).hasMatch());
        QVERIFY(findItem(stage, "stageFill_item_time")->isVisible());
        QTRY_VERIFY(anyTextContains(audience->contentItem(), "Good morning"));
        for (QQuickWindow *other : {audience, livestream})
            QVERIFY(!anyTextContains(other->contentItem(), "5:00"));

        QVERIFY(m_live->goToBlack());
        QCoreApplication::processEvents();
        QVERIFY(text(stage, "stageText_item_time").endsWith(" / 5:00"));
        for (QQuickWindow *other : {audience, livestream})
            QVERIFY(!anyTextContains(other->contentItem(), "5:00"));
    }

    // The stage draws its template's background color and a fixed-text box's text (#395), and
    // Default stays black.
    void stageDrawsItsBackgroundAndFixedText()
    {
        openLibrary();
        QQuickWindow *stage = output("stage");
        QTRY_VERIFY(findItem(stage, "stageBackground"));
        QCOMPARE(findItem(stage, "stageBackground")->property("color").value<QColor>(), QColor(Qt::black));

        Template t;
        t.name = "Labelled";
        t.kind = TemplateKind::Stage;
        t.backgroundColor = "#1a2b3c";
        TextRegion label{"label", "Label", RegionStyle{}, {}, RegionSource::FixedText};
        label.text = "NEXT";
        t.regions << label;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));
        QVERIFY(stageLayout()->problem().isEmpty());

        QTRY_COMPARE(text(stage, "stageText_label"), QStringLiteral("NEXT"));
        QTRY_COMPARE(findItem(stage, "stageBackground")->property("color").value<QColor>(), QColor("#1a2b3c"));
    }

    // The look-ahead boxes show the next slide's notes and the next groups, with the groups on
    // pills in their colors (#391).
    void stageDrawsTheLookAheadSources()
    {
        openLibrary();
        Template t;
        t.name = "Look ahead";
        t.kind = TemplateKind::Stage;
        const QList<std::pair<QString, RegionSource>> boxes = {{"notes", RegionSource::NextSlideNotes},
                                                               {"group", RegionSource::NextSlideGroup},
                                                               {"after", RegionSource::NextArrangementGroup}};
        for (qsizetype i = 0; i < boxes.size(); ++i) {
            RegionStyle style;
            style.frame = QRectF(0.05, 0.05 + 0.3 * i, 0.9, 0.25);
            TextRegion r{boxes[i].first, boxes[i].first, style, {}};
            r.source = boxes[i].second;
            t.regions << r;
        }
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));

        QQuickWindow *stage = output("stage");
        Song s = sample();
        s.groups[1].fitSlideOverrides();
        s.groups[1].slideOverrides[1]["notes"] = QStringLiteral("Build");
        m_live->show(libraryItem(s), 1);   // Verse 1, first slide
        QTRY_COMPARE(text(stage, "stageText_notes"), QStringLiteral("Build"));
        QCOMPARE(text(stage, "stageText_group"), QStringLiteral("Verse 1"));
        QCOMPARE(findItem(stage, "stagePill_group")->property("color").value<QColor>(), QColor("#0078cc"));
        QCOMPARE(text(stage, "stageText_after"), QStringLiteral("Chorus"));
        QCOMPARE(findItem(stage, "stagePill_after")->property("color").value<QColor>(), QColor("#cc004f"));
    }

    // The stage draws the current and next slide as the audience sees them, and mirrors the
    // audience output (#392). The slide images keep their text while the audience's text is cleared
    // or covered. The mirror shows exactly what the audience sees.
    void stageDrawsSlideImagesAndTheAudienceMirror()
    {
        saveImageTemplate();
        Song song = sample();
        song.id = QUuid::createUuid();
        song.defaultBackground = BackgroundRef::media(addStill(Qt::red));
        ServiceItem songItem{QUuid::createUuid(), ServiceItem::Kind::Song, song.title, song.id, {}, {}, {}, {}, {}, {}, {}};
        ServiceItem welcome{QUuid::createUuid(), ServiceItem::Kind::Text, "Welcome", {}, {}, {}, "Good morning", {}, {}, {}, {}};
        m_live->setService(QUuid::createUuid(), {liveItem(songItem, song, templateSet({}), {}),
                                                 liveItem(welcome, std::nullopt, templateSet({}), {})});
        QQuickWindow *stage = output("stage");
        QVERIFY(m_live->goToItem(0, 2));
        QTRY_COMPARE(slideText(stage, "stageImage_now"), QStringLiteral("Let earth receive her King"));
        QCOMPARE(slideText(stage, "stageImage_next"), QStringLiteral("And heaven and nature sing"));
        QCOMPARE(slideText(stage, "stageImage_mirror"), QStringLiteral("Let earth receive her King"));
        // The next slide keeps the background up now, so it draws that background live.
        QVERIFY(findIn(stage, "stageImage_next", "backgroundSlotA"));
        QVERIFY(findIn(stage, "stageImage_now", "backgroundSlotA"));

        QVERIFY(m_live->next());   // the song's last slide: next is the Welcome slide
        QTRY_COMPARE(slideText(stage, "stageImage_next"), QStringLiteral("Good morning"));
        m_live->clearText();
        QTRY_COMPARE(slideText(stage, "stageImage_mirror"), QString());
        QCOMPARE(slideText(stage, "stageImage_now"), QStringLiteral("And heaven and nature sing"));
        QCOMPARE(findItem(stage, "stageImage_now")->opacity(), 0.35);
        QVERIFY(findItem(stage, "stageCleared_now")->isVisible());

        QVERIFY(m_live->next());   // the last slide of the service
        QTRY_COMPARE(text(stage, "stageText_next"), QStringLiteral("(end of service)"));
        QVERIFY(!findIn(stage, "stageImage_next", "audienceLyrics"));
        snapshot(stage, "stage-images");
    }

    // The audience mirror shows go to black and a turned-off audience output, as the audience
    // does. The current slide image stays uncovered, so musicians keep their place (#392).
    void stageMirrorShowsTheCoverAndOutputOff()
    {
        saveImageTemplate();
        m_live->show(libraryItem(sample()), 1);
        QQuickWindow *stage = output("stage");
        QTRY_COMPARE(slideText(stage, "stageImage_mirror"), QStringLiteral("Joy to the world\nThe Lord is come"));
        QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(findIn(stage, "stageImage_mirror", "liveCover")->isVisible());
        QVERIFY(!findIn(stage, "stageImage_now", "liveCover")->isVisible());
        outputs()->setTurnedOff("audience", true);
        QTRY_VERIFY(findIn(stage, "stageImage_mirror", "audienceOff")->isVisible());
        QVERIFY(!findIn(stage, "stageImage_now", "audienceOff")->isVisible());
        outputs()->setTurnedOff("audience", false);
    }

    // The slide images take the audience's shape, so they look like what the audience sees (#392).
    void stageSlideImagesTakeTheAudiencesShape()
    {
        saveImageTemplate();
        m_live->show(libraryItem(sample()), 1);
        QQuickWindow *stage = output("stage");
        findItem(stage, "stageDisplay")->setProperty("slideAspect", 4.0 / 3.0);   // OutputController's is tst_outputdisplays
        QTRY_COMPARE(slideText(stage, "stageImage_now"), QStringLiteral("Joy to the world\nThe Lord is come"));
        const QRectF image = sceneRect(stage, "stageImage_now");
        QCOMPARE(qRound(image.width() * 3), qRound(image.height() * 4));
        // As wide as its box, which is 0.05, 0.05, 0.28, 0.4 of 1920x1080, and centered in it.
        QCOMPARE(qRound(image.width()), qRound(1920 * 0.28));
        QCOMPARE(qRound(image.center().x()), qRound(1920 * 0.19));
        QCOMPARE(qRound(image.center().y()), qRound(1080 * 0.25));
    }

    // A picture box with a padded fill keeps the picture inside the padding, centered (#392).
    void stageSlideImagesSitInsideTheFillsPadding()
    {
        saveImageTemplate(0.02);
        m_live->show(libraryItem(sample()), 1);
        QQuickWindow *stage = output("stage");
        QTRY_COMPARE(slideText(stage, "stageImage_now"), QStringLiteral("Joy to the world\nThe Lord is come"));
        const QRectF image = sceneRect(stage, "stageImage_now");
        const int pad = qRound(1080 * 0.02);
        QCOMPARE(qRound(image.width()), qRound(1920 * 0.28) - 2 * pad);
        QCOMPARE(qRound(image.center().x()), qRound(1920 * 0.19));
        QCOMPARE(qRound(image.center().y()), qRound(1080 * 0.25));
    }

    // A stage output that isn't on a display draws no pictures, so it takes no video frames
    // (#392). Many churches have no stage screen.
    void aHiddenStageDrawsNoPictures()
    {
        saveImageTemplate();
        m_live->show(libraryItem(sample()), 1);
        QQuickWindow *stage = output("stage");
        QTRY_VERIFY(findIn(stage, "stageImage_mirror", "background"));
        stage->hide();
        QTRY_VERIFY(!findIn(stage, "stageImage_mirror", "background"));
        stage->show();
        QTRY_VERIFY(findIn(stage, "stageImage_mirror", "background"));
    }

    // A stage template with no picture boxes draws no background, so it requests no video frames
    // from the player (#392).
    void aTextOnlyStageDrawsNoBackground()
    {
        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Joy to the world\nThe Lord is come"));
        QVERIFY(!findItem(stage, "backgroundSlotA"));
    }

    // #313: The stage draws a group with no color in groupNone, the same color the operator UI uses.
    void stagePillUsesGroupNoneForAGroupWithNoColor()
    {
        QQuickWindow *stage = output("stage");
        Song s = oneSlide("Uncolored");
        s.groups[0].color.clear();
        m_live->show(libraryItem(s), 0);
        QTRY_COMPARE(text(stage, "stageText_group"), QStringLiteral("Verse"));
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QCOMPARE(findItem(stage, "stagePill_group")->property("color").value<QColor>(),
                 theme->property("groupNone").value<QColor>());
    }

    // #379: a group label on a pill picks dark or light text from the pill's fill, like the operator
    // UI's slide labels. A label off a pill keeps the template's color.
    void stagePillLabelContrastsWithItsFill()
    {
        QQuickWindow *stage = output("stage");
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const auto labelColor = [&](const char *name) {
            return findItem(stage, name)->property("color").value<QColor>();
        };

        Song light = oneSlide("Light");
        light.groups[0].color = "#f2f2f2";
        m_live->show(libraryItem(light), 0);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Light"));
        QCOMPARE(labelColor("stageText_group"), theme->property("textOnBright").value<QColor>());
        QCOMPARE(labelColor("stageText_title"), QColor("#9aa4b2"));   // the built-in stage template's title color

        Song dark = oneSlide("Dark");
        dark.groups[0].color = "#202020";
        m_live->show(libraryItem(dark), 0);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Dark"));
        QCOMPARE(labelColor("stageText_group"), theme->property("textOnAccent").value<QColor>());
        QCOMPARE(labelColor("stageText_title"), QColor("#9aa4b2"));
    }

    // #379: a template's outline can lower the contrast of a label on a pill, so that label has no
    // outline. A label off a pill keeps the template's outline.
    void aStagePillLabelDrawsNoOutline()
    {
        openLibrary();
        Template t;
        t.name = "Outlined";
        t.kind = TemplateKind::Stage;
        RegionStyle outlined;
        outlined.outline = Outline{"#000000", 0.005};
        outlined.frame = QRectF(0.05, 0.05, 0.3, 0.1);
        TextRegion group{"pill", "Group", outlined, {}};
        group.source = RegionSource::GroupName;
        outlined.frame = QRectF(0.05, 0.3, 0.6, 0.1);
        TextRegion title{"plain", "Title", outlined, {}};
        title.source = RegionSource::ItemTitle;
        t.regions << group << title;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(t).ok);

        QQuickWindow *stage = output("stage");
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_pill"), QStringLiteral("Verse 1"));
        enum { Normal = 0, Outline = 1 };   // QML's Text.style values
        QCOMPARE(findItem(stage, "stageText_pill")->property("style").toInt(), int(Normal));
        QCOMPARE(findItem(stage, "stageText_plain")->property("style").toInt(), int(Outline));
    }

    void stageSaysNextIsBlankNotTheEnd()
    {
        // Verse, then the blank intro: the next slide is "" but the song isn't over.
        Song s = sample();
        s.arrangements[0].sequence = {s.groups[1].id, s.groups[0].id, s.groups[2].id};
        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(s), 1);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Let earth receive her King"));
        QCOMPARE(text(stage, "stageText_next"), QString());
    }

    // The Default stage template (#140) draws the slides where the fixed layout before it did,
    // measured from that layout at 1920x1080.
    void theDefaultStageKeepsTheOldLayout()
    {
        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_current"), QStringLiteral("Joy to the world\nThe Lord is come"));
        auto near = [](const QRectF &a, const QRectF &b) {
            return std::abs(a.x() - b.x()) <= 1 && std::abs(a.y() - b.y()) <= 1 && std::abs(a.width() - b.width()) <= 1
                && std::abs(a.height() - b.height()) <= 1;
        };
        const QRectF current = sceneRect(stage, "stageText_current");
        QVERIFY2(near(current, {32.4, 135.4, 1855, 576}), qPrintable(QDebug::toString(current)));
        const QRectF next = sceneRect(stage, "stageText_next");
        QVERIFY2(near(next, {32.4, 759.4, 1855, 288}), qPrintable(QDebug::toString(next)));
        QCOMPARE(pixelSize(findItem(stage, "stageText_current")), 108);   // 10% of the height
        const QRectF pill = sceneRect(stage, "stagePill_group");   // sized to "Verse 1"
        QVERIFY2(near(pill, {32.4, 32.4, 215, 80.2}), qPrintable(QDebug::toString(pill)));
        const QRectF title = sceneRect(stage, "stageText_title");
        QVERIFY2(std::abs(title.x() - 269.4) <= 1 && std::abs(title.width() - 1283) <= 1, qPrintable(QDebug::toString(title)));
        const QString platformFont = QFontInfo(QGuiApplication::font()).family();
        QCOMPARE(fontFamily(findItem(stage, "stageText_title")), platformFont);
        QCOMPARE(fontFamily(findItem(stage, "stageText_group")), platformFont);
    }

    // A stage template from the library, chosen for the stage output, draws its regions in its
    // own frames.
    void aChosenStageTemplateDrawsItsRegions()
    {
        const Template t = saveStageTemplate();
        QQuickWindow *stage = output("stage");
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_big"), QStringLiteral("Let earth receive her King"));
        QCOMPARE(sceneRect(stage, "stageText_big"), QRectF(960, 540, 768, 432));
        QCOMPARE(pixelSize(findItem(stage, "stageText_big")), 54);
        QVERIFY(!findItem(stage, "stageText_current"));   // Default's regions are gone
    }

    void anUnknownSourceDrawsNothing()
    {
        const Template t = saveStageTemplate();
        QQuickWindow *stage = output("stage");
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_big"), QStringLiteral("Let earth receive her King"));
        auto *later = findItem(stage, "stageText_later");
        QVERIFY(!later || !later->isVisible());
    }

    // #161: an edit to the chosen stage template, saved the way Theme mode saves it, redraws the
    // stage output. A moved region moves, and a new region draws.
    void editingTheChosenStageTemplateRedrawsTheStage()
    {
        Template t = saveStageTemplate();
        QQuickWindow *stage = output("stage");
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));
        m_live->show(libraryItem(sample()), 1);
        QTRY_COMPARE(text(stage, "stageText_big"), QStringLiteral("Let earth receive her King"));

        t.regions[0].style.frame = QRectF(0.1, 0.1, 0.4, 0.4);
        TextRegion now{"now", "Now", RegionStyle{}, {}};
        now.source = RegionSource::CurrentSlide;
        t.regions << now;
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(t).ok);
        QTRY_COMPARE(sceneRect(stage, "stageText_big"), QRectF(192, 108, 768, 432));
        QCOMPARE(text(stage, "stageText_now"), QStringLiteral("Joy to the world\nThe Lord is come"));
    }

    // The stage output's row in Settings → Displays picks its template and says why it isn't
    // the one showing.
    void theStageTemplateIsPickedInDisplaySettings()
    {
        const Template t = saveStageTemplate();
        const QString id = t.id.toString(QUuid::WithoutBraces);
        std::unique_ptr<QObject> settings = create("DisplaysPane");
        QQuickItem *combo = findItem(qobject_cast<QQuickItem *>(settings.get()), QLatin1String("stageTemplateChoice"));
        QVERIFY(combo);
        QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Default"));
        int index = -1;
        QVERIFY(QMetaObject::invokeMethod(combo, "indexOfValue", Q_RETURN_ARG(int, index), Q_ARG(QVariant, id)));
        QVERIFY(index > 0);   // after Default
        combo->setProperty("currentIndex", index);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index)));
        QCOMPARE(stageLayout()->templateId(), id);
        QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Band"));
    }

    void aBadStageChoiceShowsWhyInDisplaySettings()
    {
        QSettings().setValue("outputs/stage-template", QUuid::createUuid().toString(QUuid::WithoutBraces));
        std::unique_ptr<QObject> settings = create("DisplaysPane");
        auto *root = qobject_cast<QQuickItem *>(settings.get());
        QQuickItem *problem = findItem(root, QLatin1String("stageTemplateProblem"));
        QVERIFY(problem && problem->isVisible());
        QVERIFY2(problem->property("text").toString().contains("isn't in the library"),
                 qPrintable(problem->property("text").toString()));
        // It shows what's drawn: Default.
        QCOMPARE(findItem(root, QLatin1String("stageTemplateChoice"))->property("currentText").toString(),
                 QStringLiteral("Default"));
    }

    // Settings → Bibles shows the library's default and fallback translation, even when this
    // build has no bundled Bibles to list.
    void theBiblesPageShowsTheDefaultAndFallback()
    {
        openLibrary();
        std::unique_ptr<QObject> pane = create("BiblesPane");
        auto *content = qobject_cast<QQuickItem *>(pane.get());
        QVERIFY(content);
        QQuickItem *defaultChoice = findItem(content, QLatin1String("defaultTranslationChoice"));
        QQuickItem *fallbackChoice = findItem(content, QLatin1String("fallbackTranslationChoice"));
        QVERIFY(defaultChoice && fallbackChoice);
        QCOMPARE(defaultChoice->property("displayText").toString(), QStringLiteral("KJV"));
        QCOMPARE(fallbackChoice->property("displayText").toString(), QStringLiteral("BSB"));
        QVERIFY(findItem(content, QLatin1String("esvKeyField")));
    }

    // #98: a still from the media library reaches the audience's pixels, stays through slide
    // changes, and the stage display never shows it.
    void aStillBackgroundShowsOnTheAudience()
    {
        QQuickWindow *w = output("audience");
        QQuickWindow *stage = output("stage");
        m_live->show(libraryItem(sample()), 0);   // the blank intro: nothing over the still
        const QUuid still = addStill(Qt::red);
        QVERIFY(m_live->setBackground(BackgroundRef::media(still), {}));
        QTRY_COMPARE_WITH_TIMEOUT(player()->showing().mediaAsset(), still, 5000);
        QTRY_VERIFY(isMostly(w->grabWindow(), Qt::red));
        QVERIFY(!stage->findChild<QQuickItem *>("background"));
        m_live->next();
        m_live->previous();
        QTRY_VERIFY(isMostly(w->grabWindow(), Qt::red));
        snapshot(w, "still-background");
    }

    // #422: turning an output off cuts it to black on the next frame, with no fade, and nothing
    // live draws over the black. Turning it back on shows the background again. Neither changes
    // the live state or emits placementChanged. This window isn't placed by OutputController, so
    // whether a placed output stays shown is left to a test with a second screen.
    void turningAnOutputOffCutsToBlackAndBack()
    {
        QQuickWindow *w = output("audience");
        // No shadow, so the lyrics draw as plain Text: MultiEffect draws nothing offscreen.
        m_live->show(throughTemplate(sample(), [](Template &t) { t.regions[0].style.shadow.enabled = false; }), 1);
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::red), 5000);
        // The lyrics are in the frame, so the black check below would see them over the cover.
        QTRY_VERIFY(!isAll(w->grabWindow(), Qt::red));
        const QString slide = shownLyrics(w);
        QSignalSpy placement(outputs(), &OutputController::placementChanged);
        QSignalSpy live(m_live, &LiveState::changed);

        outputs()->setTurnedOff("audience", true);
        QVERIFY(isAll(w->grabWindow(), Qt::black));
        snapshot(w, "output-off");

        outputs()->setTurnedOff("audience", false);
        QVERIFY(isMostly(w->grabWindow(), Qt::red));
        QCOMPARE(shownLyrics(w), slide);
        QCOMPARE(live.count(), 0);
        QCOMPARE(placement.count(), 0);
    }

    // A test pattern (#426) draws over the slide, black and the logo, as go to black does. The live
    // state and the background player keep running under it, so ending it shows what was there.
    void aTestPatternCoversEverythingAndComesOffCleanly()
    {
        QQuickWindow *w = output("audience");
        m_live->show(plainLyrics(), 1);
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::red), 5000);
        QTRY_VERIFY(!isAll(w->grabWindow(), Qt::red));
        const QImage before = w->grabWindow();
        QSignalSpy live(m_live, &LiveState::changed);
        QSignalSpy slots_(player(), &BackgroundPlayer::slotsChanged);
        QSignalSpy transport(player(), &BackgroundPlayer::transportChanged);

        testPattern()->choose(TestPattern::White, "audience");
        QVERIFY(isAll(w->grabWindow(), Qt::white));
        testPattern()->stop();
        QCOMPARE(w->grabWindow(), before);
        QCOMPARE(live.count() + slots_.count() + transport.count(), 0);

        testPattern()->choose(TestPattern::White, "audience");
        QVERIFY(m_live->goToBlack());
        QVERIFY(isAll(w->grabWindow(), Qt::white));
        m_live->setLogo(addStill(Qt::blue));
        QVERIFY(m_live->goToLogo());
        QTRY_COMPARE(findItem(w, "coverLogo")->property("status").toInt(), 1);   // Image.Ready
        QVERIFY(isAll(w->grabWindow(), Qt::white));
        testPattern()->stop();
        QVERIFY(isMostly(w->grabWindow(), Qt::blue));
    }

    void anOutputThatsOffShowsNoTestPattern()
    {
        QQuickWindow *w = output("audience");
        outputs()->setTurnedOff("audience", true);
        testPattern()->choose(TestPattern::White, "");
        QVERIFY(isAll(w->grabWindow(), Qt::black));
        outputs()->setTurnedOff("audience", false);
        QVERIFY(isAll(w->grabWindow(), Qt::white));
    }

    // A pattern would cover the camera on a keyed stream, so the stream shows it only when the
    // operator chose the livestream or all outputs.
    void aTestPatternReachesTheLivestreamOnlyWhenItsPicked()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *w = output("livestream");
        testPattern()->choose(TestPattern::White, "audience");
        QVERIFY(isAll(w->grabWindow(), Qt::green));
        testPattern()->choose(TestPattern::White, "livestream");
        QVERIFY(isAll(w->grabWindow(), Qt::white));
        testPattern()->choose(TestPattern::White, "");
        QVERIFY(isAll(w->grabWindow(), Qt::white));
    }

    // Every output shows the performance statistics (#425) over the slide, black, a test pattern and an
    // output that's off. When the statistics are off, no part of them remains on the output.
    void thePerformanceStatisticsShowOnTopWhileTheyreOn()
    {
        livestreamLook()->setKeyed(true);
        for (const char *role : {"audience", "stage", "livestream"}) {
            QQuickWindow *w = output(role);
            testPattern()->choose(TestPattern::White, "");
            QVERIFY(!findItem(w, "performancePanel"));
            QVERIFY(isAll(w->grabWindow(), Qt::white));

            performanceStats()->setOn(true);
            QVERIFY(findItem(w, "performancePanel"));
            const QImage overPattern = w->grabWindow();
            QVERIFY(isMostly(overPattern, Qt::white));
            QVERIFY(!isAll(overPattern, Qt::white));
            snapshot(w, QStringLiteral("performance-%1").arg(role));

            const QColor offColor = qstrcmp(role, "livestream") == 0 ? Qt::green : Qt::black;
            outputs()->setTurnedOff(role, true);
            const QImage overOff = w->grabWindow();
            QVERIFY(isMostly(overOff, offColor));
            QVERIFY(!isAll(overOff, offColor));

            performanceStats()->setOn(false);
            QVERIFY(isAll(w->grabWindow(), offColor));
            QVERIFY(!findItem(w, "performancePanel"));
            outputs()->setTurnedOff(role, false);
            testPattern()->stop();
        }
    }

    // Unlike a test pattern, they stay on for a rehearsal.
    void thePerformanceStatisticsStayWhenASlideGoesLiveAndOnClearAll()
    {
        QQuickWindow *w = output("audience");
        performanceStats()->setOn(true);
        m_live->show(plainLyrics(), 1);
        QVERIFY(findItem(w, "performancePanel"));
        m_live->clearAll();
        QVERIFY(performanceStats()->on());
        QVERIFY(findItem(w, "performancePanel"));
    }

    // The statistics find the video that the output draws. The livestream draws none.
    void thePerformanceStatisticsMeasureTheVideoOnTheOutput()
    {
        m_fakePlayer = std::make_unique<BackgroundPlayer>(
            m_live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); });
        QVERIFY(m_engine->setExternalSingletonInstance("Visualis.Ui", "BackgroundPlayer", m_fakePlayer.get()));
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");
        const QUuid loop = addMedia(MediaAsset::Kind::Video, "/synthetic/loop.mp4");
        QVERIFY(m_live->setBackground(BackgroundRef::media(loop), {}));
        QTRY_COMPARE(m_fakePlayer->showing().mediaAsset(), loop);
        performanceStats()->setOn(true);
        const auto text = [](QQuickWindow *w) { return findItem(w, "performanceText")->property("text").toString(); };
        QVERIFY(text(audience).startsWith("1920 × 1080"));
        QTRY_VERIFY(text(audience).contains("arrived"));   // the line about the playing video
        QTRY_VERIFY(!text(livestream).contains("Measuring"));
        QVERIFY(!text(livestream).contains("arrived"));
    }

    // A gap counts only while something moves, so every output that draws a text fade has to report it to
    // the statistics. On the stage, only an audience mirror draws one.
    void thePerformanceStatisticsKnowWhenTheTextFades()
    {
        saveImageTemplate();
        const auto slide = [](int ms) {
            return throughTemplate(sample(), [ms](Template &t) { t.transitions.content = {TransitionKind::Fade, ms}; });
        };
        QList<OutputMeter *> meters;
        performanceStats()->setOn(true);
        for (const char *role : {"audience", "stage", "livestream"}) {
            meters << output(role)->findChild<OutputMeter *>();
            QVERIFY(meters.last());
            QVERIFY(!meters.last()->textChanging());
        }
        m_live->show(slide(60'000), 1);
        for (const OutputMeter *meter : meters)
            QTRY_VERIFY(meter->textChanging());
        m_live->goToBlack();   // hides the livestream's text, and only covers the audience's
        QVERIFY(meters[0]->textChanging());
        QVERIFY(!meters[2]->textChanging());
        m_live->show(slide(1), 0);
        for (const OutputMeter *meter : meters)
            QTRY_VERIFY(!meter->textChanging());
    }

    // The window draws each pattern, and each one looks different from the one before.
    void eachTestPatternDraws()
    {
        QQuickWindow *w = output("stage");
        QImage last = w->grabWindow();
        for (const auto &[kind, name] : {std::pair{TestPattern::Identify, "identify"}, std::pair{TestPattern::FocusGrid, "focus-grid"},
                                         std::pair{TestPattern::ColorBars, "color-bars"}, std::pair{TestPattern::GraySteps, "gray-steps"},
                                         std::pair{TestPattern::White, "white"}}) {
            testPattern()->choose(kind, "");
            const QImage drawn = w->grabWindow();
            QVERIFY2(drawn != last, name);
            last = drawn;
            snapshot(w, QStringLiteral("test-pattern-%1").arg(QLatin1String(name)));
        }
    }

    void switchingStillsShowsTheNewOne()
    {
        QQuickWindow *w = output("audience");
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::red), 5000);
        const QUuid blue = addStill(Qt::blue);
        QVERIFY(m_live->setBackground(BackgroundRef::media(blue), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::blue), 5000);
    }

    // #414: a push draws the new still coming in from the right beside the old one leaving left.
    void aPushDrawsTheStillsSideBySide()
    {
        QQuickWindow *w = output("audience");
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::red), 5000);
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::blue)), Transition{TransitionKind::Push, 3000}));
        const auto midPush = [w] {
            const QImage image = w->grabWindow();
            const int y = image.height() / 2;
            return matches(image.pixelColor(2, y), Qt::red) && matches(image.pixelColor(image.width() - 3, y), Qt::blue);
        };
        QTRY_VERIFY_WITH_TIMEOUT(midPush(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::blue), 5000);
    }

    // The background follows the player's opacity, so clearing the player hides the background.
    // tst_backgroundplayer's clearingUsesTheLayersTransition tests the transitions.
    void clearingTheBackgroundHidesIt()
    {
        QQuickWindow *w = output("audience");
        auto *background = w->findChild<QQuickItem *>("background");
        QVERIFY(background);
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        QCOMPARE(background->opacity(), 1.0);
        m_live->clearBackground();
        QCOMPARE(background->opacity(), 0.0);
        m_live->showBackground();
        QCOMPARE(background->opacity(), 1.0);
    }

    // A solid color background (#399) fills the output in every still fill mode.
    void aColorBackgroundFillsTheOutput()
    {
        const auto restore = qScopeGuard([this] { player()->setFillMode("fill"); });
        QQuickWindow *w = output("audience");
        player()->setFillMode("fit");
        QVERIFY(m_live->setBackground(BackgroundRef::solid("#0000FF"), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::blue), 5000);
    }

    void fillOrFitIsTheStillsFillMode()
    {
        QQuickWindow *w = output("audience");
        const QUuid still = addStill(Qt::red);
        QVERIFY(m_live->setBackground(BackgroundRef::media(still), {}));
        QTRY_COMPARE_WITH_TIMEOUT(player()->showing().mediaAsset(), still, 5000);
        QQuickItem *slot = findItem(w, player()->frontSlot() == 0 ? "backgroundSlotA" : "backgroundSlotB");
        QVERIFY(slot);
        QQuickItem *image = findItem(slot, QLatin1String("backgroundStill"));
        QVERIFY(image);
        QCOMPARE(image->property("fillMode").toInt(), 2);   // Image.PreserveAspectCrop
        player()->setFillMode("fit");
        QCOMPARE(image->property("fillMode").toInt(), 1);   // Image.PreserveAspectFit
        player()->setFillMode("fill");
    }

    void aFittedPicturesBarsFadeInWithIt_data()
    {
        QTest::addColumn<QSize>("size");
        // At 1920x1080, neither picture starts on a whole pixel: they're centered at 656.25 and 251.71.
        QTest::newRow("tall") << QSize(90, 160);
        QTest::newRow("wide") << QSize(333, 100);
    }
    // #420: a picture on Fit gets black bars. While it fades in, the old background darkens at the
    // rate of the fade in every pixel across the output, in the bars and behind the picture. A gap
    // between the two would keep the old background, and an overlap would be darker.
    void aFittedPicturesBarsFadeInWithIt()
    {
        QFETCH(QSize, size);
        QQuickWindow *w = output("audience");
        QVERIFY(m_live->setBackground(BackgroundRef::solid("#0000FF"), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(w->grabWindow(), Qt::blue), 5000);
        const QUuid still = addStill(Qt::red, size);
        m_scaling[still] = MediaAsset::Scaling::Fit;
        QVERIFY(m_live->setBackground(BackgroundRef::media(still), Transition{TransitionKind::Fade, 3000}));

        // Every pixel of the line through the middle that crosses both bars.
        const bool tall = size.height() > size.width();
        const auto across = [tall](const QImage &image) {
            QList<QColor> line;
            for (int i = 0; i < (tall ? image.width() : image.height()); ++i)
                line << (tall ? image.pixelColor(i, image.height() / 2) : image.pixelColor(image.width() / 2, i));
            return line;
        };
        const auto near = [](int channel, double expected) { return qAbs(channel - expected) < 12; };
        const auto incoming = [this] { return player()->frontSlot() == 0 ? player()->slotA() : player()->slotB(); };
        int partway = 0;
        QTRY_VERIFY_WITH_TIMEOUT(player()->changing(), 5000);
        while (player()->changing()) {
            const double in = incoming().opacity;
            const QList<QColor> line = across(w->grabWindow());
            for (qsizetype i = 0; i < line.size(); ++i) {
                QVERIFY2(near(line[i].blue(), 255 * (1 - in)),
                         qPrintable(QStringLiteral("at %1, pixel %2 is %3").arg(in).arg(i).arg(line[i].name())));
            }
            QVERIFY(line[2].red() < 12 && near(line[line.size() / 2].red(), 255 * in));
            partway += in > 0.05 && in < 0.95;
            QTest::qWait(20);
        }
        QVERIFY(partway > 0);

        const QList<QColor> line = across(w->grabWindow());
        const double shown = tall ? 1080 * 90 / 160.0 : 1920 * 100 / 333.0;
        const int start = qRound((line.size() - shown) / 2);
        for (const qsizetype i : {qsizetype(2), qsizetype(start - 3), line.size() - start + 3, line.size() - 3})
            QVERIFY2(matches(line[i], Qt::black), qPrintable(QString::number(i)));
        for (const qsizetype i : {qsizetype(start + 3), line.size() / 2, line.size() - start - 3})
            QVERIFY2(matches(line[i], Qt::red), qPrintable(QString::number(i)));
        snapshot(w, tall ? "fitted-portrait" : "fitted-wide");
    }

    // A file's own Fill overrides the setting (#420). Changing it while the file is live redraws the file.
    void aFilledPictureCoversTheOutputWhileStillsFit()
    {
        const auto restore = qScopeGuard([this] { player()->setFillMode("fill"); });
        QQuickWindow *w = output("audience");
        player()->setFillMode("fit");
        const QUuid tall = addStill(Qt::red, {90, 160});
        m_scaling[tall] = MediaAsset::Scaling::Fill;
        QVERIFY(m_live->setBackground(BackgroundRef::media(tall), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isAll(w->grabWindow(), Qt::red), 5000);
        player()->setScaling(tall, MediaAsset::Scaling::Fit);
        QVERIFY(matches(w->grabWindow().pixelColor(100, 540), Qt::black));
    }

    // The software renderer draws no video, so this checks only where the bars go around one (#420).
    // They wait for the first frame, because the video's shape isn't known before it.
    void aFittedVideoHasBarsAroundItsFrame()
    {
        m_fakePlayer = std::make_unique<BackgroundPlayer>(
            m_live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); });
        QVERIFY(m_engine->setExternalSingletonInstance("Visualis.Ui", "BackgroundPlayer", m_fakePlayer.get()));
        QQuickWindow *w = output("audience");
        const QUuid tall = addMedia(MediaAsset::Kind::Video, "/synthetic/phone.mp4");
        QVERIFY(m_live->setBackground(BackgroundRef::media(tall), {}));
        QTRY_COMPARE(m_fakePlayer->showing().mediaAsset(), tall);
        QQuickItem *slot = findItem(w, m_fakePlayer->frontSlot() == 0 ? "backgroundSlotA" : "backgroundSlotB");
        QVERIFY(slot);
        QQuickItem *bars = findItem(slot, QLatin1String("backgroundBars"));
        QVERIFY(bars);
        m_fakePlayer->setScaling(tall, MediaAsset::Scaling::Fit);
        QVERIFY(!bars->isVisible());

        auto *sink = slot->property("videoSink").value<QVideoSink *>();
        const auto deliver = [sink](const QSize &size, QtVideo::Rotation rotation) {
            QImage image(size, QImage::Format_RGB32);
            image.fill(Qt::red);
            QVideoFrame frame(image);
            frame.setRotation(rotation);
            sink->setVideoFrame(frame);
        };
        const QRectF upright(656.25, 0, 607.5, 1080), wide(0, 0, 1920, 1080);
        deliver({90, 160}, QtVideo::Rotation::None);
        QTRY_VERIFY(bars->isVisible());
        QCOMPARE(bars->property("picture").toRectF(), upright);
        // A phone stores a portrait clip sideways and marks it as turned. The next clip in the same
        // slot can store the same size without the mark, and the reverse can happen too.
        deliver({160, 90}, QtVideo::Rotation::None);
        QTRY_COMPARE(bars->property("picture").toRectF(), wide);
        deliver({160, 90}, QtVideo::Rotation::Clockwise90);
        QTRY_COMPARE(bars->property("picture").toRectF(), upright);
        deliver({160, 90}, QtVideo::Rotation::None);
        QTRY_COMPARE(bars->property("picture").toRectF(), wide);
        deliver({90, 160}, QtVideo::Rotation::Clockwise270);
        QTRY_COMPARE(bars->property("picture").toRectF(), wide);
        m_fakePlayer->setScaling(tall, MediaAsset::Scaling::Fill);
        QVERIFY(!bars->isVisible());
    }

    // The stage's next slide draws a background that isn't live the way the audience will see it (#420).
    void theNextSlideOnStageFollowsTheFilesScaling()
    {
        saveImageTemplate();
        auto *songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        MediaAsset portrait;
        portrait.contentHash = QString(64, 'c');
        portrait.file = mediaFileFor(portrait.contentHash, "png");
        portrait.originalName = "Baptism.png";
        QVERIFY(MediaStore(*songs->library()).save(portrait).ok);
        const QString id = portrait.id.toString(QUuid::WithoutBraces);
        m_media[portrait.id] = {MediaAsset::Kind::Image, "/synthetic/baptism.png"};
        QVERIFY(media->setScaling(id, "fit"));

        Song song = sample();
        song.id = QUuid::createUuid();
        ServiceItem songItem{QUuid::createUuid(), ServiceItem::Kind::Song, song.title, song.id, {}, {}, {}, {}, {}, {}, {}};
        ServiceItem welcome{QUuid::createUuid(), ServiceItem::Kind::Text, "Welcome", {}, {}, {}, "Good morning", {}, {}, {}, {}};
        welcome.overrides["background"] = id;
        m_live->setService(QUuid::createUuid(), {liveItem(songItem, song, templateSet({}), {}),
                                                 liveItem(welcome, std::nullopt, templateSet({}), {})});
        QQuickWindow *stage = output("stage");
        QVERIFY(m_live->goToItem(0, 3));
        QTRY_COMPARE(slideText(stage, "stageImage_next"), QStringLiteral("Good morning"));
        QCOMPARE(m_live->nextBackgroundId(), id);
        QQuickItem *still = findIn(stage, "stageImage_next", "slideStill");
        QVERIFY(still);
        QCOMPARE(still->property("fillMode").toInt(), 1);   // Image.PreserveAspectFit
        QVERIFY(media->setScaling(id, "default"));
        QCOMPARE(still->property("fillMode").toInt(), 2);   // Image.PreserveAspectCrop
    }

    // #261: Still scaling is set in Settings, on the General page.
    void stillScalingIsSetInGeneralSettings()
    {
        const auto restore = qScopeGuard([this] { player()->setFillMode("fill"); });
        std::unique_ptr<QObject> pane = create("GeneralPane");
        QQuickItem *combo = findItem(qobject_cast<QQuickItem *>(pane.get()), QLatin1String("backgroundFillMode"));
        QVERIFY(combo);
        QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Fill"));
        int fit = -1;
        QVERIFY(QMetaObject::invokeMethod(combo, "indexOfValue", Q_RETURN_ARG(int, fit), Q_ARG(QVariant, "fit")));
        combo->setProperty("currentIndex", fit);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, fit)));
        QCOMPARE(player()->fillMode(), QStringLiteral("fit"));
        // Set elsewhere, the choice follows.
        player()->setFillMode("fill");
        QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Fill"));
    }

    // #24 acceptance: a command reaches the output's next frame in under 50 ms. The first
    // command after the probe connects is a warm-up and isn't checked: on a loaded CI runner
    // its cold frame took 79 ms (#173). A scripture slide goes live as fast as a lyric (#205).
    void commandsReachTheOutputQuickly_data()
    {
        QTest::addColumn<bool>("scripture");
        QTest::newRow("lyrics") << false;
        QTest::newRow("scripture") << true;
    }

    void commandsReachTheOutputQuickly()
    {
        QFETCH(bool, scripture);
        QQuickWindow *w = output("audience");
        if (scripture)
            m_live->show(scriptureReading(), 0);
        else
            m_live->show(libraryItem(sample()), 1);
        QTest::qWait(200);
        LatencyProbe probe(w, "audience");
        QSignalSpy measured(&probe, &LatencyProbe::measured);
        QList<double> times;
        for (int i = 0; i < 6; ++i) {
            probe.arm("next_slide");
            i % 2 ? m_live->previous() : m_live->next();
            QVERIFY(measured.wait(int(timingBudget(1000))));
            times << measured.takeFirst().at(2).toDouble();
            QTest::qWait(50);
        }
        qInfo() << "command -> frame, ms (first is the warm-up):" << times;
        const double best = bestAfterWarmUp(times);
        QVERIFY2(best < timingBudget(50), qPrintable(QString::number(best)));
    }

    // #226 review: Next past an item kept as it was on screen (#176; after a crash, every
    // recovered item) lets it go, which renders the whole service again. That mustn't hold
    // up the frame with the next item: a service of songs, the first one kept.
    void nextPastAKeptItemReachesTheOutputQuickly()
    {
        openLibrary();
        auto *songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        Service running;
        running.title = "Sunday";
        for (int i = 0; i < 20; ++i) {
            ServiceItem item;
            item.id = QUuid::createUuid();
            if (i % 2 == 0) {
                Song song = sample();
                song.title = QStringLiteral("Song %1").arg(i);
                for (int g = 0; g < 8; ++g)   // a long hymn: eleven groups in all
                    song.groups << Group{QUuid::createUuid(), QStringLiteral("Verse %1").arg(g + 2), {}, {"Joy to the world", "The Lord is come"}};
                QVERIFY(songs->saveSong(song).ok);
                item.kind = ServiceItem::Kind::Song;
                item.ref = song.id;
                item.title = song.title;
            } else {
                item.kind = ServiceItem::Kind::Text;
                item.title = "Welcome";
                item.body = "Good morning";
            }
            running.items << item;
        }
        QVERIFY(ServiceStore(*songs->library()).save(running).ok);
        const QString runningId = running.id.toString(QUuid::WithoutBraces);
        QVERIFY(services->createService("Next week"));
        const QString other = services->openId();

        QQuickWindow *w = output("audience");
        LatencyProbe probe(w, "audience");
        QSignalSpy measured(&probe, &LatencyProbe::measured);
        QList<double> times;
        for (int i = 0; i < 6; ++i) {
            QVERIFY(services->openService(runningId));
            QVERIFY(services->goLive(0, -1));
            QVERIFY(services->openService(other));
            QVERIFY(services->openService(runningId));   // keeps the live song as on screen
            QTest::qWait(50);
            probe.arm("next_item");
            QVERIFY(m_live->next());
            QVERIFY(measured.wait(int(timingBudget(1000))));
            times << measured.takeFirst().at(2).toDouble();
        }
        qInfo() << "Next past a kept item -> frame, ms (first is the warm-up):" << times;
        const double best = bestAfterWarmUp(times);
        QVERIFY2(best < timingBudget(50), qPrintable(QString::number(best)));
    }

    // #96, plan 5.5: a fade drops no frames. The P1 benchmarks' check: a frame interval over
    // 1.5 refresh periods is late. Needs a real display, so it runs only when asked:
    //   VISUALIS_FRAME_BENCH=1 QT_QPA_PLATFORM=cocoa tst_outputs fadesDropNoFrames
    // with VISUALIS_BENCH_VIDEO=<clip> to fade over a playing background, and
    // VISUALIS_BENCH_STAGE_IMAGES=1 to also run a stage that draws the slide images and the audience
    // mirror (#392). Results are in docs/benchmarks/2026-11-24-fade-frame-timing.md.
    void fadesDropNoFrames()
    {
        if (qEnvironmentVariableIsEmpty("VISUALIS_FRAME_BENCH") || QGuiApplication::platformName() == "offscreen")
            QSKIP("a benchmark; run with VISUALIS_FRAME_BENCH=1 and QT_QPA_PLATFORM=cocoa");
        if (!qEnvironmentVariableIsEmpty("VISUALIS_BENCH_STAGE_IMAGES")) {
            saveImageTemplate();
            output("stage")->setGeometry(960, 540, 960, 540);   // beside the audience, not over it
        }
        QQuickWindow *w = output("audience");
        // The background fades below need a background that fades.
        const Transition backgroundFade{TransitionKind::Fade, 600};
        if (const QString clip = qEnvironmentVariable("VISUALIS_BENCH_VIDEO"); !clip.isEmpty()) {
            QVERIFY(m_live->setBackground(BackgroundRef::media(addMedia(MediaAsset::Kind::Video, clip)), backgroundFade));
            QTRY_COMPARE_WITH_TIMEOUT(player()->status(), QStringLiteral("Playing"), 10000);
        } else {
            QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::darkBlue)), backgroundFade));
        }
        const double periodMs = 1000.0 / w->screen()->refreshRate();

        QElapsedTimer clock;
        clock.start();
        std::mutex lock;
        QList<qint64> swaps;   // ns on `clock`, from the render thread
        connect(w, &QQuickWindow::frameSwapped, w, [&] {
            const std::lock_guard<std::mutex> guard(lock);
            swaps << clock.nsecsElapsed();
        }, Qt::DirectConnection);

        struct Fade { qint64 from, to; };
        auto run = [&](int ms, int times, const std::function<void(int)> &step) {
            QList<Fade> fades;
            for (int i = 0; i < times; ++i) {
                const qint64 from = clock.nsecsElapsed();
                step(i);
                fades << Fade{from, from + qint64(ms) * 1'000'000};
                spin(ms + 250);
            }
            return fades;
        };
        auto report = [&](const char *what, const QList<Fade> &fades) {
            const std::lock_guard<std::mutex> guard(lock);
            int frames = 0, late = 0, fewest = INT_MAX;
            double longest = 0;
            for (const Fade &f : fades) {
                int inFade = 0;
                for (qsizetype i = 1; i < swaps.size(); ++i) {
                    if (swaps[i - 1] < f.from || swaps[i] > f.to)
                        continue;   // the first frame of a fade includes the command's latency
                    const double ms = (swaps[i] - swaps[i - 1]) / 1e6;
                    ++inFade;
                    late += ms > 1.5 * periodMs;
                    longest = std::max(longest, ms);
                }
                frames += inFade;
                fewest = std::min(fewest, inFade);
            }
            qInfo("%s: %lld fades, %d frame intervals (fewest in one fade %d), %d late, longest %.2f ms, refresh %.2f Hz",
                  what, qlonglong(fades.size()), frames, fewest, late, longest, 1000 / periodMs);
            return late;
        };

        m_live->show(throughTemplate(sample(), [](Template &t) { t.transitions.content = {TransitionKind::Fade, 500}; }), 1);
        spin(1000);
        const int textLate = report("text fade 500 ms", run(500, 20, [&](int i) { i % 2 ? m_live->previous() : m_live->next(); }));
        const int backgroundLate = report("background fade 600 ms", run(600, 10, [&](int i) {
            i % 2 ? m_live->showBackground() : m_live->clearBackground();
        }));
        QCOMPARE(textLate, 0);
        QCOMPARE(backgroundLate, 0);
    }

    // The livestream (#386) draws the live slide's text over its key color. It doesn't draw the
    // slide's background, which would cover the key color.
    void theLivestreamDrawsTheTextOverItsKeyColor()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *w = output("livestream");
        QVERIFY(m_live->setBackground(BackgroundRef::media(addStill(Qt::red)), {}));
        m_live->show(plainLyrics(), 1);
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Joy to the world\nThe Lord is come"));
        QTRY_VERIFY(!isAll(w->grabWindow(), Qt::green));   // the text is drawn
        QVERIFY(isMostly(w->grabWindow(), Qt::green));
        QVERIFY(!findItem(w, "background"));
        snapshot(w, "livestream-keyed");

        livestreamLook()->setKeyed(false);
        QVERIFY(isMostly(w->grabWindow(), Qt::black));
    }

    void theLivestreamCanLeaveOutTheText()
    {
        livestreamLook()->setKeyed(true);
        livestreamLook()->setShowsLyrics(false);
        QQuickWindow *w = output("livestream");
        m_live->show(plainLyrics(), 1);
        QTRY_VERIFY(isAll(w->grabWindow(), Qt::green));
        QTest::qWait(100);   // to show the text doesn't arrive late
        QVERIFY(isAll(w->grabWindow(), Qt::green));
    }

    // Go to black and go to logo take the text off the stream and leave the key color, so a keyed
    // stream shows only the camera. The next slide brings the text back.
    void goToBlackTakesTheTextOffTheLivestream()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *w = output("livestream");
        m_live->show(plainLyrics(), 1);
        QTRY_VERIFY(!isAll(w->grabWindow(), Qt::green));
        QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(isAll(w->grabWindow(), Qt::green));
        m_live->next();
        QTRY_VERIFY(!isAll(w->grabWindow(), Qt::green));
    }

    // Turning the livestream off (#422) cuts to its background color, because black over a keyed stream
    // would hide the camera.
    void turningTheLivestreamOffShowsItsBackgroundColor()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *w = output("livestream");
        m_live->show(plainLyrics(), 1);
        QTRY_VERIFY(!isAll(w->grabWindow(), Qt::green));
        outputs()->setTurnedOff("livestream", true);
        QVERIFY(isAll(w->grabWindow(), Qt::green));
        outputs()->setTurnedOff("livestream", false);
        QVERIFY(!isAll(w->grabWindow(), Qt::green));
    }

    // A presentation slide is a full-frame picture (#345). On the livestream it would cover the key color.
    void theLivestreamLeavesOutAPresentationSlidesImage()
    {
        livestreamLook()->setKeyed(true);
        QQuickWindow *audience = output("audience");
        QQuickWindow *w = output("livestream");
        LiveItem item = libraryItem(oneSlide(""));
        item.slides[0].content->image = m_media.value(addStill(Qt::red)).second;
        m_live->show(item, 0);
        QTRY_VERIFY_WITH_TIMEOUT(isMostly(audience->grabWindow(), Qt::red), 5000);
        QVERIFY(isAll(w->grabWindow(), Qt::green));
    }

    // Plan 5.2: an output owns no state, so a reopened window shows what's live.
    void aNewOutputWindowShowsWhatIsLive()
    {
        m_live->show(libraryItem(sample()), 2);
        QQuickWindow *w = output("audience");
        QTRY_COMPARE(shownLyrics(w), QStringLiteral("Let earth receive her King"));
    }

    // #385: a lower third shows above the content layer on both the audience and livestream outputs,
    // clears independently via clear_lower_third, and hides under black/logo cover.
    void aLowerThirdShowsOnAudienceAndLivestreamAndClearsAlone()
    {
        livestreamLook()->setKeyed(true);
        livestreamLook()->setShowsLyrics(true);
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");

        m_live->show(plainLyrics(), 1);
        const QString lyric = QStringLiteral("Joy to the world\nThe Lord is come");
        QTRY_COMPARE(shownLyrics(audience), lyric);
        QTRY_COMPARE(shownLyrics(livestream), lyric);

        ServiceItem ltItem;
        ltItem.id = QUuid::createUuid();
        ltItem.kind = ServiceItem::Kind::Text;
        ltItem.title = QStringLiteral("Speaker");
        ltItem.body = QStringLiteral("Pastor Jane Doe");
        ltItem.overrides = QJsonObject{{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)}};
        m_live->show(liveItem(ltItem, std::nullopt, templateSet({}), {}), 0);

        auto *audLt = findItem(audience, "audienceLowerThird");
        auto *streamLt = findItem(livestream, "livestreamLowerThird");
        QVERIFY(audLt && streamLt);
        QTRY_COMPARE(audLt->property("text").toString(), QStringLiteral("Pastor Jane Doe"));
        QTRY_COMPARE(streamLt->property("text").toString(), QStringLiteral("Pastor Jane Doe"));
        // Lyrics stay up underneath on both outputs.
        QCOMPARE(shownLyrics(audience), lyric);
        QCOMPARE(shownLyrics(livestream), lyric);

        // Clearing only the lower third leaves the lyrics intact.
        m_live->clearLowerThird();
        QTRY_COMPARE(audLt->property("text").toString(), QString());
        QTRY_COMPARE(streamLt->property("text").toString(), QString());
        QCOMPARE(shownLyrics(audience), lyric);
        QCOMPARE(shownLyrics(livestream), lyric);

        // Go to black hides the lower third on the livestream too (and covers it on audience).
        m_live->show(liveItem(ltItem, std::nullopt, templateSet({}), {}), 0);
        QTRY_COMPARE(streamLt->property("text").toString(), QStringLiteral("Pastor Jane Doe"));
        QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(!streamLt->isVisible());
        QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(streamLt->isVisible());
    }

    // #387 acceptance: a lower third routed to "both" appears on main and livestream at the same
    // moment; one routed to "livestream" never appears on main; one routed to "main" never appears
    // on livestream; and an item override overrides the template's route.
    void lowerThirdRoutingShowsOnChosenOutputsOnly()
    {
        livestreamLook()->setKeyed(true);
        livestreamLook()->setShowsLyrics(false);
        QQuickWindow *audience = output("audience");
        QQuickWindow *livestream = output("livestream");

        Template lt = builtInLowerThirdTemplate();
        lt.id = QUuid::createUuid();
        lt.name = QStringLiteral("Lower Bar");
        lt.regions[0].style.shadow.enabled = false;
        lt.transitions.content = {TransitionKind::Fade, 200};   // ensure route filtering never flashes mid-fade

        auto makeLt = [&](const QString &body, LowerThirdRoute tmplRoute,
                          std::optional<LowerThirdRoute> itemOverride = std::nullopt) {
            Template t = lt;
            t.lowerThirdRoute = tmplRoute;
            ServiceItem item;
            item.id = QUuid::createUuid();
            item.kind = ServiceItem::Kind::Text;
            item.title = body;
            item.body = body;
            overrides::setTemplate(item.overrides, t.id);
            if (itemOverride)
                overrides::setLowerThirdRoute(item.overrides, *itemOverride);
            return liveItem(item, std::nullopt, templateSet({t}), {});
        };

        auto *audLt = findItem(audience, "audienceLowerThird");
        auto *streamLt = findItem(livestream, "livestreamLowerThird");
        QVERIFY(audLt && streamLt);

        // 1. "livestream" never appears on the main screen.
        m_live->show(makeLt("Subscribe Online", LowerThirdRoute::Livestream), 0);
        QTRY_COMPARE(streamLt->property("text").toString(), QStringLiteral("Subscribe Online"));
        QCOMPARE(audLt->property("text").toString(), QString());
        QTRY_VERIFY(!isAll(livestream->grabWindow(), Qt::green));
        QVERIFY(isAll(audience->grabWindow(), Qt::black));

        // 2. "both" appears on main and livestream at the same moment.
        m_live->show(makeLt("Pastor Jane Doe", LowerThirdRoute::Both), 0);
        QTRY_COMPARE(audLt->property("text").toString(), QStringLiteral("Pastor Jane Doe"));
        QTRY_COMPARE(streamLt->property("text").toString(), QStringLiteral("Pastor Jane Doe"));
        QTRY_VERIFY(!isAll(audience->grabWindow(), Qt::black));
        QTRY_VERIFY(!isAll(livestream->grabWindow(), Qt::green));

        // 3. Switching directly from "both" to a "livestream" item (via item override on a "both"
        // template) clears the main screen and never shows the livestream-only text on main.
        m_live->show(makeLt("Online Giving", LowerThirdRoute::Both, LowerThirdRoute::Livestream), 0);
        QCOMPARE(audLt->property("text").toString(), QString());
        QTRY_COMPARE(streamLt->property("text").toString(), QStringLiteral("Online Giving"));
        QTRY_VERIFY(isAll(audience->grabWindow(), Qt::black));

        // 4. "main" appears on the main screen and never appears on the livestream.
        m_live->show(makeLt("Move White Honda", LowerThirdRoute::Main), 0);
        QTRY_COMPARE(audLt->property("text").toString(), QStringLiteral("Move White Honda"));
        QCOMPARE(streamLt->property("text").toString(), QString());
        QTRY_VERIFY(!isAll(audience->grabWindow(), Qt::black));
        QTRY_VERIFY(isAll(livestream->grabWindow(), Qt::green));

        // 5. Clearing a "both" cut lower third and then taking a "livestream" fading lower third
        // live must never flash the previously cleared lower third back onto the main screen.
        Template cutLt = lt;
        cutLt.transitions.content = {TransitionKind::Cut, 0};
        ServiceItem cutItem;
        cutItem.id = QUuid::createUuid();
        cutItem.kind = ServiceItem::Kind::Text;
        cutItem.title = QStringLiteral("Cut Both");
        cutItem.body = QStringLiteral("Cut Both");
        overrides::setTemplate(cutItem.overrides, cutLt.id);
        m_live->show(liveItem(cutItem, std::nullopt, templateSet({cutLt}), {}), 0);
        QTRY_COMPARE(audLt->property("text").toString(), QStringLiteral("Cut Both"));
        m_live->clearLowerThird();
        QTRY_COMPARE(audLt->property("text").toString(), QString());
        QTRY_VERIFY(isAll(audience->grabWindow(), Qt::black));

        auto *audChange = findItem(audience, "audienceLowerThird")
            ? findItem(audience, "audienceLowerThird")->findChild<QObject *>("lowerThirdChange")
            : nullptr;
        QVERIFY(audChange);
        m_live->show(makeLt("Stream Fade Only", LowerThirdRoute::Livestream), 0);
        QVERIFY(!audChange->property("running").toBool());
        QCOMPARE(audLt->property("text").toString(), QString());
        QVERIFY(isAll(audience->grabWindow(), Qt::black));
        QTRY_COMPARE(streamLt->property("text").toString(), QStringLiteral("Stream Fade Only"));

        // 6. Opening a new audience window while a livestream-only pushing lower third is already
        // live must show black immediately with no transition running.
        Template pushLt = lt;
        pushLt.lowerThirdRoute = LowerThirdRoute::Livestream;
        pushLt.transitions.content = {TransitionKind::Push, 200};
        ServiceItem pushItem;
        pushItem.id = QUuid::createUuid();
        pushItem.kind = ServiceItem::Kind::Text;
        pushItem.title = QStringLiteral("Push Stream");
        pushItem.body = QStringLiteral("Push Stream");
        overrides::setTemplate(pushItem.overrides, pushLt.id);
        m_live->show(liveItem(pushItem, std::nullopt, templateSet({pushLt}), {}), 0);

        QQuickWindow *reopenedAudience = output("audience");
        auto *reopenedLt = findItem(reopenedAudience, "audienceLowerThird");
        QVERIFY(reopenedLt);
        auto *reopenedChange = reopenedLt->findChild<QObject *>("lowerThirdChange");
        QVERIFY(reopenedChange);
        QVERIFY(!reopenedChange->property("running").toBool());
        QCOMPARE(reopenedLt->property("text").toString(), QString());
        QVERIFY(isAll(reopenedAudience->grabWindow(), Qt::black));
    }

private:
    OutputController *outputs() const
    {
        return m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    }

    TestPattern *testPattern() const
    {
        return m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
    }

    PerformanceStats *performanceStats() const
    {
        return m_engine->singletonInstance<PerformanceStats *>("Visualis.Ui", "PerformanceStats");
    }

    LivestreamLook *livestreamLook() const
    {
        return m_engine->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook");
    }

    // A song with no text shadow, so its lyrics draw as plain Text. MultiEffect draws nothing offscreen.
    static LiveItem plainLyrics()
    {
        return throughTemplate(sample(), [](Template &t) { t.regions[0].style.shadow.enabled = false; });
    }

    BackgroundPlayer *player() const
    {
        return m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
    }

    QUuid addMedia(MediaAsset::Kind kind, const QString &path)
    {
        const QUuid id = QUuid::createUuid();
        m_media[id] = {kind, path};
        return id;
    }

    // A still of one color, as a file the media check points at.
    QUuid addStill(const QColor &color, const QSize &size = {320, 180})
    {
        QImage image(size, QImage::Format_RGB32);
        image.fill(color);
        const QString path = m_files.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".png");
        if (!image.save(path))
            qFatal("can't write a test still");
        return addMedia(MediaAsset::Kind::Image, path);
    }

    // Each channel within 40 of the color's.
    static bool matches(const QColor &c, const QColor &color)
    {
        return qAbs(c.red() - color.red()) < 40 && qAbs(c.green() - color.green()) < 40
               && qAbs(c.blue() - color.blue()) < 40;
    }

    // Every pixel, so a thin glyph stroke over the color fails it.
    static bool isAll(const QImage &image, const QColor &color)
    {
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (!matches(image.pixelColor(x, y), color))
                    return false;
            }
        }
        return !image.isNull();
    }

    static bool isMostly(const QImage &image, const QColor &color)
    {
        int matching = 0, total = 0;
        for (int y = 0; y < image.height(); y += 16) {
            for (int x = 0; x < image.width(); x += 16, ++total) {
                matching += matches(image.pixelColor(x, y), color);
            }
        }
        return total > 0 && matching > total * 9 / 10;
    }

    StageLayout *stageLayout() const
    {
        return m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
    }

    void openLibrary()
    {
        auto *songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        if (!songs->openLibrary(m_files.path() + "/library"))
            qFatal("library didn't open");
    }

    // Saved to a library opened for the test and chosen for the stage. It puts three boxes side by
    // side, each centered in its box: the current slide image named "now", the next slide image
    // named "next", and the audience mirror named "mirror".
    void saveImageTemplate(double fillPadding = 0)
    {
        openLibrary();
        Template t;
        t.name = "Pictures";
        t.kind = TemplateKind::Stage;
        const QList<std::pair<QString, RegionSource>> boxes = {{"now", RegionSource::CurrentSlideImage},
                                                               {"next", RegionSource::NextSlideImage},
                                                               {"mirror", RegionSource::AudienceOutput}};
        for (qsizetype i = 0; i < boxes.size(); ++i) {
            RegionStyle style;
            style.frame = QRectF(0.05 + 0.31 * i, 0.05, 0.28, 0.4);
            style.fill.enabled = fillPadding > 0;
            style.fill.padding = fillPadding;
            TextRegion r{boxes[i].first, boxes[i].first, style, {}};
            r.source = boxes[i].second;
            t.regions << r;
        }
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        if (!templates->save(t).ok)
            qFatal("stage template didn't save");
        stageLayout()->choose(t.id.toString(QUuid::WithoutBraces));
    }

    // The item named `name` inside the item named `in`, or null when either is missing.
    static QQuickItem *findIn(QQuickWindow *w, const char *in, const char *name)
    {
        QQuickItem *outer = findItem(w, in);
        return outer ? findItem(outer, QLatin1String(name)) : nullptr;
    }

    // The text that a stage picture box's slide shows, or "<missing>" when the box draws no slide.
    static QString slideText(QQuickWindow *w, const char *box)
    {
        QQuickItem *lyrics = findIn(w, box, "audienceLyrics");
        return lyrics ? lyrics->property("text").toString() : QStringLiteral("<missing>");
    }

    // Saved to a library opened for the test: the next slide large in the lower right, and a
    // region with a source from a later version.
    Template saveStageTemplate()
    {
        openLibrary();
        Template t;
        t.name = "Band";
        t.kind = TemplateKind::Stage;
        RegionStyle big;
        big.frame = QRectF(0.5, 0.5, 0.4, 0.4);
        big.maxSize = 0.05;
        big.minSize = 0.02;
        TextRegion next{"big", "Next", big, {}};
        next.source = RegionSource::NextSlide;
        TextRegion later{"later", "Countdown", RegionStyle{}, {{"source", "countdown"}}};
        later.source = RegionSource::Unknown;
        t.regions << next << later;
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const TemplateStore::Result r = templates->save(t);
        if (!r.ok)
            qFatal("%s", qPrintable(r.error));
        return t;
    }

    // By the item tree: a Repeater's delegates aren't QObject children of the window.
    static QQuickItem *findItem(QQuickWindow *w, const char *name) { return findItem(w->contentItem(), QLatin1String(name)); }
    static QQuickItem *findItem(QQuickItem *item, QLatin1String name)
    {
        if (item->objectName() == name)
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (QQuickItem *found = findItem(child, name))
                return found;
        }
        return nullptr;
    }

    // A new instance of the Visualis.Ui type `type`.
    std::unique_ptr<QObject> create(const char *type)
    {
        QQmlComponent component(m_engine.get(), "Visualis.Ui", type);
        std::unique_ptr<QObject> obj(component.create());
        if (!obj)
            qFatal("%s", qPrintable(component.errorString()));
        return obj;
    }

    static QRectF sceneRect(QQuickWindow *w, const char *name)
    {
        auto *i = findItem(w, name);
        return i ? i->mapRectToScene(QRectF(0, 0, i->width(), i->height())) : QRectF();
    }

    // Whether any item under `root`, shown or not, has `part` in its text.
    static bool anyTextContains(QQuickItem *root, const QString &part)
    {
        if (root->property("text").toString().contains(part))
            return true;
        const QList<QQuickItem *> children = root->childItems();
        return std::any_of(children.cbegin(), children.cend(),
                           [&part](QQuickItem *child) { return anyTextContains(child, part); });
    }

    QQuickWindow *output(const QString &role)
    {
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputWindow");
        std::unique_ptr<QObject> obj(component.createWithInitialProperties({{"role", role}}));
        auto *w = qobject_cast<QQuickWindow *>(obj.get());
        if (!w)
            qFatal("%s", qPrintable(component.errorString()));
        w->setGeometry(0, 0, 1920, 1080);
        w->show();
        if (!QTest::qWaitForWindowExposed(w))
            qFatal("output window not exposed");
        m_windows.push_back(std::move(obj));
        return w;
    }

    // The lyric Text that's fading in or shown (the other one is fading out).
    static QObject *lyricsLayer(QQuickWindow *w)
    {
        auto *layer = w->findChild<QObject *>("audienceLyrics");
        return layer ? layer : w->findChild<QObject *>("livestreamLyrics");
    }

    static QQuickItem *visibleLyrics(QQuickWindow *w)
    {
        auto *layer = lyricsLayer(w);
        if (!layer)
            return nullptr;
        return w->findChild<QQuickItem *>(layer->property("showingA").toBool() ? "lyricsA" : "lyricsB");
    }

    // Runs the event loop for `ms`. QTest::qWait sleeps between batches of events, which
    // starves animations on the GUI thread and reads as dropped frames.
    static void spin(int ms)
    {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }

    static QObject *change(QQuickWindow *w) { return w->findChild<QObject *>("lyricsChange"); }

    // The layer that holds a slide's regions, which a push moves.
    static QQuickItem *visibleLayer(QQuickWindow *w)
    {
        return w->findChild<QQuickItem *>(visibleLyrics(w)->objectName() + QStringLiteral("Layer"));
    }
    static QQuickItem *hiddenLayer(QQuickWindow *w)
    {
        return w->findChild<QQuickItem *>(hiddenLyrics(w)->objectName() + QStringLiteral("Layer"));
    }

    static QQuickItem *hiddenLyrics(QQuickWindow *w)
    {
        auto *layer = lyricsLayer(w);
        return w->findChild<QQuickItem *>(layer->property("showingA").toBool() ? "lyricsB" : "lyricsA");
    }

    static QString shownLyrics(QQuickWindow *w)
    {
        QQuickItem *t = visibleLyrics(w);
        return t ? t->property("text").toString() : QString();
    }

    static QString text(QQuickWindow *w, const char *name)
    {
        auto *o = findItem(w, name);
        return o ? o->property("text").toString() : QStringLiteral("<missing %1>").arg(name);
    }

    static void bothOutputs()
    {
        QTest::addColumn<QString>("window");
        QTest::newRow("audience") << QStringLiteral("audience");
        QTest::newRow("stage") << QStringLiteral("stage");
    }
    // Returns a style with white text and no shadow, because the offscreen tests' renderer can't draw shadows.
    static RegionStyle plainBox()
    {
        RegionStyle s = builtInLyricsTemplate().regions[0].style;
        s.shadow.enabled = false;
        s.outline.width = 0;
        s.color = QStringLiteral("#ffffff");
        return s;
    }
    // Returns that style with a half-clear orange fill behind each line, in a box from (480, 324) to
    // (1440, 756). The fill's padding is 11 pixels.
    static RegionStyle lineFill()
    {
        RegionStyle s = plainBox();
        s.frame = QRectF(0.25, 0.3, 0.5, 0.4);
        s.maxSize = s.minSize = 0.08;
        s.lineHeight = 1.0;
        s.fill = {true, QStringLiteral("#ff8800"), 0.5, 0.0, 0.01, true};
        return s;
    }
    // Returns the bounds of each run of rows in which something is drawn over the black output, with a new
    // run where the width changes.
    static QList<QRect> barsIn(QQuickWindow *w)
    {
        const QImage shot = w->grabWindow().convertToFormat(QImage::Format_RGB32);
        QList<QRect> bars;
        for (int y = 0; y < shot.height(); ++y) {
            const auto *pixel = reinterpret_cast<const QRgb *>(shot.constScanLine(y));
            int left = 0, right = shot.width() - 1;
            while (left <= right && qRed(pixel[left]) < 40)
                ++left;
            while (right > left && qRed(pixel[right]) < 40)
                --right;
            if (left > right)
                continue;
            const QRect row(QPoint(left, y), QPoint(right, y));
            if (!bars.isEmpty() && bars.last().bottom() == y - 1 && bars.last().left() == left && bars.last().right() == right)
                bars.last() |= row;
            else
                bars << row;
        }
        return bars;
    }
    // Shows `words` in one box of `style`, on the audience output or on the stage. Returns its window.
    QQuickWindow *showBox(const QString &window, const RegionStyle &style, const QString &words)
    {
        if (!m_boxWindow) {
            openLibrary();
            m_boxWindow = output(window);
        }
        if (window == "stage") {
            m_boxStage.name = "One box";
            m_boxStage.kind = TemplateKind::Stage;
            m_boxStage.regions = {TextRegion{"current", "Current", style, {}}};
            auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
            if (!templates->save(m_boxStage).ok)
                return nullptr;
            stageLayout()->choose(m_boxStage.id.toString(QUuid::WithoutBraces));
        }
        m_live->show(throughTemplate(oneSlide(words), [&](Template &t) { t.regions[0].style = style; }), 0);
        return m_boxWindow;
    }

    // The color drawn just inside `item`'s left edge, halfway down.
    static QColor edgeColor(QQuickWindow *w, QQuickItem *item)
    {
        const QImage shot = w->grabWindow();
        const QRectF r = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
        return shot.pixelColor((QPointF(r.left() + 2, r.center().y()) * shot.devicePixelRatio()).toPoint());
    }
    static bool edgeIsOrange(QQuickWindow *w, QQuickItem *item)
    {
        const QColor c = edgeColor(w, item);
        return c.red() > 100 && c.red() > 2 * c.blue();
    }

    static void snapshot(QQuickWindow *w, const QString &name)
    {
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        if (dir.isEmpty())
            return;
        QTest::qWait(LyricsFadeWaitMs);
        w->grabWindow().save(dir + "/" + name + ".png");
    }

    static constexpr int LyricsFadeWaitMs = 700;
    // Long enough that a stalled CI runner can't overshoot a fade the test checks midway (#108).
    static constexpr int kLongFadeMs = 2000;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    Template m_boxStage;   // showBox's stage template and window
    QQuickWindow *m_boxWindow = nullptr;
    LiveState *m_live = nullptr;
    std::unique_ptr<BackgroundPlayer> m_fakePlayer;   // in place of the engine's own, when a test sets it
    std::vector<std::unique_ptr<QObject>> m_windows;
    QTemporaryDir m_files;
    QHash<QUuid, std::pair<MediaAsset::Kind, QString>> m_media;
    QHash<QUuid, MediaAsset::Scaling> m_scaling;   // the files with their own scaling (#420)
};

QTEST_MAIN(OutputsTest)
#include "tst_outputs.moc"
