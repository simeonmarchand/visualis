#include "background/backgroundplayer.h"
#include "background/backgroundsource.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/commands.h"
#include "live/livestate.h"
#include "live/recovery.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"
#include "output/testpatternitem.h"

#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

// Makes a library song with these slides.
LiveItem songOf(const QStringList &slides)
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy to the World";   // public domain
    s.groups = {Group{QUuid::createUuid(), "Verse", "#0078cc", slides}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id}, {}}};
    return liveSong(s, {}, templateSet({}), {});
}

LiveItem song() { return songOf({"Joy to the world", "Let earth receive her King"}); }
LiveItem blankSlide() { return songOf({""}); }

// A 2-minute video that decodes nothing.
class FakeVideo : public BackgroundSource
{
public:
    void load(const QString &) override { QMetaObject::invokeMethod(this, &BackgroundSource::ready, Qt::QueuedConnection); }
    void stop() override {}
    qint64 position() const override { return 0; }
    qint64 duration() const override { return 120'000; }
};

// Sets the outputs as they are at launch. The operator is on Fake A, the audience is on Fake B, the
// stage is on Fake C, and the livestream has no display.
struct Room
{
    QQuickWindow operatorWindow;
    QQuickWindow audience;
    QQuickWindow stage;
    QQuickWindow livestream;
    OutputController outputs;
    LiveState live;
    LivestreamLook look;
    BackgroundPlayer player{&live, [](MediaAsset::Kind) { return std::make_unique<FakeVideo>(); }};
    QTemporaryDir library;
    SongLibrary songs;
    TemplateLibrary templates{&songs};
    StageLayout layout{&templates};   // draws Default until setStageBoxes
    TestPattern pattern{&outputs, &live, &layout, &look, &player};

    Room()
    {
        operatorWindow.setScreen(QGuiApplication::screens().constFirst());
        outputs.setOperatorWindow(&operatorWindow);
        outputs.addOutput("audience", &audience);
        outputs.addOutput("stage", &stage);
        outputs.addOutput("livestream", &livestream);
    }

    // Puts a stage template on the stage with only these boxes.
    void setStageBoxes(const QList<RegionSource> &sources)
    {
        if (!songs.library() && !songs.openLibrary(library.path()))
            qFatal("library didn't open");
        Template t;
        t.name = "Boxes";
        t.kind = TemplateKind::Stage;
        for (const RegionSource source : sources) {
            t.regions << newStageRegion(source);
            if (source == RegionSource::FixedText)
                t.regions.last().text = "Welcome";
        }
        if (const TemplateStore::Result r = templates.save(t); !r.ok)
            qFatal("%s", qPrintable(r.error));
        layout.choose(t.id.toString(QUuid::WithoutBraces));
    }
    bool stageAsks() const { return !pattern.question(TestPattern::White, "stage").isEmpty(); }

    // Moves the stage's display to the livestream.
    void putTheLivestreamOnADisplay()
    {
        outputs.assign("livestream", outputs.displays().constLast().toMap().value("ref").toString());
    }
};

QImage drawn(TestPattern::Kind kind, QSize size = {1920, 1080}, const QString &output = {}, const QString &display = {})
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(QColor("#123456"));   // no pattern uses it, so an undrawn pixel shows
    QPainter painter(&image);
    drawTestPattern(&painter, size, kind, output, display);
    return image;
}

QString at(const QImage &image, int x, int y) { return image.pixelColor(x, y).name(); }

} // namespace

// Tests the test pattern's rules (#426), then the pixels of each pattern. It runs on three offscreen
// displays, as tst_outputdisplays does. tst_outputs checks that the output windows draw the pattern.
class TestPatternTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QCOMPARE(QGuiApplication::screens().size(), 3); }
    void init() { QSettings().clear(); }

    void aPatternCoversOneOutputOrAll()
    {
        Room room;
        QCOMPARE(room.pattern.kind(), TestPattern::None);
        QVERIFY(room.pattern.coveredRoles().isEmpty());

        QSignalSpy changed(&room.pattern, &TestPattern::changed);
        room.pattern.choose(TestPattern::ColorBars, "stage");
        QCOMPARE(changed.count(), 1);
        QCOMPARE(room.pattern.kind(), TestPattern::ColorBars);
        QCOMPARE(room.pattern.coveredRoles(), QStringList{"stage"});

        room.pattern.choose(TestPattern::White, "");
        QCOMPARE(room.pattern.kind(), TestPattern::White);
        QCOMPARE(room.pattern.coveredRoles(), QStringList({"audience", "stage", "livestream"}));
    }

    // None and Stop both end the pattern. The output choice stays for the next pattern.
    void aPatternEndsWhenTheOperatorEndsIt()
    {
        Room room;
        room.pattern.choose(TestPattern::White, "stage");
        room.pattern.choose(TestPattern::None, "stage");
        QCOMPARE(room.pattern.kind(), TestPattern::None);
        QVERIFY(room.pattern.coveredRoles().isEmpty());

        room.pattern.choose(TestPattern::White, "stage");
        room.pattern.stop();
        QCOMPARE(room.pattern.kind(), TestPattern::None);
        QCOMPARE(room.pattern.role(), QStringLiteral("stage"));

        QSignalSpy changed(&room.pattern, &TestPattern::changed);
        room.pattern.stop();
        QCOMPARE(changed.count(), 0);
    }

    void aPatternOrOutputThatDoesntExistIsRefused()
    {
        Room room;
        room.pattern.choose(TestPattern::White, "stage");
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("no test pattern"));
        room.pattern.choose(TestPattern::Kind(99), "stage");
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("no output"));
        room.pattern.choose(TestPattern::Identify, "lobby");
        QCOMPARE(room.pattern.kind(), TestPattern::White);
        QCOMPARE(room.pattern.role(), QStringLiteral("stage"));
    }

    // A slide going live ends the pattern on any output. Every other change to the live state, except
    // Clear All, leaves it up.
    void aSlideGoingLiveEndsIt()
    {
        Room room;
        room.live.show(song(), 0);
        room.pattern.choose(TestPattern::FocusGrid, "stage");
        room.live.pickBackground("#112233");
        room.live.setLogo(QUuid::createUuid());
        for (const char *command : {"black", "logo", "clear_text", "clear_lower_third", "clear_background"})
            QVERIFY2(runCommand(room.live, command), command);
        QCOMPARE(room.pattern.kind(), TestPattern::FocusGrid);
        QVERIFY(room.live.next());
        QCOMPARE(room.pattern.kind(), TestPattern::None);
    }

    // Clear All is the panic action, so it ends the pattern even with nothing live under it.
    void clearAllEndsIt()
    {
        Room room;
        room.live.show(song(), 0);
        room.pattern.choose(TestPattern::White, "");
        QVERIFY(runCommand(room.live, "clear_all"));
        QCOMPARE(room.pattern.kind(), TestPattern::None);
        room.pattern.choose(TestPattern::White, "");
        QVERIFY(runCommand(room.live, "clear_all"));
        QCOMPARE(room.pattern.kind(), TestPattern::None);
    }

    // An output that's off or has no display doesn't show the pattern, and the app tells the operator.
    void theStatusSaysWhereThePatternIsUp()
    {
        Room room;
        QCOMPARE(room.pattern.status(), QString());
        room.pattern.choose(TestPattern::ColorBars, "");
        QCOMPARE(room.pattern.shownOn(), QStringList({"audience", "stage"}));
        QCOMPARE(room.pattern.status(), QStringLiteral("The Color bars test pattern is up on Audience and Stage."));

        QSignalSpy changed(&room.pattern, &TestPattern::changed);
        room.outputs.setTurnedOff("stage", true);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(room.pattern.status(), QStringLiteral("The Color bars test pattern is up on Audience."));

        // Reports the display as gone, because the offscreen platform can't unplug one.
        emit qGuiApp->screenRemoved(room.audience.screen());
        QVERIFY(changed.count() > 1);
        QCOMPARE(room.pattern.shownOn(), QStringList());
        QCOMPARE(room.pattern.status(),
                 QStringLiteral("The Color bars test pattern is on, but no output it's for is showing."));
    }

    // During a service, the app asks the operator before a pattern hides what's live.
    void aLiveOutputAsksFirst()
    {
        Room room;
        QCOMPARE(room.pattern.question(TestPattern::White, ""), QString());   // nothing is live
        room.live.show(song(), 0);
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"),
                 QStringLiteral("The audience will see the pattern instead of what's on now."));
        QCOMPARE(room.pattern.question(TestPattern::White, "stage"),
                 QStringLiteral("The stage will see the pattern instead of what's on now."));
        QCOMPARE(room.pattern.question(TestPattern::White, ""),
                 QStringLiteral("The audience and stage will see the pattern instead of what's on now."));
        QCOMPARE(room.pattern.question(TestPattern::None, ""), QString());
        QCOMPARE(room.pattern.kind(), TestPattern::None);   // asking puts nothing up
    }

    void anOutputThatShowsNothingLiveDoesntAsk()
    {
        Room room;
        room.live.show(song(), 0);
        QCOMPARE(room.pattern.question(TestPattern::White, "livestream"), QString());   // no display
        room.outputs.setTurnedOff("audience", true);
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"), QString());
        room.outputs.setTurnedOff("audience", false);
        room.live.goToBlack();
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"), QString());
        room.live.clearAll();
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"), QString());
        room.live.show(blankSlide(), 0);   // such as an intro, with no background
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"), QString());
    }

    // The stage keeps the slide's text through black and Clear All, with the title, the notes and the
    // next slide. The text is dimmed after it's cleared.
    void theStageAsksWhileItHasASlide()
    {
        Room room;
        room.live.show(song(), 0);
        for (const char *command : {"black", "clear_text", "clear_all"}) {
            QVERIFY2(runCommand(room.live, command), command);
            QVERIFY2(!room.pattern.question(TestPattern::White, "stage").isEmpty(), command);
        }
    }

    // The stage draws only its template's boxes. A clock or fixed text isn't live.
    void theStageAsksOnlyForWhatItsTemplateDraws()
    {
        const StageMessage wrapUp{.id = QUuid::createUuid(), .text = "Wrap up"};
        const StageTimer sermon{.id = QUuid::createUuid(), .name = "Sermon"};
        Room room;
        room.live.stageMessage()->setSaved({wrapUp});
        room.live.stageTimer()->setSaved({sermon});
        const auto asksFor = [&room](RegionSource box) {
            room.setStageBoxes({box});
            return room.stageAsks();
        };

        QVERIFY(room.live.stageMessage()->show(wrapUp.id));
        QVERIFY(asksFor(RegionSource::Message));
        QVERIFY(!asksFor(RegionSource::Timer));
        room.live.stageMessage()->clear();
        QVERIFY(room.live.stageTimer()->start(sermon.id));
        QVERIFY(asksFor(RegionSource::Timer));
        QVERIFY(!asksFor(RegionSource::Message));
        QVERIFY(room.live.stageTimer()->clear());

        room.live.show(song(), 0);
        QVERIFY(!asksFor(RegionSource::Clock));
        QVERIFY(!asksFor(RegionSource::FixedText));
        for (const RegionSource box : {RegionSource::CurrentSlide, RegionSource::CurrentSlideImage, RegionSource::NextSlide,
                                       RegionSource::NextSlideImage, RegionSource::ItemTitle, RegionSource::GroupName})
            QVERIFY2(asksFor(box), qPrintable(regionSourceName(box)));
        QVERIFY(!asksFor(RegionSource::Notes));   // the slide has none
        QVERIFY(!asksFor(RegionSource::NextSlideNotes));
        room.live.clearText();
        QVERIFY(asksFor(RegionSource::CurrentSlide));   // dimmed
        room.live.show(blankSlide(), 0);
        QVERIFY(!asksFor(RegionSource::CurrentSlide));
    }

    // The stage times a service's item (#562), but not a song from the library.
    void theStageAsksForAnItemsTime()
    {
        Room room;
        room.setStageBoxes({RegionSource::Clock, RegionSource::ItemTime});
        room.live.show(song(), 0);
        QVERIFY(!room.stageAsks());
        const Song s = song().song;
        const ServiceItem item{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = s.title, .ref = s.id};
        room.live.setService(QUuid::createUuid(), {liveItem(item, s, templateSet({}), {})});
        QVERIFY(room.live.goToItem(0));
        QVERIFY(room.stageAsks());
        room.setStageBoxes({RegionSource::Clock});
        QVERIFY(!room.stageAsks());
    }

    // The mirror draws what the audience output does, so it needs no slide, and it's black while the
    // audience output is off.
    void theStageAsksForItsAudienceMirror()
    {
        Room room;
        room.setStageBoxes({RegionSource::AudienceOutput});
        room.live.pickBackground("#112233");
        QVERIFY(room.stageAsks());
        room.live.goToBlack();
        QVERIFY(!room.stageAsks());
        room.live.goToBlack();
        room.outputs.setTurnedOff("audience", true);
        QVERIFY(!room.stageAsks());
        room.outputs.setTurnedOff("audience", false);
        room.live.clearBackground();
        QVERIFY(!room.stageAsks());
    }

    // A countdown video before the service has no slide, but the stage shows its time left.
    void theStageAsksForAVideosTimeLeft()
    {
        Room room;
        room.live.setMediaCheck([](const QUuid &) {
            return MediaCheck{.status = MediaStatus::Ok, .path = "/synthetic/countdown.mp4", .kind = MediaAsset::Kind::Video};
        });
        room.setStageBoxes({RegionSource::VideoTimeLeft});
        const QUuid video = QUuid::createUuid();
        QVERIFY(room.live.setBackground(BackgroundRef::media(video), {}));
        QTRY_COMPARE(room.player.showing().mediaAsset(), video);
        QVERIFY(!room.stageAsks());   // it loops, so it has no end to count to
        room.player.setAtEnd(video, MediaAsset::AtEnd::Hold);
        QTRY_VERIFY(!room.player.timeLeft().isEmpty());
        QVERIFY(room.stageAsks());
        room.setStageBoxes({RegionSource::Clock});
        QVERIFY(!room.stageAsks());
    }

    // After the text is cleared, the background is still up.
    void theAudienceAsksForABackgroundUnderClearedText()
    {
        Room room;
        room.live.show(song(), 0);
        room.live.pickBackground("#112233");
        room.live.clearText();
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"),
                 QStringLiteral("The audience will see the pattern instead of what's on now."));
        room.live.clearBackground();
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"), QString());
    }

    // The logo, a background, or a stage message can be live without a slide.
    void whatIsLiveWithoutASlideAsksToo()
    {
        const QString what = QStringLiteral(" will see the pattern instead of what's on now.");
        Room room;
        room.live.pickBackground("#112233");
        QCOMPARE(room.pattern.question(TestPattern::White, ""), "The audience" + what);
        room.live.clearBackground();
        QCOMPARE(room.pattern.question(TestPattern::White, ""), QString());
        room.live.setLogo(QUuid::createUuid());
        QVERIFY(room.live.goToLogo());
        QCOMPARE(room.pattern.question(TestPattern::White, ""), QString());   // with no file, it shows black
        room.live.setMediaCheck([](const QUuid &) { return MediaCheck{.status = MediaStatus::Ok, .path = "/synthetic/logo.png"}; });
        room.live.recheckLogo();
        QCOMPARE(room.pattern.question(TestPattern::White, ""), "The audience" + what);
        room.live.clearAll();

        const StageMessage wrapUp{.id = QUuid::createUuid(), .text = "Wrap up"};
        room.live.stageMessage()->setSaved({wrapUp});
        QVERIFY(room.live.stageMessage()->show(wrapUp.id));
        QCOMPARE(room.pattern.question(TestPattern::White, ""), "The stage" + what);
    }

    // The stream has the slide's text only if the church shows it there (#386).
    void theLivestreamAsksOnlyWhenItShowsTheText()
    {
        Room room;
        room.putTheLivestreamOnADisplay();
        room.live.show(song(), 0);
        QCOMPARE(room.pattern.question(TestPattern::White, "livestream"),
                 QStringLiteral("The livestream will see the pattern instead of what's on now."));
        room.live.goToBlack();
        QCOMPARE(room.pattern.question(TestPattern::White, "livestream"), QString());
        room.live.goToBlack();
        room.look.setShowsLyrics(false);
        QCOMPARE(room.pattern.question(TestPattern::White, "livestream"), QString());
    }

    // The stream doesn't draw a background or the picture of a presentation slide (#345).
    void theLivestreamDoesntAskForAPicture()
    {
        Room room;
        room.putTheLivestreamOnADisplay();
        LiveItem picture = blankSlide();
        picture.slides[0].content->image = "/slide.png";
        room.live.show(picture, 0);
        room.live.pickBackground("#112233");
        QCOMPARE(room.pattern.question(TestPattern::White, "livestream"), QString());
        room.live.clearBackground();
        QVERIFY(!room.pattern.question(TestPattern::White, "audience").isEmpty());   // it draws the picture
    }

    // The app asks about a lower third on the outputs it's routed to (#387), whatever the stream's
    // text setting is.
    void aLowerThirdAsksWhereItShows()
    {
        Room room;
        room.putTheLivestreamOnADisplay();
        room.look.setShowsLyrics(false);
        LiveItem item = song();
        for (LiveSlide &s : item.slides) {
            s.lowerThird = std::exchange(s.content, std::nullopt);
            s.lowerThird->route = LowerThirdRoute::Livestream;
        }
        room.live.show(item, 0);
        QVERIFY(!room.pattern.question(TestPattern::White, "livestream").isEmpty());
        QCOMPARE(room.pattern.question(TestPattern::White, "audience"), QString());
        room.live.clearLowerThird();
        QCOMPARE(room.pattern.question(TestPattern::White, "livestream"), QString());
    }

    // The operator already said yes for this output, so another pattern on it needs no question.
    void anOutputAlreadyCoveredDoesntAskAgain()
    {
        Room room;
        room.live.show(song(), 0);
        room.pattern.choose(TestPattern::White, "audience");
        QCOMPARE(room.pattern.question(TestPattern::ColorBars, "audience"), QString());
        QCOMPARE(room.pattern.question(TestPattern::ColorBars, ""),
                 QStringLiteral("The stage will see the pattern instead of what's on now."));
    }

    // The live state, the crash journal and the settings don't store the pattern, so a relaunch never
    // brings one back.
    void aPatternChangesNothingElseAndIsntSaved()
    {
        QTemporaryDir dir;
        const QString journal = dir.filePath("live-journal.json");
        const auto read = [&journal] {
            QFile file(journal);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        Room room;
        Recovery recovery;
        recovery.start(journal, &room.live);
        room.live.show(song(), 1);
        const QByteArray before = read();
        QVERIFY(!before.isEmpty());
        const QStringList settings = QSettings().allKeys();
        QSignalSpy live(&room.live, &LiveState::changed);
        QSignalSpy placement(&room.outputs, &OutputController::placementChanged);
        QSignalSpy off(&room.outputs, &OutputController::turnedOffChanged);

        room.pattern.choose(TestPattern::White, "");
        QCOMPARE(read(), before);
        QCOMPARE(QSettings().allKeys(), settings);
        room.pattern.stop();
        QCOMPARE(read(), before);
        QCOMPARE(live.count() + placement.count() + off.count(), 0);
        QCOMPARE(room.live.slideIndex(), 1);
    }

    void theChoicesStartWithNone()
    {
        Room room;
        QStringList names;
        for (const QVariant &k : room.pattern.kinds())
            names << k.toMap().value("name").toString();
        QCOMPARE(names, QStringList({"None", "Identify", "Focus grid", "Color bars", "Gray steps", "White"}));
        QCOMPARE(room.pattern.kinds().at(3).toMap().value("kind").toInt(), int(TestPattern::ColorBars));
    }

    void colorBarsAreTheFullColors()
    {
        const QImage bars = drawn(TestPattern::ColorBars);
        const QStringList colors{"#ffffff", "#ffff00", "#00ffff", "#00ff00", "#ff00ff", "#ff0000", "#0000ff", "#000000"};
        for (int i = 0; i < colors.size(); ++i) {
            for (const int y : {0, 1079}) {
                QCOMPARE(at(bars, 240 * i, y), colors[i]);   // each bar is 240 px wide
                QCOMPARE(at(bars, 240 * i + 239, y), colors[i]);
            }
        }
    }

    // 1366 px doesn't divide evenly into 8 bars or 11 steps. The pattern must still fill every column.
    void barsAndStepsReachBothEdgesOfAnyDisplay()
    {
        for (const TestPattern::Kind kind : {TestPattern::ColorBars, TestPattern::GraySteps}) {
            const QImage image = drawn(kind, {1366, 768});
            for (int x = 0; x < 1366; ++x)
                QVERIFY2(at(image, x, 10) != "#123456", qPrintable(QStringLiteral("column %1").arg(x)));
        }
    }

    // There are 11 steps from black to white, 10% apart.
    void grayStepsGoFromBlackToWhite()
    {
        const QImage steps = drawn(TestPattern::GraySteps, {2200, 1080});
        const QStringList grays{"#000000", "#1a1a1a", "#333333", "#4d4d4d", "#666666", "#808080",
                                "#999999", "#b3b3b3", "#cccccc", "#e6e6e6", "#ffffff"};
        for (int i = 0; i < grays.size(); ++i)
            QCOMPARE(at(steps, 200 * i + 100, 100), grays[i]);
    }

    void whiteIsWhiteEverywhere()
    {
        QImage white(1920, 1080, QImage::Format_RGB32);
        white.fill(Qt::white);
        QCOMPARE(drawn(TestPattern::White), white);
    }

    // The grid's lines are 1 px wide. Its outermost pixels are drawn, so a cropped edge is visible.
    void theFocusGridHasOnePixelLinesAndMarksTheEdges()
    {
        const QImage grid = drawn(TestPattern::FocusGrid);
        QCOMPARE(at(grid, 239, 570), QStringLiteral("#000000"));
        QCOMPARE(at(grid, 240, 570), QStringLiteral("#ffffff"));
        QCOMPARE(at(grid, 241, 570), QStringLiteral("#000000"));
        QCOMPARE(at(grid, 270, 599), QStringLiteral("#000000"));
        QCOMPARE(at(grid, 270, 600), QStringLiteral("#ffffff"));
        QCOMPARE(at(grid, 270, 601), QStringLiteral("#000000"));
        const QString mark = QStringLiteral("#ffff00");
        for (const int x : {0, 500, 960, 1919}) {
            QCOMPARE(at(grid, x, 0), mark);
            QCOMPARE(at(grid, x, 1079), mark);
        }
        for (const int y : {0, 300, 540, 1079}) {
            QCOMPARE(at(grid, 0, y), mark);
            QCOMPARE(at(grid, 1919, y), mark);
        }
        // The corner marks are thicker than the edge line.
        for (const QPoint p : {QPoint(4, 4), QPoint(1915, 4), QPoint(4, 1075), QPoint(1915, 1075)})
            QCOMPARE(at(grid, p.x(), p.y()), mark);
    }

    // The circle's width equals its height on every shape of display. A stretched image makes it an oval.
    void theFocusGridsCircleIsRound_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::newRow("16:9") << QSize(1920, 1080);
        QTest::newRow("5:4") << QSize(1280, 1024);
        QTest::newRow("portrait") << QSize(1080, 1920);
    }
    void theFocusGridsCircleIsRound()
    {
        QFETCH(QSize, size);
        const QImage grid = drawn(TestPattern::FocusGrid, size);
        // The circle is the only thing drawn in cyan. These are its outermost pixels in each direction:
        int left = size.width(), right = -1, top = size.height(), bottom = -1;
        for (int y = 0; y < size.height(); ++y) {
            for (int x = 0; x < size.width(); ++x) {
                if (grid.pixelColor(x, y) == QColor(Qt::cyan)) {
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
            }
        }
        QVERIFY(right > left);
        QVERIFY2(qAbs((right - left) - (bottom - top)) <= 2, qPrintable(QStringLiteral("%1 x %2").arg(right - left).arg(bottom - top)));
        QVERIFY(right - left > std::min(size.width(), size.height()) / 2);
        QVERIFY(left > 0 && top > 0);   // clear of the edges
    }

    // A long name shrinks to fit, so nothing is cut off.
    void identifyFitsItsTextInside()
    {
        const QImage plain = drawn(TestPattern::Identify, {1920, 1080}, "Audience", "W156F1");
        const QImage longName = drawn(TestPattern::Identify, {1920, 1080}, "Audience",
                                      "A projector with a very long name that wouldn't fit on one line at full size, hall 2");
        QVERIFY(plain != longName);
        QVERIFY(plain != drawn(TestPattern::Identify, {1920, 1080}, "Stage", "W156F1"));
        for (const QImage &image : {plain, longName}) {
            for (int y = 40; y < 1040; ++y) {
                for (const int x : {40, 1879})
                    QCOMPARE(at(image, x, y), QStringLiteral("#000000"));
            }
        }
    }

    // On a display scaled 2x, the item draws in the display's pixels, not in the scaled units.
    void theItemDrawsInTheDisplaysOwnPixels()
    {
        TestPatternItem item;
        item.setSize({960, 540});
        item.setProperty("kind", QVariant::fromValue(TestPattern::FocusGrid));
        QImage image(1920, 1080, QImage::Format_RGB32);
        QPainter painter(&image);
        painter.scale(2, 2);
        item.paint(&painter);
        painter.end();
        QCOMPARE(image, drawn(TestPattern::FocusGrid));
    }
};

QTEST_MAIN(TestPatternTest)
#include "tst_testpattern.moc"
