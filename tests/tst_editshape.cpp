#include "fakeslidesession.h"
#include "live/liveitem.h"
#include "quickitems.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Edit mode's canvas has the shape of the active slide's template (#603). Slides in one document can have
// templates of different shapes.
class EditShapeTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_session = std::make_unique<FakeSlideSession>();
        m_session->shapes = {TemplateShape{4, 3}};   // the second slide's template has none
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
                    documentPanel: Component { Item { function applyPendingFields() {} } }
                }
            }
        )", QUrl(QStringLiteral("qrc:/tst_editshape.qml")));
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

    // The canvas and the size fields change with the active slide. The strip's thumbnails keep the output's shape.
    // The zoom and the selected box don't change.
    void theCanvasFollowsTheActiveSlide()
    {
        QQuickItem *canvas = findItem(m_shell, "editStagePreview");
        QVERIFY(canvas);
        m_session->selectSlide(key(0), false);
        m_shell->setProperty("objectSelected", true);
        QTRY_VERIFY(qAbs(artboardAspect() - 4.0 / 3) < 0.01);
        QCOMPARE(canvas->property("aspect").toDouble(), 4.0 / 3);
        QCOMPARE(findItem(m_shell, "editInspector")->property("refWidth").toInt(), 1440);
        QCOMPARE(shapesDrawn(), (QList<double>{16.0 / 9, 16.0 / 9, 4.0 / 3}));
        QCOMPARE(m_session->outputAspect(), 16.0 / 9);   // for slides whose template has no shape

        canvas->setProperty("zoomScale", 0.5);
        m_session->selectSlide(key(1), false);
        QTRY_VERIFY(qAbs(artboardAspect() - 16.0 / 9) < 0.01);
        QCOMPARE(findItem(m_shell, "editInspector")->property("refWidth").toInt(), 1920);
        QCOMPARE(canvas->property("zoomScale").toDouble(), 0.5);
        QVERIFY(m_shell->property("objectSelected").toBool());
        m_session->selectSlide(key(0), false);
        QTRY_VERIFY(qAbs(artboardAspect() - 4.0 / 3) < 0.01);
    }

    // The slide's text fills the canvas, so the box's handles are where its text is drawn.
    void theHandlesAreWhereTheTextIsDrawn()
    {
        QTRY_VERIFY(qAbs(artboardAspect() - 4.0 / 3) < 0.01);
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        const QRectF whole(0, 0, artboard->width(), artboard->height());
        QCOMPARE(rectOn(artboard, "lyricsAArea"), whole);
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        const QRectF handles = box->mapRectToItem(artboard, QRectF(0, 0, box->width(), box->height()));
        const QRectF text = rectOn(artboard, "lyricsAFill");
        QVERIFY2(qAbs(handles.x() - text.x()) < 0.01 && qAbs(handles.y() - text.y()) < 0.01
                     && qAbs(handles.width() - text.width()) < 0.01 && qAbs(handles.height() - text.height()) < 0.01,
                 qPrintable(QDebug::toString(handles) + QDebug::toString(text)));
    }

    // The pixels dragged so far would be a different share of a canvas that has another shape.
    void aDragStopsWhenTheCanvasChangesShape()
    {
        m_session->selectSlide(key(0), false);
        m_shell->setProperty("objectSelected", true);
        QQuickItem *box = findItem(m_shell, "canvasRegionBox");
        QQuickItem *canvas = findItem(m_shell, "editStagePreview");
        QVERIFY(box && canvas);
        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, from);
        QTest::mouseMove(m_window.get(), from + QPoint(10, 0));
        QTest::mouseMove(m_window.get(), from + QPoint(20, 0));
        QTRY_VERIFY(canvas->property("dragging").toBool());
        m_session->shapes = {TemplateShape{16, 9}};   // someone picks another shape in Theme mode
        emit m_session->changed();
        QVERIFY(!canvas->property("dragging").toBool());
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, from + QPoint(20, 0));
        QVERIFY(m_session->framedRegions.isEmpty());
    }

private:
    QString key(int slide) const { return m_session->previewSlides().value(slide).toMap().value("key").toString(); }

    double artboardAspect() const
    {
        const QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        return artboard->width() / artboard->height();
    }

    // The shape that the strip's thumbnails draw their slide for, then the shape that the canvas draws its slide for.
    QList<double> shapesDrawn() const { return outputAspects(m_shell); }

    // Where the canvas draws the item named `name`.
    static QRectF rectOn(QQuickItem *artboard, const QString &name)
    {
        QQuickItem *item = findItem(artboard, name);
        return item ? item->mapRectToItem(artboard, QRectF(0, 0, item->width(), item->height())) : QRectF();
    }

    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<FakeSlideSession> m_session;
    std::unique_ptr<QQuickWindow> m_window;
    QQuickItem *m_shell = nullptr;
};

QTEST_MAIN(EditShapeTest)
#include "tst_editshape.moc"
