// SlideEditorShell (#181): the slide editor works for any SlideSession, not just songs. A fake
// non-song session with three regions (a scripture-style main + reference + attribution) drives
// the shell's Objects panel, canvas selection, and Box/Text inspector.
#include "fakeslidesession.h"
#include "live/liveitem.h"
#include "quickitems.h"
#include "template/templatejson.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

void click(QQuickWindow *window, QQuickItem *item)
{
    QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

QStringList tabTexts(QQuickItem *tabs)
{
    QStringList out;
    for (const QVariant &v : tabs->property("model").toList())
        out << v.toMap().value("text").toString();
    return out;
}

} // namespace

class SlideEditorShellTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_session = std::make_unique<FakeSlideSession>();
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import Visualis.Ui
            Window {
                width: 1280; height: 800; visible: true
                required property SlideSession session
                SlideEditorShell {
                    objectName: "shell"
                    anchors.fill: parent
                    session: parent.Window.window.session
                    documentTabTitle: "Passage"
                    documentPanel: Component {
                        Rectangle {
                            objectName: "passagePanel"
                            implicitHeight: 40
                            property int applied: 0
                            function applyPendingFields() { ++applied }
                        }
                    }
                }
            }
        )", QUrl(QStringLiteral("qrc:/tst_slideeditorshell.qml")));
        m_window.reset(qobject_cast<QQuickWindow *>(
            component.createWithInitialProperties({{"session", QVariant::fromValue<QObject *>(m_session.get())}})));
        QVERIFY2(m_window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        m_shell = findItem(m_window->contentItem(), "shell");
        QVERIFY(m_shell);
    }

    void cleanup()
    {
        m_window.reset();
        m_engine.reset();
        m_session.reset();
    }

    // With nothing on the canvas selected, the first inspector tab is the document's own panel.
    void documentTabShowsTheSuppliedPanel()
    {
        QQuickItem *tabs = findItem(m_shell, "inspectorTabs");
        QVERIFY(tabs);
        QCOMPARE(tabTexts(tabs), (QStringList{"Passage", "Slide"}));
        QQuickItem *panel = findItem(m_shell, "passagePanel");
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
    }

    // Every region of the document's template is an object: picking one selects it for the
    // Box/Text inspector, and a Text edit applies to that region.
    void objectsListsEveryRegionAndTextEditsTheChosenOne()
    {
        for (const char *name : {"slideObject_main", "slideObject_reference", "slideObject_attribution"})
            QTRY_VERIFY2(findItem(m_shell, name), name);

        click(m_window.get(), findItem(m_shell, "slideObject_reference"));
        QCOMPARE(m_session->regionId(), QStringLiteral("reference"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QCOMPARE(tabTexts(findItem(m_shell, "inspectorTabs")), (QStringList{"Box", "Text"}));

        QQuickItem *objectText = findItem(m_shell, "textInspectorTab");
        QVERIFY(objectText);
        QQuickItem *bold = findItem(objectText, "formatBoldButton");
        QVERIFY(bold);
        QTRY_VERIFY(bold->isVisible());
        click(m_window.get(), bold);
        QCOMPARE(m_session->editedPaths, QStringList{"weight"});
        QCOMPARE(m_session->lastRegionEdited, QStringLiteral("reference"));
    }

    // With a non-main region chosen, clicking its box on the canvas selects it as the object.
    void canvasSelectsANonMainRegion()
    {
        m_session->selectRegion(QStringLiteral("attribution"));
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(box);
        QTRY_VERIFY(box->isVisible());
        click(m_window.get(), box);
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QCOMPARE(m_session->regionId(), QStringLiteral("attribution"));
        QCOMPARE(tabTexts(findItem(m_shell, "inspectorTabs")), (QStringList{"Box", "Text"}));
    }

    // A region picked in Objects is the one the canvas shows and moves: its box sits at that
    // region's frame, and arrow nudges and drags go to it.
    void canvasMovesTheRegionPickedInObjects()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_attribution"));
        click(m_window.get(), findItem(m_shell, "slideObject_attribution"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());

        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(artboard && box);
        QTRY_COMPARE(qRound(box->x()), qRound(artboard->width() * 0.5));
        QCOMPARE(qRound(box->y()), qRound(artboard->height() * 0.8));

        QTest::keyClick(m_window.get(), Qt::Key_Right);
        QCOMPARE(m_session->framedRegions, QStringList{"attribution"});

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QVERIFY(m_session->framedRegions.size() > 1);
        QCOMPARE(QSet<QString>(m_session->framedRegions.cbegin(), m_session->framedRegions.cend()), QSet<QString>{"attribution"});
    }

    // A save that lands mid-drag (a style edit's deferred save) refreshes the slides with the
    // same slide, region and selection; the drag carries on and commits on release.
    void aSaveLandingMidDragDoesNotCancelIt()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(box && stage);

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTRY_VERIFY(stage->property("dragging").toBool());
        emit m_session->changed();
        emit m_session->selectionChanged();
        QVERIFY(stage->property("dragging").toBool());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QCOMPARE(m_session->framedRegions, QStringList{"main"});   // the commit on release
    }

    // A real switch mid-drag (another region, another slide) still cancels it: nothing is
    // moved on release.
    void switchingRegionOrSlideMidDragCancelsIt_data()
    {
        QTest::addColumn<QString>("switchTo");
        QTest::newRow("region") << "region";
        QTest::newRow("slide") << "slide";
    }

    void switchingRegionOrSlideMidDragCancelsIt()
    {
        QFETCH(QString, switchTo);
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(box && stage);

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTRY_VERIFY(stage->property("dragging").toBool());
        if (switchTo == "region")
            m_session->selectRegion(QStringLiteral("reference"));
        else
            m_session->selectSlide(m_session->previewSlides().value(1).toMap().value("key").toString(), false);
        QVERIFY(!stage->property("dragging").toBool());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QVERIFY(m_session->framedRegions.isEmpty());
    }

    // Each handle drags its own edges; the session hears of it once, on release (#200).
    void eachCanvasHandleDragsItsEdges_data()
    {
        QTest::addColumn<QByteArray>("handle");
        QTest::addColumn<int>("edges");
        QTest::newRow("nw") << QByteArray("handle_nw") << int(Qt::LeftEdge | Qt::TopEdge);
        QTest::newRow("n") << QByteArray("handle_n") << int(Qt::TopEdge);
        QTest::newRow("ne") << QByteArray("handle_ne") << int(Qt::RightEdge | Qt::TopEdge);
        QTest::newRow("e") << QByteArray("handle_e") << int(Qt::RightEdge);
        QTest::newRow("se") << QByteArray("handle_se") << int(Qt::RightEdge | Qt::BottomEdge);
        QTest::newRow("s") << QByteArray("handle_s") << int(Qt::BottomEdge);
        QTest::newRow("sw") << QByteArray("handle_sw") << int(Qt::LeftEdge | Qt::BottomEdge);
        QTest::newRow("w") << QByteArray("handle_w") << int(Qt::LeftEdge);
    }

    void eachCanvasHandleDragsItsEdges()
    {
        QFETCH(QByteArray, handle);
        QFETCH(int, edges);
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(box && stage);
        QQuickItem *grip = findItem(box, handle.constData());
        QVERIFY(grip);
        QTRY_VERIFY(grip->isVisible());

        const QRectF before(box->position(), box->size());
        const QPoint from = grip->mapToScene(QPointF(grip->width() / 2, grip->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 10));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 20));
        QTRY_VERIFY(stage->property("dragging").toBool());
        QVERIFY(QRectF(box->position(), box->size()) != before);   // the preview
        QVERIFY(m_session->framedRegions.isEmpty());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 20));
        QCOMPARE(m_session->draggedEdges, QList<int>{edges});
    }

    // The Box tab's lock makes the size fields and the canvas keep the box's aspect ratio, and the
    // tab's Stroke and Shadow sections edit the box's stroke and shadow (#400).
    void theBoxTabsLockStrokeAndShadowReachTheSession()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QMetaObject::invokeMethod(findItem(m_shell, "inspectorTabs"), "activated", Q_ARG(int, 0));
        QQuickItem *lock = findItem(m_shell, "boxAspectLock");
        QVERIFY(lock);
        QTRY_VERIFY(lock->isVisible());
        click(m_window.get(), lock);
        QTRY_VERIFY(m_shell->property("aspectLocked").toBool());

        QQuickItem *width = findItem(m_shell, "boxStepper_w");
        QVERIFY(width);
        QMetaObject::invokeMethod(width, "valueEdited", Q_ARG(double, 960));   // of 1920
        QCOMPARE(m_session->resizes, (QList<QVariantList>{{int(Qt::Horizontal), 0.5, true}}));

        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *grip = findItem(box, "handle_se");
        QVERIFY(grip);
        const QPoint from = grip->mapToScene(QPointF(grip->width() / 2, grip->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from - QPoint(10, 10));
        QTest::mouseMove(m_window.get(), from - QPoint(20, 30));
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from - QPoint(20, 30));
        QCOMPARE(m_session->draggedKeepingAspect, QList<bool>{true});

        click(m_window.get(), findItem(m_shell, "strokeSectionHeader"));
        QQuickItem *stroke = findItem(m_shell, "strokeEnabledCheck");
        QTRY_VERIFY(stroke && stroke->isVisible());
        click(m_window.get(), stroke);
        click(m_window.get(), findItem(m_shell, "boxShadowSectionHeader"));
        QQuickItem *shadow = findItem(m_shell, "boxShadowEnabledCheck");
        QTRY_VERIFY(shadow && shadow->isVisible());
        click(m_window.get(), shadow);
        QCOMPARE(m_session->editedPaths, (QStringList{"boxStroke.enabled", "boxShadow.enabled"}));
    }

    // The Text tab and the Box tab use the same shadow controls (#400), and each tab edits its own shadow.
    void theTextTabsShadowEditsTheTextShadow()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *text = findItem(m_shell, "textInspectorTab");
        QVERIFY(text);
        QTRY_VERIFY(text->isVisible());
        // The section sits at the bottom of the tab, out of view, so the test uses the header's signals and the box's signals.
        QVERIFY(QMetaObject::invokeMethod(findItem(text, "shadowSectionHeader"), "toggled"));
        QQuickItem *check = findItem(text, "shadowEnabledCheck");
        QTRY_VERIFY(check && check->isVisible());
        QVERIFY(QMetaObject::invokeMethod(check, "clicked"));
        QCOMPARE(m_session->editedPaths, QStringList{"shadow.enabled"});
    }

    // With the lock off, a canvas resize keeps the aspect ratio only while Shift is held.
    void shiftKeepsTheShapeOnAnUnlockedCanvas()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *grip = findItem(findItem(m_shell, "canvasRegionBox"), "handle_se");
        QVERIFY(grip);
        QTRY_VERIFY(grip->isVisible());
        for (const Qt::KeyboardModifiers modifiers : {Qt::KeyboardModifiers{}, Qt::KeyboardModifiers{Qt::ShiftModifier}}) {
            const QPoint from = grip->mapToScene(QPointF(grip->width() / 2, grip->height() / 2)).toPoint();
            QTest::mousePress(m_window.get(), Qt::LeftButton, modifiers, from);
            QTest::mouseEvent(QTest::MouseMove, m_window.get(), Qt::LeftButton, modifiers, from - QPoint(10, 10));
            QTest::mouseEvent(QTest::MouseMove, m_window.get(), Qt::LeftButton, modifiers, from - QPoint(20, 30));
            QTest::mouseRelease(m_window.get(), Qt::LeftButton, modifiers, from - QPoint(20, 30));
        }
        QCOMPARE(m_session->draggedKeepingAspect, (QList<bool>{false, true}));
    }

    // Dragged near the middle, the box snaps to it with the guides showing.
    void aCanvasDragSnapsToTheCentre()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QVERIFY(box && artboard);
        QQuickItem *guideX = findItem(box, "snapGuideX");
        QQuickItem *guideY = findItem(box, "snapGuideY");
        QVERIFY(guideX && guideY);

        // Main is (0.1, 0.1, 0.8, 0.5): centred across, its middle 0.15 above the artboard's.
        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        const QPoint mid = artboard->mapToScene(QPointF(artboard->width() / 2, artboard->height() / 2)).toPoint();
        const QPoint near = mid + QPoint(2, -2);
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + (near - from) / 2);
        QTest::mouseMove(m_window.get(), near);
        QTRY_VERIFY(guideX->isVisible());
        QVERIFY(guideY->isVisible());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, near);
        QVERIFY(!guideX->isVisible());
        QCOMPARE(m_session->draggedFrame, QRectF(0.1, 0.25, 0.8, 0.5));

        // The same drag with Option held doesn't snap to the centre.
        QTest::mousePress(m_window.get(), Qt::LeftButton, Qt::AltModifier, from);
        QTest::mouseEvent(QTest::MouseMove, m_window.get(), Qt::NoButton, Qt::AltModifier, from + (near - from) / 2);
        QTest::mouseEvent(QTest::MouseMove, m_window.get(), Qt::NoButton, Qt::AltModifier, near);
        QTRY_VERIFY(box->property("dragging").toBool());
        QVERIFY(!guideX->isVisible());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, Qt::AltModifier, near);
        QVERIFY(m_session->draggedFrame.x() > 0.1);
    }

    // The Box tab's rotation field and flip buttons edit the box's three properties (#401).
    void theBoxTabsRotationAndFlipsReachTheSession()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QMetaObject::invokeMethod(findItem(m_shell, "inspectorTabs"), "activated", Q_ARG(int, 0));
        QQuickItem *rotation = findItem(m_shell, "boxStepper_rotation");
        QVERIFY(rotation);
        QTRY_VERIFY(rotation->isVisible());
        QMetaObject::invokeMethod(rotation, "valueEdited", Q_ARG(double, 30));
        click(m_window.get(), findItem(m_shell, "boxFlipH"));
        click(m_window.get(), findItem(m_shell, "boxFlipV"));
        QCOMPARE(m_session->editedPaths, (QStringList{"rotation", "flipH", "flipV"}));

        // While the box is turned, X and Y can go past the edge until the box's center is on it.
        QQuickItem *x = findItem(m_shell, "boxStepper_x");
        QVERIFY(x);
        QCOMPARE(x->property("from").toDouble(), 0.0);
        QCOMPARE(x->property("to").toDouble(), 384.0);   // the box is 0.8 of 1920
        m_session->turnRegion(QStringLiteral("main"), 90);
        QTRY_COMPARE(x->property("from").toDouble(), -768.0);
        QCOMPARE(x->property("to").toDouble(), 1152.0);
        QCOMPARE(findItem(m_shell, "boxStepper_w")->property("to").toDouble(), 1920.0);
    }

    // The session gets the canvas's aspect ratio at the start and when the audience display changes (#401).
    void theShellGivesTheSessionTheOutputsShape()
    {
        QCOMPARE(m_session->outputAspect(), 16.0 / 9.0);
        m_shell->setProperty("aspect", 4.0 / 3.0);
        QCOMPARE(m_session->outputAspect(), 4.0 / 3.0);
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QVERIFY(artboard);
        QTRY_VERIFY(qAbs(artboard->width() / artboard->height() - 4.0 / 3.0) < 0.01);
        // The canvas and the strip's tiles are in whole pixels, but they grow text for the exact shape (#402).
        const double exact = 1.51237;   // no size in whole pixels has it
        m_shell->setProperty("aspect", exact);
        const QList<double> aspects = outputAspects(m_shell);
        QVERIFY2(aspects.size() > 1, qPrintable(QString::number(aspects.size())));
        QCOMPARE(aspects, QList<double>(aspects.size(), exact));
    }

    // A press on the canvas hits a turned box where it is drawn, not where its upright frame is (#401).
    // Around the middle, a 0.4 by 0.1 box at 90 degrees covers 0.14 to 0.86 of the height.
    void aTurnedBoxIsPressedWhereItIsDrawn()
    {
        m_session->placeRegion(QStringLiteral("main"), QRectF(0.3, 0.45, 0.4, 0.1));
        m_session->turnRegion(QStringLiteral("main"), 90);
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(artboard && stage && box);
        QTRY_VERIFY(box->isVisible() && artboard->width() > 200);
        const auto drag = [&](QPointF at) {
            const QPoint from = artboard->mapToScene(QPointF(at.x() * artboard->width(), at.y() * artboard->height())).toPoint();
            QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
            QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
            QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
            const bool dragging = stage->property("dragging").toBool();
            QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
            return dragging;
        };
        QVERIFY(!drag({0.35, 0.5}));   // in the frame, beside the drawn box
        QVERIFY(m_session->framedRegions.isEmpty());
        QVERIFY(drag({0.5, 0.25}));    // in the drawn box, above the frame
        QCOMPARE(m_session->framedRegions, QStringList{"main"});

        // The guides belong to the canvas, so they stay upright.
        QQuickItem *guide = findItem(box, "snapGuideX");
        QVERIFY(guide);
        QCOMPARE(guide->mapRectToItem(artboard, QRectF(0, 0, 1, 10)).size(), QSizeF(1, 10));
        // The status bar shows the box's rotation.
        QVERIFY(findItem(m_shell, "canvasGeometryReadout")->property("text").toString().endsWith(QStringLiteral("90°")));
    }

    // A turned box can stick out past the slide's edge. While it's moved, the slide's edge cuts off only
    // what is past it now, not what was past it when the drag began (#401).
    void aMovedTurnedBoxIsCutOffOnlyAtTheSlidesEdge()
    {
        m_session->placeRegion(QStringLiteral("main"), QRectF(0.25, 0.25, 0.5, 0.2));
        m_session->turnRegion(QStringLiteral("main"), 90);
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(artboard && stage && box);
        QTRY_VERIFY(box->isVisible() && artboard->width() > 200);
        // The item that clips the slide's text.
        QQuickItem *slot = findItem(artboard, "lyricsASlot");
        QVERIFY(slot);
        QQuickItem *slide = slot;
        while (slide && !slide->clip())
            slide = slide->parentItem();
        QVERIFY(slide && slide != artboard);
        const char *shown = slide->property("showingA").toBool() ? "lyricsA" : "lyricsB";
        const auto centerOf = [artboard](QQuickItem *item) {
            return item->mapToItem(artboard, QPointF(item->width() / 2, item->height() / 2));
        };
        const QPointF before = centerOf(box);

        const QPoint from = artboard->mapToScene(before).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(0, 15));
        QTest::mouseMove(m_window.get(), from + QPoint(0, 30));
        QTRY_VERIFY(stage->property("dragging").toBool());
        QCOMPARE(slide->mapToItem(artboard, QPointF(0, 0)), QPointF(0, 0));
        QVERIFY(centerOf(box).y() > before.y() + 20);
        const QPointF off = centerOf(findItem(artboard, shown)) - centerOf(box);
        QVERIFY2(off.manhattanLength() < 2, qPrintable(QStringLiteral("%1, %2").arg(off.x()).arg(off.y())));
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(0, 30));
    }

    // While typing in a turned box, a click places the cursor and a drag selects text where the turned
    // text is drawn. The box behind the text turns too (#401).
    void aTurnedBoxsTextIsEditedWhereItIsDrawn()
    {
        m_session->placeRegion(QStringLiteral("main"), QRectF(0.2, 0.4, 0.6, 0.2));
        m_session->turnRegion(QStringLiteral("main"), 90);
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(stage);
        QMetaObject::invokeMethod(stage, "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible() && editor->hasActiveFocus());
        QCOMPARE(findItem(m_shell, "inlineBoxShape")->parentItem()->rotation(), 90.0);

        const auto positionAt = [&](int index) {
            QRectF r;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, index));
            return editor->mapToScene(r.center()).toPoint();
        };
        // The text reads down the canvas.
        QVERIFY(positionAt(6).y() > positionAt(2).y() + 10);
        QVERIFY(qAbs(positionAt(6).x() - positionAt(2).x()) <= 1);
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, positionAt(6));
        QCOMPARE(editor->property("cursorPosition").toInt(), 6);
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, positionAt(2));
        QTest::mouseMove(m_window.get(), positionAt(4));
        QTest::mouseMove(m_window.get(), positionAt(6));
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, positionAt(6));
        QCOMPARE(editor->property("selectionStart").toInt(), 2);
        QCOMPARE(editor->property("selectionEnd").toInt(), 6);
    }

    // A right-click on the canvas is about the top box under it, whichever is selected, and selects nothing (#571).
    void aBoxsMenuIsAboutTheBoxUnderThePointer()
    {
        m_session->resets = {{"box", true}, {"text", true}};
        // The label lies over the lyrics, which are selected.
        m_session->placeRegion(QStringLiteral("label"), QRectF(0.4, 0.3, 0.2, 0.1));
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *label = nullptr;
        QTRY_VERIFY((label = findItem(m_shell, "boxMenuTarget_label")) && label->width() > 0);
        auto *menu = m_window->findChild<QObject *>("slideBoxMenu");
        const auto open = [&](QPoint at) {
            QTest::mousePress(m_window.get(), Qt::RightButton, {}, at);
            const bool onPress = menu->property("visible").toBool();
            QTest::mouseRelease(m_window.get(), Qt::RightButton, {}, at);
            return onPress && QTest::qWaitFor([&] { return menu->property("opened").toBool(); });
        };
        const auto choose = [&](const QString &entry) {
            return clickCentre(m_window.get(), popupItem(menu, entry))
                   && QTest::qWaitFor([&] { return !menu->property("visible").toBool(); });
        };

        QVERIFY(open(centreOf(*label)));
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("label"));
        QVERIFY(label->property("marked").toBool());
        QCOMPARE(m_session->regionId(), QStringLiteral("main"));
        QVERIFY(m_session->boxEdits.isEmpty() && m_session->draggedEdges.isEmpty());
        QVERIFY(choose("resetBox"));
        QCOMPARE(m_session->boxEdits, QStringList{"label: reset"});
        QCOMPARE(m_session->regionId(), QStringLiteral("label"));

        QVERIFY(open(centreOf(*label)));
        auto *align = menu->findChild<QObject *>("slideBoxAlignMenu");
        QVERIFY(align && QMetaObject::invokeMethod(align->findChild<QObject *>("alignMenu_centerH"), "triggered"));
        QCOMPARE(m_session->boxEdits.last(), QStringLiteral("label: align centerH"));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());

        // The rest of the lyrics' box is the lyrics'.
        QVERIFY(open(findItem(m_shell, "boxMenuTarget_main")->mapToScene(QPointF(20, 20)).toPoint()));
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("main"));
        QCOMPARE(m_session->regionId(), QStringLiteral("label"));
        QVERIFY(choose("copyBoxStyle"));
        QCOMPARE(m_session->boxEdits.last(), QStringLiteral("main: copy"));

        // Its text opens for typing. The Objects list has the same menu, also for a box without text of its own.
        QVERIFY(open(centreOf(*label)));
        QVERIFY(choose("editBoxText"));
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(stage->property("editingText").toBool());
        QTRY_VERIFY(findItem(m_shell, "inlineSlideEditor")->hasActiveFocus());
        QCOMPARE(findItem(m_shell, "inlineSlideEditor")->property("text").toString(), QStringLiteral("Sing along"));
        QVERIFY(open(centreOf(*findItem(m_shell, "slideObject_reference"))));
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("reference"));
        QVERIFY(!popupItem(menu, "editBoxText")->isVisible());
    }

    // Where no box is, the slide has its own menu, which works on the slide shown when none is selected (#571).
    void theSlidesMenuActsOnTheSlideShown()
    {
        m_session->resets = {{"slide", true}};
        QQuickItem *artboard = nullptr;
        QTRY_VERIFY((artboard = findItem(m_shell, "editSlideArtboard")) && artboard->width() > 100);
        const QPoint corner = artboard->mapToScene(QPointF(artboard->width() - 6, artboard->height() - 6)).toPoint();
        auto *menu = m_window->findChild<QObject *>("slideSurfaceMenu");
        QTest::mousePress(m_window.get(), Qt::RightButton, {}, corner);
        QVERIFY(menu->property("visible").toBool());
        QTest::mouseRelease(m_window.get(), Qt::RightButton, {}, corner);
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(m_session->selectedKeys(), QStringList());
        QVERIFY(!popupItem(menu, "clearSlideBackgroundItem")->isEnabled());
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "resetAllItem")));
        QCOMPARE(m_session->slideResets, 1);
        QCOMPARE(m_session->selectedKeys().size(), 1);
        QTRY_VERIFY(!menu->property("visible").toBool());

        QTest::mouseClick(m_window.get(), Qt::RightButton, {}, corner);
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "slideBackgroundItem")));
        auto *picker = m_window->findChild<QObject *>("slideEditorBackgroundPicker");
        QTRY_VERIFY(picker->property("opened").toBool());
    }

    // An inspector row that differs from the template has its reset button's command in a menu (#571).
    void anOverriddenRowsMenuResetsIt()
    {
        m_session->overridden = {"weight"};
        QVERIFY(QMetaObject::invokeMethod(m_shell, "pickBox", Q_ARG(QString, "main")));
        QQuickItem *tab = findItem(m_shell, "textInspectorTab");
        QTRY_VERIFY(tab->isVisible());
        m_window->grabWindow();   // lays the tab out
        const auto label = [&](const char *control) {   // left of the control, where the row's label is
            return findItem(tab, control)->mapToScene(QPointF(-40, 10)).toPoint();
        };
        QTest::mouseClick(m_window.get(), Qt::RightButton, {}, label("fontFamily"));
        QVERIFY(!m_window->findChild<QObject *>("inspectorRowMenu"));   // it follows the template
        QTest::mousePress(m_window.get(), Qt::RightButton, {}, label("fontWeight"));
        auto *menu = m_window->findChild<QObject *>("inspectorRowMenu");
        QVERIFY(menu && menu->property("visible").toBool());
        QTest::mouseRelease(m_window.get(), Qt::RightButton, {}, label("fontWeight"));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(m_session->resetPaths, QStringList());
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "resetRowItem")));
        QCOMPARE(m_session->resetPaths, QStringList{"weight"});
    }

    // The open menu takes the focus from the text, and the edit goes on all the same (#571).
    void theTextsMenuKeepsTheEditGoing()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QMetaObject::invokeMethod(stage, "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible() && editor->hasActiveFocus());
        const auto at = [&](int index) {
            QRectF r;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, index));
            return editor->mapToScene(r.center() + QPointF(2, 0)).toPoint();
        };
        auto *menu = m_window->findChild<QObject *>("canvasTextMenu");
        const auto open = [&](QPoint where) {
            QTest::mouseClick(m_window.get(), Qt::RightButton, {}, where);
            return QTest::qWaitFor([&] { return menu->property("opened").toBool(); });
        };
        const auto closed = [&] { return !menu->property("visible").toBool(); };

        QVERIFY(open(at(7)));   // "In the beginning", before "beginning"
        QCOMPARE(editor->property("cursorPosition").toInt(), 7);
        QVERIFY(stage->property("editingText").toBool());
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(closed());
        QVERIFY(stage->property("editingText").toBool());
        QVERIFY(editor->hasActiveFocus());
        QCOMPARE(m_session->textWrites, QStringList());

        QVERIFY(open(at(7)));
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "splitSlideHere")));
        QTRY_VERIFY(closed());
        QVERIFY(!stage->property("editingText").toBool());
        QCOMPARE(m_session->splits, QStringList{"In the beginning was the Word at 7"});
        QCOMPARE(m_session->textWrites, QStringList());
    }

    // A box that isn't the lyrics can't be split.
    void onlyTheLyricsOfferTheSplit()
    {
        QVERIFY(QMetaObject::invokeMethod(m_shell, "pickBox", Q_ARG(QString, "label")));
        QMetaObject::invokeMethod(findItem(m_shell, "editStagePreview"), "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible() && editor->hasActiveFocus());
        QTest::mouseClick(m_window.get(), Qt::RightButton, {}, centreOf(*editor));
        auto *menu = m_window->findChild<QObject *>("canvasTextMenu");
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(popupItem(menu, "textMenuPaste")->isVisible());
        QVERIFY(!popupItem(menu, "splitSlideHere")->isVisible());
    }

    // A list's markers follow the typing (#600). They aren't in the text, so the user can't select them or type
    // over them. Starting to type doesn't move the words sideways.
    void aListShowsItsMarkersWhileItIsTyped()
    {
        m_session->placeRegion(QStringLiteral("main"), QRectF(0.1, 0.1, 0.8, 0.8));
        m_session->restyleRegion(QStringLiteral("main"), [](RegionStyle &style) { style.list = TextList::Number; });
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *artboard = findItem(m_shell, "canvasArtboardContent");
        QVERIFY(artboard);
        const auto shownWords = [&] {
            for (const char *layer : {"lyricsA", "lyricsB"}) {
                QQuickItem *words = findItem(artboard, layer);
                if (words && words->isVisible() && words->property("text").toString() != "")
                    return words;
            }
            return static_cast<QQuickItem *>(nullptr);
        };
        QTRY_VERIFY(shownWords());
        const double wordsLeft = shownWords()->mapToScene(QPointF(0, 0)).x();

        QMetaObject::invokeMethod(findItem(m_shell, "editStagePreview"), "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible() && editor->hasActiveFocus());
        const auto indent = [&] { return editor->property("leftPadding").toDouble(); };
        QVERIFY(indent() > 0);
        QVERIFY(std::abs(editor->mapToScene(QPointF(indent(), 0)).x() - wordsLeft) <= 1);

        // Returns the markers from the top down, and checks that each one is before its line of the text.
        const auto markers = [&] {
            QStringList out;
            QList<QQuickItem *> items;
            QQuickItem *list = findItem(m_shell, "inlineListMarkers");
            for (QQuickItem *item : list ? list->childItems() : QList<QQuickItem *>()) {
                if (item->objectName() == "listMarker")
                    items << item;
            }
            const QString text = editor->property("text").toString();
            int line = 0;
            for (qsizetype at = 0; at <= text.size(); at = text.indexOf('\n', at) + 1) {
                if (at < text.size() && text[at] != '\n' && line < items.size()) {
                    QRectF word;
                    QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, word), Q_ARG(int, int(at)));
                    const QRectF marker = items[line]->mapRectToItem(editor, items[line]->boundingRect());
                    const bool before = marker.right() < word.left() && marker.right() > word.left() - word.height()
                        && std::abs(marker.top() - word.top()) <= 2;
                    out << items[line]->property("text").toString() + (before ? "" : " misplaced");
                    ++line;
                }
                if (text.indexOf('\n', at) < 0)
                    break;
            }
            return items.size() == line ? out : QStringList{"other markers than lines"};
        };
        const auto type = [&](const char *words) {
            for (; *words; ++words)
                QTest::keyClick(m_window.get(), *words);
        };
        QCOMPARE(markers(), QStringList{"1."});
        const double before = indent();
        QTest::keyClick(m_window.get(), Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(m_window.get(), Qt::Key_Backspace);
        QCOMPARE(editor->property("text").toString(), QString());
        QCOMPARE(markers(), QStringList());
        QCOMPARE(indent(), before);   // the caret waits where the words start
        type("pray");
        QCOMPARE(markers(), QStringList{"1."});
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCOMPARE(markers(), QStringList{"1."});   // the new line is empty
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        type("give");
        QCOMPARE(markers(), (QStringList{"1.", "2."}));   // with an empty line between them
        QTest::keyClick(m_window.get(), Qt::Key_Left);
        QTest::keyClick(m_window.get(), Qt::Key_Left);
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCOMPARE(markers(), (QStringList{"1.", "2.", "3."}));   // split
        QTest::keyClick(m_window.get(), Qt::Key_Backspace);
        QCOMPARE(markers(), (QStringList{"1.", "2."}));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QCOMPARE(m_session->textWrites.size(), 1);
        QVERIFY(m_session->textWrites[0].endsWith(": pray\n\ngive"));
        QVERIFY(!findItem(m_shell, "inlineListMarkers"));
    }

    // Text whose style has no font family is typed in the app's own font. The indent has to fit the markers in
    // that font (#600).
    void typedMarkersFitTheirIndentInTheAppsFont()
    {
        m_session->placeRegion(QStringLiteral("main"), QRectF(0.1, 0.1, 0.8, 0.8));
        m_session->restyleRegion(QStringLiteral("main"), [](RegionStyle &style) {
            style.list = TextList::Number;
            style.fontFamily.clear();
            style.hAlign = HAlign::Left;
        });
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QMetaObject::invokeMethod(findItem(m_shell, "editStagePreview"), "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible());
        QQuickItem *list = findItem(m_shell, "inlineListMarkers");
        QVERIFY(list);
        QQuickItem *marker = findItem(list, "listMarker");
        QVERIFY(marker);
        QCOMPARE(marker->property("font").value<QFont>().family(), editor->property("font").value<QFont>().family());
        const double left = marker->mapToItem(editor, QPointF(0, 0)).x();
        QVERIFY2(left >= 0 && left < 1, qPrintable(QString::number(left)));
    }

    // The indent is only on the left, so a line that runs from right to left has its marker at its left edge while it
    // is typed too (#600).
    void aTypedRightToLeftLinesMarkerStandsAtItsLeft()
    {
        m_session->placeRegion(QStringLiteral("main"), QRectF(0.1, 0.1, 0.8, 0.8));
        m_session->restyleRegion(QStringLiteral("main"), [](RegionStyle &style) { style.list = TextList::Bullet; });
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QMetaObject::invokeMethod(findItem(m_shell, "editStagePreview"), "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible());
        const QString line = QStringLiteral("\u05e9\u05dc\u05d5\u05dd");
        editor->setProperty("text", QString(line + QLatin1Char('\n') + line));
        const auto x = [&](int index) {
            QRectF r;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, index));
            return r.x();
        };
        QVERIFY(x(int(line.size())) < x(0));   // it ends at the left
        QQuickItem *list = findItem(m_shell, "inlineListMarkers");
        QVERIFY(list);
        int markers = 0;
        for (QQuickItem *item : list->childItems()) {
            if (item->objectName() != "listMarker")
                continue;
            ++markers;
            QVERIFY(item->mapRectToItem(editor, item->boundingRect()).right() < x(int(line.size())));
        }
        QCOMPARE(markers, 2);
    }

    // The rulers (#406) are on by default. The status bar's button hides them and gives their space to
    // the slide.
    void theRulerButtonHidesTheRulers()
    {
        QQuickItem *top = findItem(m_shell, "canvasRulerTop");
        QQuickItem *left = findItem(m_shell, "canvasRulerLeft");
        QQuickItem *viewport = findItem(m_shell, "canvasViewport");
        QQuickItem *toggle = findItem(m_shell, "canvasToggleRulers");
        QVERIFY(top && left && viewport && toggle);
        QTRY_VERIFY(top->isVisible() && left->isVisible());
        const QSizeF withRulers = viewport->size();
        const QSizeF rulers(left->width(), top->height());
        QVERIFY(!rulers.isEmpty());

        click(m_window.get(), toggle);
        QTRY_VERIFY(!top->isVisible() && !left->isVisible());
        QTRY_COMPARE(viewport->size(), withRulers + rulers);
        click(m_window.get(), toggle);
        QTRY_VERIFY(top->isVisible() && left->isVisible());
        QTRY_COMPARE(viewport->size(), withRulers);
    }

    // The rulers use the readout's units and origin. At any zoom and scroll position, a box's left and
    // top edges line up with its X and Y on the rulers.
    void theRulersLineUpWithTheBox_data()
    {
        QTest::addColumn<double>("zoom");
        QTest::addColumn<QPointF>("scroll");
        QTest::newRow("fit") << 0.0 << QPointF(0, 0);
        QTest::newRow("100%") << 1.0 << QPointF(0, 0);
        QTest::newRow("100%, scrolled") << 1.0 << QPointF(700, 500);
    }

    void theRulersLineUpWithTheBox()
    {
        QFETCH(double, zoom);
        QFETCH(QPointF, scroll);
        // The test moves the label box to X 200, Y 200, where both rulers have a tick at every zoom
        // used here.
        m_session->selectRegion(QStringLiteral("label"));
        m_session->placeRegion(QStringLiteral("label"), QRectF(200 / 1920.0, 200 / 1080.0, 1000 / 1920.0, 400 / 1080.0));
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QQuickItem *viewport = findItem(m_shell, "canvasViewport");
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(stage && viewport && box);
        stage->setProperty("zoomScale", zoom);
        QTRY_COMPARE(viewport->property("interactive").toBool(), zoom > 0);
        viewport->setProperty("contentX", scroll.x());
        viewport->setProperty("contentY", scroll.y());

        const auto lineUp = [&](const char *ruler, const char *tick, double boxEdge, bool vertical) {
            QQuickItem *bar = findItem(m_shell, ruler);
            QQuickItem *mark = bar ? findItem(bar, tick) : nullptr;
            if (!mark)
                return false;
            const QPointF at = mark->mapToScene(QPointF(0, 0));
            return qAbs((vertical ? at.y() : at.x()) - boxEdge) <= 1;
        };
        const auto boxAt = [&](double x, double y) { return box->mapToScene(QPointF(box->width() * x, box->height() * y)); };
        QTRY_VERIFY(lineUp("canvasRulerTop", "rulerTick_200", boxAt(0, 0).x(), false));
        QTRY_VERIFY(lineUp("canvasRulerTop", "rulerTick_1200", boxAt(1, 0).x(), false));
        QTRY_VERIFY(lineUp("canvasRulerLeft", "rulerTick_200", boxAt(0, 0).y(), true));
        QTRY_VERIFY(lineUp("canvasRulerLeft", "rulerTick_600", boxAt(0, 1).y(), true));
        for (const char *ruler : {"canvasRulerTop", "canvasRulerLeft"}) {
            QQuickItem *label = findItem(findItem(m_shell, ruler), "rulerLabel_200");
            QQuickItem *tick = findItem(findItem(m_shell, ruler), "rulerTick_200");
            QVERIFY(label && tick);
            QCOMPARE(label->property("text").toString(), QStringLiteral("200"));
            // The label starts just after its tick.
            const QRectF text = label->mapRectToItem(tick, QRectF(0, 0, label->width(), label->height()));
            const bool vertical = tick->width() > tick->height();
            const double start = vertical ? text.top() : text.left();
            QVERIFY2(start > 0 && start < 6, qPrintable(QString::number(start)));
        }

        // Each ruler marks the box's extent while the box is selected.
        QQuickItem *acrossMark = findItem(findItem(m_shell, "canvasRulerTop"), "rulerBoxExtent");
        QQuickItem *downMark = findItem(findItem(m_shell, "canvasRulerLeft"), "rulerBoxExtent");
        QVERIFY(acrossMark && downMark);
        QVERIFY(!acrossMark->isVisible() && !downMark->isVisible());
        m_shell->setProperty("objectSelected", true);
        QTRY_VERIFY(acrossMark->isVisible() && downMark->isVisible());
        const auto sceneOf = [](QQuickItem *item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); };
        const QRectF across = sceneOf(acrossMark), down = sceneOf(downMark);
        QVERIFY(qAbs(across.left() - boxAt(0, 0).x()) <= 1 && qAbs(across.right() - boxAt(1, 0).x()) <= 1);
        QVERIFY(qAbs(down.top() - boxAt(0, 0).y()) <= 1 && qAbs(down.bottom() - boxAt(0, 1).y()) <= 1);
    }

    // A zoomed box continues under the rulers. A drag that starts on a ruler doesn't move the box, and a
    // click on a ruler keeps the selection.
    void aPressOnARulerLeavesTheCanvasAlone()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QQuickItem *viewport = findItem(m_shell, "canvasViewport");
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(stage && viewport && box);
        stage->setProperty("zoomScale", 1.0);
        QTRY_VERIFY(viewport->property("interactive").toBool());
        const QPointF scroll(400, 200);
        viewport->setProperty("contentX", scroll.x());
        viewport->setProperty("contentY", scroll.y());

        for (const char *name : {"canvasRulerTop", "canvasRulerLeft"}) {
            QQuickItem *ruler = findItem(m_shell, name);
            QVERIFY(ruler);
            const QPoint from = ruler->mapToScene(QPointF(ruler->width() / 2, ruler->height() / 2)).toPoint();
            QVERIFY(box->contains(box->mapFromScene(from)));   // the box is under the ruler
            QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
            for (int i = 1; i <= 4; ++i)
                QTest::mouseMove(m_window.get(), from + QPoint(15, 15) * i);
            QVERIFY(!stage->property("dragging").toBool());
            QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(60, 60));
            QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, from);
        }
        QCOMPARE(m_session->framedRegions, QStringList());
        QVERIFY(m_shell->property("objectSelected").toBool());
        QCOMPARE(QPointF(viewport->property("contentX").toReal(), viewport->property("contentY").toReal()), scroll);
    }

    // Escape mid-drag puts the box back, and nothing reaches the session on release.
    void escapeCancelsACanvasDrag()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(box && stage);

        const QRectF before(box->position(), box->size());
        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(20, 10));
        QTest::mouseMove(m_window.get(), from + QPoint(40, 20));
        QTRY_VERIFY(stage->property("dragging").toBool());
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QVERIFY(!stage->property("dragging").toBool());
        QCOMPARE(QRectF(box->position(), box->size()), before);
        QTest::mouseMove(m_window.get(), from + QPoint(50, 20));   // still held: stays cancelled
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(50, 20));
        QVERIFY(m_session->framedRegions.isEmpty());
        QCOMPARE(QRectF(box->position(), box->size()), before);
    }

    // What's typed in the document panel is applied before a save, before leaving the
    // document, and before a slide changes.
    void documentPanelFieldsApplyOnEveryWayOut()
    {
        QQuickItem *panel = findItem(m_shell, "passagePanel");
        QVERIFY(panel);
        auto applied = [&] { return panel->property("applied").toInt(); };

        int before = applied();
        QVERIFY(QMetaObject::invokeMethod(m_shell, "commitPending"));
        QCOMPARE(applied(), before + 1);

        before = applied();
        emit m_session->leavingDocument();
        QCOMPARE(applied(), before + 1);

        before = applied();
        QQuickItem *add = findItem(m_shell, "addSlideButton");
        QVERIFY(add);
        click(m_window.get(), add);
        QTRY_VERIFY(applied() > before);

        // The canvas selecting the shown slide (a click on the artboard clear of every region).
        m_session->clearSelection();
        before = applied();
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QVERIFY(artboard);
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {},
                          artboard->mapToScene(QPointF(artboard->width() * 0.2, artboard->height() * 0.95)).toPoint());
        QTRY_COMPARE(m_session->selectedKeys().size(), 1);
        QVERIFY(applied() > before);
    }

    // #504: an added box's row in Objects shows the box's text on the active slide.
    void anAddedBoxsObjectShowsItsText()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_label"));
        QQuickItem *row = findItem(m_shell, "slideObject_label");
        QCOMPARE(row->property("excerpt").toString(), QStringLiteral("Sing along"));
        QCOMPARE(findItem(m_shell, "slideObject_reference")->property("excerpt").toString(), QStringLiteral("Reference"));
    }

    // #504: Return on an added box edits the slide's own text for it, through setSlideRegionText.
    void returnOnAnAddedBoxEditsTheSlidesTextForIt()
    {
        pickLabelBox();
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QQuickItem *inlineEditor = findItem(m_shell, "inlineSlideEditor");
        QVERIFY(inlineEditor);
        QTRY_VERIFY(inlineEditor->isVisible());
        QCOMPARE(inlineEditor->property("text").toString(), QStringLiteral("Sing along"));
        QTest::keyClick(m_window.get(), Qt::Key_Exclam);
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QCOMPARE(m_session->regionTextWrites, QStringList{"label: Sing along!"});
        QVERIFY(m_session->textWrites.isEmpty());
    }

    // #504: "Use template's text" shows while a selected slide has its own text for the box, and
    // calls resetSlideRegionText.
    void useTemplatesTextResetsTheSlidesBoxText()
    {
        pickLabelBox();
        m_session->ownRegionText = true;
        emit m_session->selectionChanged();
        QQuickItem *button = findItem(findItem(m_shell, "textInspectorTab"), "useTemplateText");
        QVERIFY(button);
        QTRY_VERIFY(button->isVisible());
        click(m_window.get(), button);
        QCOMPARE(m_session->regionTextResets, 1);
    }

    // Both Reset all buttons are on when resetSlides would change a selected slide (#531, #544),
    // and the Slide tab's resets them.
    void resetAllFollowsWhetherTheSlidesCanBeReset()
    {
        QQuickItem *reset = findItem(m_shell, "resetSlides");
        QQuickItem *resetText = findItem(m_shell, "resetTextSlides");
        QVERIFY(reset);
        QVERIFY(resetText);
        QVERIFY(!reset->isEnabled());
        QVERIFY(!resetText->isEnabled());
        m_session->resettable = true;
        emit m_session->selectionChanged();
        QTRY_VERIFY(reset->isEnabled());
        QVERIFY(resetText->isEnabled());
        QMetaObject::invokeMethod(findItem(m_shell, "inspectorTabs"), "activated", Q_ARG(int, 1));   // Slide
        QTRY_VERIFY(reset->isVisible());
        click(m_window.get(), reset);
        QCOMPARE(m_session->slideResets, 1);
    }

    // Folded sections belong to one document: another one opens with none folded.
    void openingAnotherDocumentUnfoldsTheStrip()
    {
        QQuickItem *strip = findItem(m_shell, "slideStrip");
        QVERIFY(strip);
        QVERIFY(QMetaObject::invokeMethod(strip, "toggleSection", Q_ARG(QString, QStringLiteral("0:passage"))));
        QVERIFY(!strip->property("collapsedSections").toMap().isEmpty());
        m_session->openDocument(QStringLiteral("passage-2"));
        QVERIFY(strip->property("collapsedSections").toMap().isEmpty());
    }

    // Canvas text being typed when another document opens is saved to the document it was
    // typed in, never to the one that opens.
    void inlineTextGoesToTheDocumentItWasTypedIn()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QQuickItem *inlineEditor = findItem(m_shell, "inlineSlideEditor");
        QVERIFY(inlineEditor);
        QTRY_VERIFY(inlineEditor->isVisible());
        QTest::keyClick(m_window.get(), Qt::Key_Exclam);

        m_session->openDocument(QStringLiteral("passage-2"));
        QCOMPARE(m_session->textWrites, QStringList{"passage-1: In the beginning was the Word!"});
        QVERIFY(!m_shell->property("objectSelected").toBool());
    }

    // Everything the shell's QML calls on its session is part of SlideSession, so it works for
    // any document, not only through a SongEditor's extra members.
    void shellQmlCallsOnlySlideSession_data() { shellQmlNamesNoSongFields_data(); }

    void shellQmlCallsOnlySlideSession()
    {
        QFETCH(QString, file);
        QFile f(QStringLiteral(QML_DIR "/") + file);
        QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(f.fileName()));
        static const QRegularExpression comment(QStringLiteral("//[^\n]*"));
        const QString code = QString::fromUtf8(f.readAll()).remove(comment);
        const QMetaObject &meta = SlideSession::staticMetaObject;
        static const QRegularExpression use(QStringLiteral(R"(\bsession\.(\w+))"));
        for (auto it = use.globalMatch(code); it.hasNext();) {
            const QString member = it.next().captured(1);
            bool found = meta.indexOfProperty(member.toLatin1()) >= 0;
            for (int i = 0; !found && i < meta.methodCount(); ++i)
                found = meta.method(i).name() == member.toLatin1();
            QVERIFY2(found, qPrintable(file + " calls session." + member + ", which SlideSession doesn't have"));
        }
    }

    // The shell is document-agnostic: none of its QML names a song-only field or song section (#181).
    void shellQmlNamesNoSongFields_data()
    {
        QTest::addColumn<QString>("file");
        for (const char *f : {"SlideEditorShell.qml", "SlideStrip.qml", "SlideCanvas.qml", "SlideInspector.qml",
                              "BoxStylePanel.qml", "TextStylePanel.qml"})
            QTest::newRow(f) << QString::fromLatin1(f);
    }

    void shellQmlNamesNoSongFields()
    {
        QFETCH(QString, file);
        QFile f(QStringLiteral(QML_DIR "/") + file);
        QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(f.fileName()));
        static const QRegularExpression comment(QStringLiteral("//[^\n]*"));
        const QString code = QString::fromUtf8(f.readAll()).remove(comment);
        static const QRegularExpression songField(
            QStringLiteral(R"(\b(SongEditor|songId|ccli\w*|authors|copyright|setCredits|setTitle|arrangement\w*|Arrangement\w*|deleteSong|sequence|addStep|removeStep|moveStep|templateId|Verse|Chorus|Bridge)\b)"));
        const QRegularExpressionMatch m = songField.match(code);
        QVERIFY2(!m.hasMatch(), qPrintable(file + " names " + m.captured(0)));
    }

private:
    // Selects the added box as the object, using its box on the canvas.
    void pickLabelBox()
    {
        m_session->selectRegion(QStringLiteral("label"));
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QVERIFY(box);
        QTRY_VERIFY(box->isVisible());
        click(m_window.get(), box);
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
    }

    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<FakeSlideSession> m_session;
    std::unique_ptr<QQuickWindow> m_window;
    QQuickItem *m_shell = nullptr;
};

QTEST_MAIN(SlideEditorShellTest)
#include "tst_slideeditorshell.moc"
