#include "operatorharness.h"
#include "background/backgroundplayer.h"
#include "background/backgroundsource.h"
#include "input/inputmappings.h"
#include "output/livestreamlook.h"
#include "library/templateeditor.h"
#include "output/outputcontroller.h"
#include "output/previewlayout.h"
#include "output/testpattern.h"

#include <QPointer>
#include <QSettings>
#include <QtMath>
#include <QVideoSink>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using visualis::BackgroundRef;
using visualis::LiveState;
using visualis::MediaAsset;

namespace {

// A video that decodes nothing and keeps the list of sinks it would deliver frames to.
class SinkListingVideo : public BackgroundSource
{
public:
    explicit SinkListingVideo(QList<QPointer<QVideoSink>> *sinks) : m_sinks(sinks) {}
    void load(const QString &) override
    {
        QMetaObject::invokeMethod(this, &BackgroundSource::ready, Qt::QueuedConnection);
    }
    void stop() override {}
    void addTarget(QVideoSink *sink) override { m_sinks->append(sink); }
    void removeTarget(QVideoSink *sink) override { m_sinks->removeOne(sink); }

private:
    QList<QPointer<QVideoSink>> *m_sinks;
};

// Whether every pixel is within 40 of `color` in each channel.
bool isAll(const QImage &image, const QColor &color)
{
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (qAbs(c.red() - color.red()) > 40 || qAbs(c.green() - color.green()) > 40
                || qAbs(c.blue() - color.blue()) > 40)
                return false;
        }
    }
    return !image.isNull();
}

} // namespace

// Tests an output in a window on the operator screen (#424). It runs on the offscreen platform with the
// three displays in fixtures/displays/three-displays.json. The operator window is on A, the audience is
// on B and the stage is on C. The livestream has no display.
class OutputInWindowTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QSettings().remove("outputs");
        QVERIFY(initHarness());
    }

    void cleanup()
    {
        m_engine.reset();
        m_fakePlayer.reset();
    }

    // Show in a Window on the Displays page opens a window for that output on the operator screen. The
    // window is only another view, so the output stays where it is and nothing live changes.
    void eachOutputOpensFromTheDisplaysPage()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = displaysPage(window);
        const auto placement = [this] {
            const OutputController *o = outputs();
            return QVariantList{o->status(), o->assignments(), o->onDisplay(), o->chosen(), o->missingOutputs(),
                                o->keepingDisplaysAwake()};
        };
        const QVariantList before = placement();

        QList<QPoint> corners;
        for (const auto &[role, title] : {std::pair{"audience", "Audience"}, std::pair{"stage", "Stage"},
                                          std::pair{"livestream", "Livestream"}}) {
            QVERIFY(!inWindow(window, role)->isVisible());
            QQuickWindow *shown = open(window, role);
            QCOMPARE(shown->title(), QLatin1String(title));
            QCOMPARE(shown->screen(), window->screen());
            QVERIFY(!(shown->flags() & Qt::FramelessWindowHint));
            QVERIFY(window->geometry().contains(shown->geometry()));
            QVERIFY(shown->width() >= window->width() / 2 && shown->width() < window->width());
            QVERIFY(!corners.contains(shown->position()));   // none hides another
            corners << shown->position();
        }
        QCOMPARE(placement(), before);

        settings->close();
        QTRY_VERIFY(!settings->isVisible());
        QQuickWindow *audience = inWindow(window, "audience");
        QVERIFY(audience->isVisible());
        QVERIFY(audience->close());
        QCOMPARE(placement(), before);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(window->isVisible());
    }

    // The button brings an open window to the front as the operator left it, even if it was moved, zoomed
    // or in full screen. It restores a minimized window.
    void theButtonBringsAnOpenWindowToTheFront()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickWindow *settings = displaysPage(window);
        QQuickWindow *stage = open(window, "stage");
        const auto leaveAndReopen = [&] {
            settings->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(settings));
            open(window, "stage");
        };
        stage->setGeometry(20, 30, 500, 400);
        leaveAndReopen();
        QCOMPARE(stage->geometry(), QRect(20, 30, 500, 400));

        for (const QWindow::Visibility left : {QWindow::Maximized, QWindow::FullScreen}) {
            stage->setVisibility(left);
            QTRY_COMPARE(stage->visibility(), left);
            leaveAndReopen();
            QCOMPARE(stage->visibility(), left);
        }

        stage->setVisibility(QWindow::Minimized);
        QTRY_COMPARE(stage->visibility(), QWindow::Minimized);
        leaveAndReopen();
        QCOMPARE(stage->visibility(), QWindow::Windowed);
    }

    // With one of these windows in front, the live keys work as they do from an output's own window. Close
    // Window (⌘W) closes only the window in front.
    void theLiveKeysWorkFromTheWindow()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *close = window->findChild<QObject *>("closeWindowAction");
        QQuickWindow *settings = displaysPage(window);
        QQuickWindow *stage = open(window, "stage");
        QTRY_VERIFY(window->property("keysWindowActive").toBool());

        QTest::keyClick(stage, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(stage, Qt::Key_PageUp);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(stage, Qt::Key_Period);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QTest::keyClick(stage, Qt::Key_Escape);
        QVERIFY(!m_live->hasContent());
        QVERIFY(stage->isVisible());

        QTRY_VERIFY(close->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
        QTRY_VERIFY(!stage->isVisible());
        QVERIFY(window->isVisible() && settings->isVisible());
    }

    // These keys change something in the operator window, so from an output they bring that window to the
    // front (#424 review). Otherwise what's typed after ⌘F would go to the output's window.
    void keysForTheOperatorWindowBringItToTheFront()
    {
        QQuickWindow *window = serviceOperatorWindow();
        displaysPage(window);
        QQuickWindow *real = window->findChild<QQuickWindow *>("stageOutput");
        QTRY_VERIFY(real->isVisible());
        for (const bool inItsWindow : {false, true}) {
            const auto pressFromTheOutput = [&](Qt::Key key, Qt::KeyboardModifiers modifiers) {
                QQuickWindow *front = inItsWindow ? open(window, "stage") : real;
                front->requestActivate();
                QVERIFY(QTest::qWaitForWindowActive(front));
                QTest::keyClick(front, key, modifiers);
                QTRY_VERIFY(window->isActive());
            };
            pressFromTheOutput(Qt::Key_F, Qt::ControlModifier);
            QTRY_VERIFY(window->property("editingText").toBool());
            QTest::keyClick(window, Qt::Key_L);   // types, and doesn't show the logo
            QCOMPARE(m_live->cover(), LiveState::Cover::None);
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!window->property("editingText").toBool());

            pressFromTheOutput(Qt::Key_4, Qt::ControlModifier);
            QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
            pressFromTheOutput(Qt::Key_1, Qt::ControlModifier);
            QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));

            const QString first = itemField(0, "id");
            pressFromTheOutput(Qt::Key_Down, Qt::AltModifier);
            QCOMPARE(itemField(1, "id"), first);
            pressFromTheOutput(Qt::Key_Up, Qt::AltModifier);
            QCOMPARE(itemField(0, "id"), first);
        }
    }

    // Learn (#382) ends when the operator goes to an output, or to its window, to carry on with the
    // service. Otherwise the next live cue would overwrite the mapping. Going to another app to send the
    // cue doesn't end it. tst_operator checks the operator window.
    void goingToAnOutputEndsMidiLearn()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QQuickWindow *settings = displaysPage(window);
        QQuickWindow *real = window->findChild<QQuickWindow *>("stageOutput");
        QTRY_VERIFY(real->isVisible());
        QQuickWindow elsewhere;   // like another app, it takes focus from every window of Visualis
        elsewhere.show();
        for (QQuickWindow *front : {real, open(window, "stage")}) {
            QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings"));
            QVERIFY(QTest::qWaitForWindowActive(settings));
            QVERIFY(QMetaObject::invokeMethod(item(settings, "addMidiMapping"), "clicked"));
            const int row = mappings->rowCount() - 1;
            mappings->learn(row);
            elsewhere.requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(&elsewhere));
            QTRY_VERIFY(!settings->isActive());
            QCOMPARE(mappings->learningRow(), row);
            front->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(front));
            QTRY_COMPARE(mappings->learningRow(), -1);
        }
    }

    // The picture keeps the output's shape, which is 16:9 for an output with no display. When the window
    // has another shape, the picture is centered on black.
    void thePictureKeepsTheOutputsShape()
    {
        m_engine->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook")->setKeyed(true);
        QQuickWindow *w = open(loadOperatorWindow(), "livestream");
        for (const auto &[size, expected] : {std::pair{QSize(960, 540), QRect(0, 0, 960, 540)},
                                             std::pair{QSize(1200, 450), QRect(200, 0, 800, 450)},
                                             std::pair{QSize(640, 760), QRect(0, 200, 640, 360)}}) {
            w->resize(size);
            QQuickItem *picture = item(w, "outputInWindowPicture");
            QTRY_COMPARE(picture->mapRectToScene(QRectF({}, picture->size())), QRectF(expected));
            QTRY_VERIFY(isAll(w->grabWindow().copy(expected.adjusted(1, 1, -1, -1)), Qt::green));
        }
        const QImage tall = w->grabWindow();
        QVERIFY(isAll(tall.copy(0, 0, 640, 199), Qt::black));
        QVERIFY(isAll(tall.copy(0, 561, 640, 199), Qt::black));
    }

    void aFittedPicturesBarsMeetItAtAnOddSize_data()
    {
        QTest::addColumn<QSize>("image");
        QTest::addColumn<QSize>("window");
        for (const QSize window : {QSize(701, 433), QSize(503, 640)}) {
            QTest::addRow("tall in %dx%d", window.width(), window.height()) << QSize(90, 160) << window;
            QTest::addRow("wide in %dx%d", window.width(), window.height()) << QSize(333, 100) << window;
        }
    }
    // A file on Fit has black bars (#420). A window can have any size, so the picture's edges can fall
    // between pixels. While the file fades in over blue, every pixel must darken at the rate of the fade. A
    // gap between the file and its bars would stay blue, and an overlap would be too dark.
    void aFittedPicturesBarsMeetItAtAnOddSize()
    {
        QFETCH(QSize, image);
        QFETCH(QSize, window);
        QImage red(image, QImage::Format_RGB32);
        red.fill(Qt::red);
        QTemporaryDir in;
        QVERIFY(red.save(in.filePath("fitted.png")));
        const QString still = importFile(in.filePath("fitted.png"));
        QVERIFY(media()->setScaling(still, "fit"));
        auto *player = m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");

        QQuickWindow *w = open(loadOperatorWindow(), "audience");
        w->resize(window);
        QQuickItem *shown = item(w, "outputInWindowPicture");
        QTRY_VERIFY(qFuzzyCompare(shown->width(), window.width()) || qFuzzyCompare(shown->height(), window.height()));
        const QRectF picture = shown->mapRectToScene(QRectF({}, shown->size()));
        QVERIFY(m_live->setBackground(BackgroundRef::solid("#0000FF"), {}));
        QTRY_COMPARE(w->grabWindow().pixelColor(window.width() / 2, window.height() / 2), QColor(Qt::blue));
        QVERIFY(m_live->setBackground(BackgroundRef::media(QUuid::fromString(still)),
                                      visualis::Transition{visualis::TransitionKind::Fade, 1500}));

        // The lines through the middle, inside the picture's own edges.
        const int left = qCeil(picture.left()) + 1, right = qFloor(picture.right()) - 1;
        const int top = qCeil(picture.top()) + 1, bottom = qFloor(picture.bottom()) - 1;
        const QPoint middle = picture.center().toPoint();
        QList<QPoint> points;
        for (int x = left; x < right; ++x)
            points << QPoint(x, middle.y());
        for (int y = top; y < bottom; ++y)
            points << QPoint(middle.x(), y);

        int partway = 0;
        QTRY_VERIFY_WITH_TIMEOUT(player->changing(), 5000);
        while (player->changing()) {
            const double opacity = (player->frontSlot() == 0 ? player->slotA() : player->slotB()).opacity;
            const QImage frame = w->grabWindow();
            for (const QPoint &p : std::as_const(points)) {
                const QColor c = frame.pixelColor(p);
                QVERIFY2(qAbs(c.blue() - 255 * (1 - opacity)) < 12,
                         qPrintable(QStringLiteral("at %1, pixel %2,%3 is %4").arg(opacity).arg(p.x()).arg(p.y()).arg(c.name())));
            }
            partway += opacity > 0.05 && opacity < 0.95;
            QTest::qWait(20);
        }
        QVERIFY(partway > 0);
        const QImage done = w->grabWindow();
        QCOMPARE(done.pixelColor(middle), QColor(Qt::red));
        QCOMPARE(done.pixelColor(left + 1, top + 1), QColor(Qt::black));   // in a bar
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            done.save(QStringLiteral("%1/%2.png").arg(dir, QString::fromLatin1(QTest::currentDataTag()).replace(' ', '-')));
    }

    // OutputPicture draws both this window and the output's own window. tst_outputs checks what it draws.
    void theWindowShowsWhatTheOutputShows()
    {
        const QString still = importStill("red.png", Qt::red);
        QQuickWindow *w = open(loadOperatorWindow(), "audience");
        QVERIFY(m_live->setBackground(BackgroundRef::media(QUuid::fromString(still)), {}));
        QTRY_VERIFY_WITH_TIMEOUT(isAll(w->grabWindow(), Qt::red), 5000);
        QVERIFY(m_live->goToBlack());
        QVERIFY(isAll(w->grabWindow(), Qt::black));
        QVERIFY(m_live->goToBlack());   // a second press uncovers it
        QVERIFY(isAll(w->grabWindow(), Qt::red));
        outputs()->setTurnedOff("audience", true);
        QVERIFY(isAll(w->grabWindow(), Qt::black));
        outputs()->setTurnedOff("audience", false);

        // Identify names the display that an output is on. This window isn't an output on a display.
        m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern")->choose(TestPattern::Identify, "");
        QCOMPARE(item(w, "testPattern")->property("displayName").toString(), QStringLiteral("In a window"));
    }

    // A video is decoded once for all of its views. Opening a window while the video plays only adds
    // sinks, one for each background slot. Closing the window removes the sinks before they are destroyed,
    // because the decoder thread delivers frames to them.
    void theWindowOnlyAddsSinksToAPlayingVideo()
    {
        QList<QPointer<QVideoSink>> sinks;
        m_fakePlayer = std::make_unique<BackgroundPlayer>(
            m_live, [&sinks](MediaAsset::Kind) { return std::make_unique<SinkListingVideo>(&sinks); });
        QVERIFY(m_engine->setExternalSingletonInstance("Visualis.Ui", "BackgroundPlayer", m_fakePlayer.get()));
        QQuickWindow *window = loadOperatorWindow();
        const QUuid video = QUuid::createUuid();
        m_live->setMediaCheck([](const QUuid &) {
            visualis::MediaCheck c;
            c.status = visualis::MediaStatus::Ok;
            c.kind = MediaAsset::Kind::Video;
            c.path = "/synthetic/loop.mp4";
            return c;
        });
        QVERIFY(m_live->setBackground(BackgroundRef::media(video), {}));
        QTRY_COMPARE(m_fakePlayer->showing().mediaAsset(), video);
        const auto before = sinks;
        QVERIFY(!before.isEmpty());
        QSignalSpy slots_(m_fakePlayer.get(), &BackgroundPlayer::slotsChanged);

        for (int i = 0; i < 3; ++i) {
            QQuickWindow *w = open(window, "audience");
            QTRY_COMPARE(sinks.size(), before.size() + 2);
            QVERIFY(w->close());
            QTRY_COMPARE(sinks, before);
        }
        open(window, "audience");
        QTRY_COMPARE(sinks.size(), before.size() + 2);
        QCOMPARE(slots_.count(), 0);
        QCOMPARE(m_fakePlayer->showing().mediaAsset(), video);
        m_engine.reset();   // the app quits while the video plays
        QVERIFY(sinks.isEmpty());
    }

    // Theme mode's canvas and the rail's preview follow the shape of the stage's display when a layout has no
    // shape of its own (#437).
    void theStagesOtherViewsFollowItsDisplay()
    {
        QSettings settings;
        settings.setValue("outputs/stage-aspect", 1.25);
        settings.setValue("outputs/stage", "Unplugged");
        settings.setValue("outputs/stage-position", QPoint(5000, 0));
        QQuickWindow *window = liveOperatorWindow();
        const QString layout = visualis::builtInStageTemplateId().toString(QUuid::WithoutBraces);
        QQuickItem *theme = item(window, "themeView");
        auto *editor = theme->property("templateEditor").value<TemplateEditor *>();
        editor->select(layout);
        m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout")->choose(layout);
        QQuickItem *preview = nullptr;
        QTRY_VERIFY((preview = item(window, "stagePreviewLoader")->property("item").value<QQuickItem *>()));
        QTRY_COMPARE(editor->canvasAspect(), 1.25);
        QCOMPARE(preview->property("layoutAspect").toDouble(), 1.25);

        for (const QVariant &d : outputs()->displays()) {
            if (d.toMap().value("label").toString().startsWith("Fake C"))
                outputs()->assign("stage", d.toMap().value("ref").toString());
        }
        QTRY_COMPARE(editor->canvasAspect(), 1000.0 / 700.0);
        QCOMPARE(preview->property("layoutAspect").toDouble(), 1000.0 / 700.0);
    }

private:
    OutputController *outputs() const
    {
        return m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    }

    static QQuickWindow *displaysPage(QQuickWindow *window)
    {
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Displays"));
        if (!QTest::qWaitFor([settings] { return findItem(settings->contentItem(), "displaysPane")->isVisible(); }))
            qFatal("the Displays page didn't open");
        return settings;
    }

    // The window for the output `role`, open or not.
    static QQuickWindow *inWindow(QQuickWindow *window, const QString &role)
    {
        auto *found = window->findChild<QQuickWindow *>(role + "InWindow");
        if (!found)
            qFatal("no window for %s", qPrintable(role));
        return found;
    }

    // Opens the output's window with its button on the Displays page. The page may be closed.
    static QQuickWindow *open(QQuickWindow *window, const QString &role)
    {
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QMetaObject::invokeMethod(findItem(settings->contentItem(), role + "InWindowButton"), "clicked");
        QQuickWindow *shown = inWindow(window, role);
        if (!QTest::qWaitForWindowActive(shown))
            qFatal("the window for %s didn't open", qPrintable(role));
        return shown;
    }

    std::unique_ptr<BackgroundPlayer> m_fakePlayer;   // in place of the engine's own, when a test sets it
};

QTEST_MAIN(OutputInWindowTest)
#include "tst_outputinwindow.moc"
