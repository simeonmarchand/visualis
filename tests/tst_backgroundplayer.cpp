#include "background/backgroundplayer.h"
#include "background/backgroundsource.h"
#include "live/livestate.h"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QElapsedTimer>
#include <QtTest>

#include <utility>

#include "exifjpeg.h"
#include "fakebackgroundsource.h"
#include "quickitems.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

const Transition kCut{TransitionKind::Cut, 600};
const Transition kFade{TransitionKind::Fade, 200};

QByteArray jpeg(const QImage &image)
{
    QByteArray out;
    QBuffer b(&out);
    b.open(QIODevice::WriteOnly);
    image.save(&b, "JPG", 90);
    return out;
}

QString write(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() ? path : QString();
}

} // namespace

// The background player (#98): plays the live background layer through two slots, each with a
// video and a still adapter. Fakes stand in for the adapters, so these run without a decoder.
class BackgroundPlayerTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_sources.clear();
        m_live = std::make_unique<LiveState>();
        m_live->setMediaCheck([this](const QUuid &id) {
            MediaCheck c;
            if (!m_media.contains(id)) {
                c.status = MediaStatus::Missing;
                c.message = QStringLiteral("\"x\" is missing from the media folder.");
                return c;
            }
            c.status = MediaStatus::Ok;
            c.atEnd = m_playOnce.contains(id) ? MediaAsset::AtEnd::Hold : MediaAsset::AtEnd::Loop;
            c.scaling = m_scaling.value(id, MediaAsset::Scaling::Default);
            c.kind = m_media[id].first;
            c.path = m_media[id].second;
            return c;
        });
        m_player = std::make_unique<BackgroundPlayer>(m_live.get(), [this](MediaAsset::Kind kind) {
            auto source = std::make_unique<FakeSource>(kind);
            m_sources << source.get();
            return std::unique_ptr<BackgroundSource>(std::move(source));
        });
        QCOMPARE(m_sources.size(), 4);   // a video and a still for each slot
    }

    // An output's sinks go to each slot's video, and come out of both when the output's view
    // goes away (#392). Stills take no sinks.
    void anOutputsSinksGoInAndComeOut()
    {
        QVideoSink a, b;
        m_player->addOutput(nullptr, &a, &b);
        const auto targetsOf = [this](MediaAsset::Kind kind) {
            QList<QList<QVideoSink *>> all;
            for (FakeSource *s : m_sources) {
                if (s->kind == kind)
                    all << s->targets;
            }
            return all;
        };
        QCOMPARE(targetsOf(MediaAsset::Kind::Video), (QList<QList<QVideoSink *>>{{&a}, {&b}}));
        m_player->removeOutput(&a, &b);
        QCOMPARE(targetsOf(MediaAsset::Kind::Video), (QList<QList<QVideoSink *>>{{}, {}}));
    }

    void cleanup()
    {
        m_player.reset();
        m_live.reset();
        m_media.clear();
        m_playOnce.clear();
        m_scaling.clear();
    }

    void switchesEachPairOfKinds_data()
    {
        QTest::addColumn<bool>("fromVideo");
        QTest::addColumn<bool>("toVideo");
        QTest::addColumn<bool>("fade");
        for (bool fade : {false, true}) {
            const char *how = fade ? "fade" : "cut";
            QTest::addRow("still to still, %s", how) << false << false << fade;
            QTest::addRow("still to video, %s", how) << false << true << fade;
            QTest::addRow("video to still, %s", how) << true << false << fade;
            QTest::addRow("video to video, %s", how) << true << true << fade;
        }
    }
    void switchesEachPairOfKinds()
    {
        QFETCH(bool, fromVideo);
        QFETCH(bool, toVideo);
        QFETCH(bool, fade);
        const QUuid a = add(fromVideo, "/media/a"), b = add(toVideo, "/media/b");
        show(a, kCut);
        QCOMPARE(running(), QStringList{"/media/a"});

        QVERIFY(m_live->setBackground(BackgroundRef::media(b), fade ? kFade : kCut));
        // The old one stays up while the new one loads: never black in between.
        QCOMPARE(running(), (QStringList{"/media/a", "/media/b"}));
        QCOMPARE(m_player->showing().mediaAsset(), a);
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        if (fade) {
            QCOMPARE(running(), (QStringList{"/media/a", "/media/b"}));   // both, while they overlap
            QTRY_COMPARE(running(), QStringList{"/media/b"});
        } else {
            QCOMPARE(running(), QStringList{"/media/b"});   // a cut from a silent video never overlaps
        }
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(back().opacity, 0.0);
        QCOMPARE(front().kind, toVideo ? QStringLiteral("video") : QStringLiteral("image"));
        QCOMPARE(back().kind, QStringLiteral("none"));
        QCOMPARE(runningVideos(), toVideo ? 1 : 0);   // a still stops the decoder
    }

    // ADR 0001, one decoder per background: two run only while a change overlaps them.
    void aVideoToVideoFadeRunsTwoDecodersThenOne()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Fade, 400}));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(runningVideos(), 2);
        QTRY_VERIFY(front().opacity > 0 && front().opacity < 1);   // partway, however slow the machine
        QCOMPARE(back().opacity, 1.0);   // the old one stays opaque beneath until the end
        QTRY_COMPARE(runningVideos(), 1);
        QCOMPARE(front().opacity, 1.0);
    }

    // #414: a dip from a cleared background never brings the cleared one back while it fades out.
    void aDipFromAClearedBackgroundKeepsItHidden()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Dip, 2000}));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());
        // Checks the first half, where the old one would show if it came back.
        QElapsedTimer waited;
        waited.start();
        while (front().opacity == 0 && waited.elapsed() < 10'000) {
            QCOMPARE(back().opacity, 0.0);
            QTest::qWait(20);
        }
        QVERIFY(front().opacity > 0);
    }

    // Fading to no background from a cleared one fades over black. The cleared one never comes
    // back to fade out.
    void aFadeToNothingFromAClearedBackgroundKeepsItHidden()
    {
        const QUuid a = add(false, "/media/a");
        show(a, kCut);
        m_live->clearBackground();
        QVERIFY(m_live->setBackground({}, Transition{TransitionKind::Fade, 1000}));
        QVERIFY(m_player->changing());
        QElapsedTimer waited;
        waited.start();
        while (m_player->changing() && waited.elapsed() < 10'000) {
            QCOMPARE(back().opacity, 0.0);
            QTest::qWait(20);
        }
        QVERIFY(!m_player->changing());
    }

    // #414: a new pick in the first half of a dip drops the background that hasn't shown yet
    // instead of finishing the dip, which would flash it while the next one loads. The old one
    // stays as faded as it was, and the next change starts from there.
    void aPickMidDipDropsTheUnseenBackground()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Dip, 4000}));
        sourceFor("/media/b")->becomeReady();
        QTRY_VERIFY(back().opacity < 1 && front().opacity == 0);   // a fading out, b not yet in
        const double faded = back().opacity;

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QVERIFY(!m_player->changing());
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(front().opacity, faded);
        QCOMPARE(running(), (QStringList{"/media/a", "/media/c"}));   // b is gone
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(running(), QStringList{"/media/c"});
    }

    // #414: Clear during a change, then a new pick: the cleared layer's background is the one
    // coming in, so it stays the layer's (hidden) background, and the one it was replacing never
    // comes back. If the new pick then fails, the layer goes back to the cleared one.
    void aClearMidChangeThenAPickKeepsTheClearedBackground_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("dip") << TransitionKind::Dip;    // in its first half: the new one unseen
        QTest::newRow("fade") << TransitionKind::Fade;  // partway: the new one partly shown
    }
    void aClearMidChangeThenAPickKeepsTheClearedBackground()
    {
        QFETCH(TransitionKind, kind);
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{kind, 4000}));
        sourceFor("/media/b")->becomeReady();
        if (kind == TransitionKind::Dip)
            QTRY_VERIFY(back().opacity < 1 && front().opacity == 0);
        else
            QTRY_VERIFY(front().opacity > 0);
        m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 0.0);
        QCOMPARE(back().opacity, 0.0);
        QVERIFY(!running().contains("/media/a"));

        sourceFor("/media/c")->fail("no frames");
        QCOMPARE(m_live->storedBackground().background.mediaAsset(), b);
        QVERIFY(m_live->storedBackground().cleared);
    }

    // #414: going back to the background that was fading out shows it fully again.
    void aPickBackMidDipShowsTheOldOneAgain()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Dip, 4000}));
        sourceFor("/media/b")->becomeReady();
        QTRY_VERIFY(back().opacity < 1 && front().opacity == 0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(a), kCut));
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(running(), QStringList{"/media/a"});
    }

    // #414: a push moves the new background in from the right while the old one leaves to the
    // left, side by side, both opaque.
    void aPushMovesTheNewInAsTheOldLeaves()
    {
        const QUuid a = add(false, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QCOMPARE(front().offset, 0.0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Push, 2000}));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QTRY_VERIFY(front().offset > 0 && front().offset < 1);
        const BackgroundSlot in = front(), out = back();
        QVERIFY(qAbs(out.offset - (in.offset - 1)) < 1e-9);   // the old one's right edge meets the new one's left
        QCOMPARE(in.opacity, 1.0);
        QCOMPARE(out.opacity, 1.0);
        QTRY_VERIFY(!m_player->changing());
        QCOMPARE(front().offset, 0.0);
        QCOMPARE(back().kind, QStringLiteral("none"));
    }

    void aFadeInterruptedByTheNextBackgroundEndsOnTheNewest()
    {
        const QUuid a = add(false, "/media/a"), b = add(true, "/media/b"), c = add(false, "/media/c");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Fade, 2000}));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());
        QTRY_VERIFY(front().opacity > 0);   // b partly shown: unseen, it would be dropped instead

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        // The fade went at once, so the one fading out is free for the newest.
        QVERIFY(!m_player->changing());
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(running(), (QStringList{"/media/b", "/media/c"}));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QCOMPARE(running(), QStringList{"/media/c"});
    }

    void aLoadOvertakenByTheNextBackgroundEndsOnTheNewest()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        FakeSource *slow = sourceFor("/media/b");   // a still decoding
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QCOMPARE(running(), (QStringList{"/media/a", "/media/c"}));
        slow->becomeReady();   // too late: it's been replaced
        QCOMPARE(m_player->showing().mediaAsset(), a);
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QCOMPARE(running(), QStringList{"/media/c"});
    }

    void goingBackToWhatsShowingCancelsTheLoad()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(m_live->setBackground(BackgroundRef::media(a), kCut));
        QCOMPARE(running(), QStringList{"/media/a"});
        QCOMPARE(sourceFor("/media/a")->loads, 1);
    }

    // The same asset set again (as each slide of a song with that background will) changes
    // nothing: the video isn't restarted.
    void theSameBackgroundAgainDoesNotRestartIt()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        m_live->show(liveSong(song(), {}, templateSet({}), {}), 0);
        for (int i = 0; i < 3; ++i) {
            QVERIFY(m_live->setBackground(BackgroundRef::media(a), kFade));
            m_live->next();
        }
        QCOMPARE(sourceFor("/media/a")->loads, 1);
        QCOMPARE(running(), QStringList{"/media/a"});
    }

    // #99: stepping through a song, whether its slides carry no background or the one that's
    // up, never restarts the video.
    void steppingASongNeverRestartsTheVideo()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        m_live->show(liveSong(song(), {}, templateSet({}), {}), 0);
        while (m_live->next()) {}
        Song own = song();
        own.defaultBackground = BackgroundRef::media(a);
        m_live->show(liveSong(own, {}, templateSet({}), {}), 0);
        while (m_live->next()) {}
        QCOMPARE(sourceFor("/media/a")->loads, 1);
        QCOMPARE(running(), QStringList{"/media/a"});
    }

    // #414: a pick that fails while the operator's transition is set puts the old background
    // back with its own transition, not the operator's, so Template brings that back and the
    // journal records it.
    void aFailedPickKeepsTheLayersOwnTransition()
    {
        const QUuid a = add(false, "/media/a"), b = add(true, "/media/b");
        m_live->setOperatorTransition(LiveState::Layer::Background, Transition{TransitionKind::Dip, 300});
        show(a, kCut);   // drawn with the operator's dip; the layer's own is the cut
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->fail("no frames");
        QCOMPARE(m_live->storedBackground().background.mediaAsset(), a);
        m_live->setOperatorTransition(LiveState::Layer::Background, std::nullopt);
        QCOMPARE(m_live->storedBackground().transition, kCut);
        QCOMPARE(m_live->background().transition, kCut);
    }

    void aBackgroundThatCantDecodeKeepsTheOldOneAndSaysWhy()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->fail("the image is damaged");
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(running(), QStringList{"/media/a"});
        QCOMPARE(front().opacity, 1.0);
        // The layer says what the outputs show, and why the other isn't.
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY2(m_live->backgroundAlert().contains("the image is damaged"), qPrintable(m_live->backgroundAlert()));

        // Asking again tries again.
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(running(), (QStringList{"/media/a", "/media/b"}));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QVERIFY(m_live->backgroundAlert().isEmpty());
    }

    // #126 review: picking another background while one is cleared mustn't bring the cleared
    // one back while the new one loads.
    void aNewBackgroundOverAClearedOneDoesNotShowTheOldOne()
    {
        const QUuid a = add(false, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        m_live->clearBackground();
        QCOMPARE(m_player->opacity(), 0.0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);   // nothing of A shows
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(m_player->opacity(), 1.0);
    }

    void aFailedPickOverAClearedOneGoesBackToShowingTheOldOne()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->fail("damaged");
        // Back to A as it was: cleared. The operator never asked for A back on air.
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->backgroundCleared());
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);
        QTRY_COMPARE(m_player->opacity(), 0.0);
        m_live->showBackground();   // asked for now
        QCOMPARE(m_player->opacity(), 1.0);
        QCOMPARE(front().opacity, 1.0);
    }

    // Clear while a pick is still loading, then the pick fails: the old one comes back cleared, as
    // the operator left the layer. It mustn't come back on air.
    void aClearWhileAPickLoadsStaysClearedIfThePickFails()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));   // loading
        m_live->clearBackground();
        sourceFor("/media/b")->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->backgroundCleared());
        QTRY_COMPARE(m_player->opacity(), 0.0);
        m_live->showBackground();   // asked for now
        QCOMPARE(m_player->opacity(), 1.0);
        QCOMPARE(front().opacity, 1.0);
    }

    // #605: picking the loading background again after a clear still counts as a pick. Nothing shows until
    // that background is ready. If it fails to load, the cleared background stays cleared.
    void aSecondPickOfTheLoadingOneKeepsTheOldOneCleared_data()
    {
        QTest::addColumn<bool>("clearedBefore");   // A was cleared before the first pick too
        QTest::addColumn<bool>("loads");
        QTest::newRow("cleared during the load, then it loads") << false << true;
        QTest::newRow("cleared during the load, then it fails") << false << false;
        QTest::newRow("cleared before and during, then it loads") << true << true;
        QTest::newRow("cleared before and during, then it fails") << true << false;
    }
    void aSecondPickOfTheLoadingOneKeepsTheOldOneCleared()
    {
        QFETCH(bool, clearedBefore);
        QFETCH(bool, loads);
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        if (clearedBefore)
            m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        FakeSource *loading = sourceFor("/media/b");
        const int loadsBefore = loading->loads;
        m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);   // nothing of A shows
        QCOMPARE(m_player->status(), QStringLiteral("Loading"));
        QCOMPARE(loading->loads, loadsBefore);   // the load goes on
        if (loads) {
            loading->becomeReady();
            QCOMPARE(m_player->showing().mediaAsset(), b);
            QCOMPARE(front().opacity, 1.0);
            QCOMPARE(m_player->opacity(), 1.0);
            return;
        }
        loading->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->backgroundCleared());
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);
        m_live->showBackground();   // asked for now
        QCOMPARE(m_player->opacity(), 1.0);
        QCOMPARE(front().opacity, 1.0);
    }

    // #605: Show Background while a pick loads brings back the background that was on screen, even after
    // a second pick.
    void aShowWhileAPickLoadsBringsTheOldOneBack_data()
    {
        QTest::addColumn<bool>("fades");   // fade_background instead of Show Background
        QTest::addColumn<bool>("pickedAgain");
        QTest::newRow("show") << false << false;
        QTest::newRow("fade") << true << false;
        QTest::newRow("show after a second pick") << false << true;
        QTest::newRow("fade after a second pick") << true << true;
    }
    void aShowWhileAPickLoadsBringsTheOldOneBack()
    {
        QFETCH(bool, fades);
        QFETCH(bool, pickedAgain);
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        m_live->clearBackground();
        if (pickedAgain) {
            QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
            m_live->clearBackground();
        }
        if (fades)
            QVERIFY(m_live->fadeBackground());
        else
            m_live->showBackground();
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(front().opacity, 1.0);
        QTRY_COMPARE(m_player->opacity(), 1.0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));   // not cleared: A stays up
        QCOMPARE(front().opacity, 1.0);
        sourceFor("/media/b")->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(!m_live->backgroundCleared());
    }

    // #605: a Show from before the clear doesn't count. A macro can pick another background and then the
    // loading one again in one step. That still counts as a pick.
    void anEarlierShowDoesNotBringTheOldOneBack_data()
    {
        QTest::addColumn<int>("picksSince");   // backgrounds shown between the Show and the load
        QTest::addColumn<bool>("asMacro");
        QTest::newRow("just before, as a macro") << 0 << true;
        QTest::newRow("just before, one by one") << 0 << false;
        QTest::newRow("several picks ago, as a macro") << 3 << true;
        QTest::newRow("several picks ago, one by one") << 3 << false;
    }
    void anEarlierShowDoesNotBringTheOldOneBack()
    {
        QFETCH(int, picksSince);
        QFETCH(bool, asMacro);
        QUuid onScreen = add(false, "/media/a");
        const QUuid b = add(false, "/media/b"), c = add(false, "/media/c");
        show(onScreen, kCut);
        m_live->clearBackground();
        m_live->showBackground();
        for (int i = 0; i < picksSince; ++i) {
            onScreen = add(false, QStringLiteral("/media/since%1").arg(i));
            show(onScreen, kCut);
        }
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        m_live->clearBackground();
        {
            std::optional<LiveState::Batch> batch;
            if (asMacro)
                batch.emplace(*m_live);
            QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
            QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        }
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);
        sourceFor("/media/b")->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), onScreen);
        QVERIFY(m_live->backgroundCleared());
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);
    }

    // #605: if a macro clears everything and then shows the background again, the one on screen stays up,
    // even if the loading background fails. Running the commands one by one gives the same result.
    void aClearThenAShowInOneGoKeepsTheOldOneUpIfTheLoadFails()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        {
            LiveState::Batch batch(*m_live);
            m_live->clearAll();
            m_live->showBackground();
        }
        sourceFor("/media/b")->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(!m_live->backgroundCleared());
        QCOMPARE(m_player->opacity(), 1.0);
        QCOMPARE(front().opacity, 1.0);
    }

    // #605, #537: a second pick lets the cleared layer's sound fade out, as a first pick does. This is
    // true whether the picked file is loading or is waiting for an earlier cut's sound.
    void aSecondPickLetsTheClearedSoundFadeOut_data()
    {
        QTest::addColumn<bool>("waits");
        QTest::newRow("loading") << false;
        QTest::newRow("waiting to load") << true;
    }
    void aSecondPickLetsTheClearedSoundFadeOut()
    {
        QFETCH(bool, waits);
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b"), c = add(false, "/media/c");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *heard = sourceFor("/media/a");
        if (waits) {
            QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
            sourceFor("/media/c")->becomeReady();
            QVERIFY(m_player->changing());
        }
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(sourceFor("/media/b") == nullptr, waits);
        m_live->clearBackground();
        const double before = heard->volume;
        QVERIFY(before > 0);
        heard->volumes.clear();

        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(heard->volume, before);
        QElapsedTimer waited;
        waited.start();
        while (!sourceFor("/media/b")) {   // waits for the sound
            QVERIFY(waited.elapsed() < 5000);
            QVERIFY(front().opacity == 0 || m_player->opacity() == 0);
            QTest::qWait(10);
        }
        QCOMPARE(heard->volume, 0.0);
        for (qsizetype i = 1; i < heard->volumes.size(); ++i)
            QVERIFY2(heard->volumes[i] <= heard->volumes[i - 1],
                     qPrintable(QStringLiteral("%1 after %2").arg(heard->volumes[i]).arg(heard->volumes[i - 1])));
        QVERIFY(front().opacity == 0 || m_player->opacity() == 0);
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(m_player->opacity(), 1.0);
    }

    // #605, #537: Show Background while a pick waits for the cleared layer's sound also brings back the
    // background that was on screen. It comes back once that sound is silent.
    void aShowWhileAPickWaitsForTheSoundBringsTheOldOneBack_data()
    {
        QTest::addColumn<bool>("loads");
        QTest::newRow("then it loads") << true;
        QTest::newRow("then it fails") << false;
    }
    void aShowWhileAPickWaitsForTheSoundBringsTheOldOneBack()
    {
        QFETCH(bool, loads);
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b");
        m_playOnce << a;
        show(a, kCut);
        m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(!sourceFor("/media/b"));   // waits
        m_live->clearBackground();
        m_live->showBackground();
        QTRY_VERIFY(sourceFor("/media/b"));
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(m_player->opacity(), 1.0);
        QTRY_COMPARE(sourceFor("/media/a")->volume, 1.0);
        if (loads) {
            sourceFor("/media/b")->becomeReady();
            QCOMPARE(m_player->showing().mediaAsset(), b);
            QCOMPARE(m_player->opacity(), 1.0);
            return;
        }
        sourceFor("/media/b")->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(!m_live->backgroundCleared());
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(m_player->opacity(), 1.0);
    }

    // #605: a background that became ready while the layer was cleared is changing in unseen. Picking it
    // again ends that change, so nothing of the old background shows.
    void aSecondPickDuringTheUnseenChangeDoesNotShowTheOldOne_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("fade") << TransitionKind::Fade;
        QTest::newRow("push") << TransitionKind::Push;
        QTest::newRow("dip") << TransitionKind::Dip;
    }
    void aSecondPickDuringTheUnseenChangeDoesNotShowTheOldOne()
    {
        QFETCH(TransitionKind, kind);
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        const Transition slow{kind, 10'000};
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), slow));
        m_live->clearBackground();
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), slow));
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(front().offset, 0.0);
        QCOMPARE(back().opacity, 0.0);
        QCOMPARE(running(), QStringList{"/media/b"});
    }

    // #605, #537: when a video is heard in that change, the picture still jumps to the end, but the sound
    // ramps there from its level.
    void aSecondPickDuringTheUnseenChangeRampsTheSound_data()
    {
        QTest::addColumn<bool>("oldHeard");   // or the new one is
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("the old one, fade") << true << TransitionKind::Fade;
        QTest::newRow("the old one, push") << true << TransitionKind::Push;
        QTest::newRow("the old one, dip") << true << TransitionKind::Dip;
        QTest::newRow("the new one, fade") << false << TransitionKind::Fade;
        QTest::newRow("the new one, push") << false << TransitionKind::Push;
    }
    void aSecondPickDuringTheUnseenChangeRampsTheSound()
    {
        QFETCH(bool, oldHeard);
        QFETCH(TransitionKind, kind);
        const QUuid a = add(oldHeard, "/media/a"), b = add(!oldHeard, "/media/b");
        const Transition slow{kind, 10'000};
        m_playOnce << (oldHeard ? a : b);
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), slow));
        m_live->clearBackground();
        sourceFor("/media/b")->becomeReady();
        FakeSource *heard = sourceFor(oldHeard ? "/media/a" : "/media/b");
        if (!oldHeard)
            QTRY_VERIFY(heard->volume > 0.02);
        const double before = heard->volume;
        QVERIFY(before > 0);
        heard->volumes.clear();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), slow));
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(front().offset, 0.0);
        QCOMPARE(back().opacity, 0.0);
        QVERIFY(heard->running);
        for (const double v : std::as_const(heard->volumes))
            QVERIFY2(qAbs(v - before) < 0.01, qPrintable(QStringLiteral("%1 after %2").arg(v).arg(before)));
        QTRY_COMPARE(running(), QStringList{"/media/b"});
    }

    // #605: A was cleared before the pick, so it's hidden while the pick loads. A macro that clears and then
    // shows brings A back at once, as the commands do one by one. A doesn't wait to appear until the pick fails.
    void aShowInAMacroBringsTheHiddenOneBackAtOnce_data()
    {
        QTest::addColumn<QStringList>("before");
        QTest::addColumn<QStringList>("macro");
        QTest::newRow("while it loads") << QStringList{"b"} << QStringList{"clear", "show"};
        QTest::newRow("with the pick") << QStringList{} << QStringList{"b", "clear", "show"};
        QTest::newRow("with the pick, while another loads") << QStringList{"c"} << QStringList{"b", "clear", "show"};
    }
    void aShowInAMacroBringsTheHiddenOneBackAtOnce()
    {
        QFETCH(QStringList, before);
        QFETCH(QStringList, macro);
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b"), c = add(false, "/media/c");
        show(a, kCut);
        m_live->clearBackground();
        const auto run = [&](const QStringList &steps) {
            for (const QString &step : steps) {
                if (step == "clear")
                    m_live->clearBackground();
                else if (step == "show")
                    m_live->showBackground();
                else
                    QVERIFY(m_live->setBackground(BackgroundRef::media(step == "b" ? b : c), kCut));
            }
        };
        run(before);
        {
            LiveState::Batch batch(*m_live);
            run(macro);
        }
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(m_player->opacity(), 1.0);
        sourceFor("/media/b")->fail("damaged");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(!m_live->backgroundCleared());
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(m_player->opacity(), 1.0);
    }

    // #631: a pick still waits for its file, and the text beside the background controls gives the reason.
    void aBackgroundThatIsStillInICloudSaysSo()
    {
        MediaStatus state = MediaStatus::NotDownloaded;
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_player->setDownloadState([&](const QUuid &asset) { return asset == b ? state : MediaStatus::Ok; });
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(m_player->status(), QStringLiteral("Downloading (iCloud)"));
        QCOMPARE(m_player->showing().mediaAsset(), a);   // it stays up, as for any load
        state = MediaStatus::Ok;   // it arrived
        QCOMPARE(m_player->status(), QStringLiteral("Loading"));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);

        // The player still gives up on a file that takes too long.
        m_player->setLoadTimeout(1);
        const QUuid c = add(true, "/media/c");
        m_player->setDownloadState([&](const QUuid &asset) { return asset == c ? state : MediaStatus::Ok; });
        state = MediaStatus::NotDownloaded;
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QTRY_COMPARE(m_live->backgroundAlert(), QStringLiteral("The background can't be shown: it's still downloading "
                                                               "from iCloud. Try again in a moment."));
        QCOMPARE(m_player->showing().mediaAsset(), b);
        state = MediaStatus::DownloadFailed;
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QTRY_VERIFY(m_live->backgroundAlert().endsWith("couldn't be downloaded from iCloud. Check the internet connection."));
        QCOMPARE(m_player->showing().mediaAsset(), b);
    }

    // #126 review: a background that never gets a first picture (a video that won't play)
    // gives up, so the layer, the status, and the decoders don't wait on it forever.
    void aBackgroundThatNeverLoadsGivesUp()
    {
        m_player->setLoadTimeout(200);
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, Transition{TransitionKind::Fade, 300});
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(m_player->status(), QStringLiteral("Loading"));
        QTRY_COMPARE(m_live->background().background.mediaAsset(), a);
        QCOMPARE(running(), QStringList{"/media/a"});   // one decoder again
        QVERIFY2(m_live->backgroundAlert().contains("didn't start"), qPrintable(m_live->backgroundAlert()));
        QVERIFY(m_player->status() != QStringLiteral("Loading"));
        // The rollback keeps the transition A arrived with.
        QCOMPARE(m_live->background().transition, (Transition{TransitionKind::Fade, 300}));
    }

    void aBackgroundThatLoadsInTimeIsNotGivenUp()
    {
        m_player->setLoadTimeout(200);
        const QUuid a = add(true, "/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(a), kCut));
        QTest::qWait(100);
        sourceFor("/media/a")->becomeReady();
        QTest::qWait(250);
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->backgroundAlert().isEmpty());
    }

    // #126 review: the library won't delete the file behind what's live or what's loading.
    void theLiveAndLoadingBackgroundsAreInUse()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b"), c = add(false, "/media/c");
        show(a, kCut);
        QCOMPARE(m_player->whyInUse(a), QStringLiteral("it's the live background"));
        QVERIFY(m_player->whyInUse(b).isEmpty());
        m_live->clearBackground();
        QCOMPARE(m_player->whyInUse(a), QStringLiteral("it's the current background (cleared)"));
        m_live->showBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(!m_player->whyInUse(a).isEmpty());   // A is still up while B loads
        QCOMPARE(m_player->whyInUse(b), QStringLiteral("it's loading as the background"));
        QVERIFY(m_player->whyInUse(c).isEmpty());
    }

    // The layer checked it, but the file can still vanish before the player opens it.
    void aBackgroundWithNoFileKeepsTheOldOne()
    {
        const QUuid a = add(false, "/media/a"), b = QUuid::createUuid();
        show(a, kCut);
        m_media[b] = {MediaAsset::Kind::Image, QString()};
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(!m_live->backgroundAlert().isEmpty());
    }

    void noBackgroundTakesTheOldOneAwayWithTheTransition()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        QVERIFY(m_live->setBackground({}, Transition{TransitionKind::Fade, 300}));
        QCOMPARE(m_player->showing().mediaAsset(), QUuid());
        QTRY_VERIFY(back().opacity > 0 && back().opacity < 1);   // fading out over black
        QTRY_COMPARE(running(), QStringList{});
        QCOMPARE(front().kind, QStringLiteral("none"));
    }

    void clearingUsesTheLayersTransition()
    {
        const QUuid a = add(true, "/media/a");
        show(a, Transition{TransitionKind::Fade, 300});
        m_live->clearBackground();
        QTRY_VERIFY(m_player->opacity() > 0 && m_player->opacity() < 1);
        QTRY_COMPARE(m_player->opacity(), 0.0);
        QCOMPARE(running(), QStringList{"/media/a"});   // cleared, not stopped: show is instant
        m_live->showBackground();
        QTRY_COMPARE(m_player->opacity(), 1.0);

        const QUuid b = add(true, "/media/b");
        show(b, kCut);
        m_live->clearBackground();
        QCOMPARE(m_player->opacity(), 0.0);   // a cut clears at once
    }

    // #361: the transport belongs to the front background, and only a video has a transport.
    void aVideoHasATransportAndAStillHasNone()
    {
        const QUuid video = add(true, "/media/a"), still = add(false, "/media/still");
        QVERIFY(!m_player->hasTransport());
        show(video, kCut);
        QVERIFY(m_player->hasTransport());
        QCOMPARE(m_player->duration(), 30'000);
        m_player->seek(5'000);
        QCOMPARE(m_player->timeText(), QStringLiteral("0:05 / 0:30"));

        show(still, kCut);
        QVERIFY(!m_player->hasTransport());
        QCOMPARE(m_player->duration(), 0);
        QCOMPARE(m_player->timeText(), QString());
        m_player->seek(5'000);   // nothing to scrub: ignored
    }

    void seekingScrubsTheFrontVideo()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QSignalSpy moved(m_player.get(), &BackgroundPlayer::positionChanged);
        m_player->seek(12'000);
        QCOMPARE(sourceFor("/media/a")->at, 12'000);
        QCOMPARE(m_player->position(), 12'000);
        QCOMPARE(moved.count(), 1);

        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));   // loading behind it
        m_player->seek(3'000);
        QCOMPARE(sourceFor("/media/a")->at, 3'000);
        QCOMPARE(sourceFor("/media/b")->at, 0);
    }

    // The layer owns pausing through play_pause_background, and the front video follows the layer.
    void theFrontVideoFollowsTheLayersPause()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::transportChanged);
        QVERIFY(m_live->toggleBackgroundPaused());
        QVERIFY(sourceFor("/media/a")->isPaused);
        QVERIFY(m_player->paused());
        QVERIFY(changed.count() >= 1);
        QVERIFY(m_live->toggleBackgroundPaused());
        QVERIFY(!sourceFor("/media/a")->isPaused);
    }

    void aPauseWhileTheNextLoadsAppliesWhenItShows()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::transportChanged);
        QVERIFY(m_live->toggleBackgroundPaused());
        QVERIFY(!sourceFor("/media/a")->isPaused);   // the one showing isn't the layer's any more
        QVERIFY(!sourceFor("/media/b")->isPaused);
        // The play/pause button shows the state it changes: the layer's, not the old video's.
        QVERIFY(m_player->paused());
        QCOMPARE(changed.count(), 1);
        sourceFor("/media/b")->becomeReady();
        QVERIFY(sourceFor("/media/b")->isPaused);
    }

    void aFailedPickKeepsTheOldOnePaused()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->toggleBackgroundPaused());
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(!m_live->background().paused);   // a new background plays
        sourceFor("/media/b")->fail("no frames");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->background().paused);
        QVERIFY(sourceFor("/media/a")->isPaused);
    }

    // #574: outside a playlist, a pause pressed while a failing pick loads applies only to that pick.
    void aPauseDuringAFailedPickOutsideAPlaylistIsForgotten()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(m_live->toggleBackgroundPaused());
        QSignalSpy failed(m_player.get(), &BackgroundPlayer::loadFailed);
        sourceFor("/media/b")->fail("no frames");
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().at(0).toUuid(), b);
        QVERIFY(!m_live->background().paused);
    }

    // #574: a pick that fails to load puts back the old file with its playlist. A paused still comes
    // back paused.
    void aFailedPickKeepsTheOldOnesPlaylist()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b"), playlist = QUuid::createUuid();
        QVERIFY(m_live->pickBackground(a.toString(), playlist.toString()));
        sourceFor("/media/a")->becomeReady();
        QVERIFY(m_live->toggleBackgroundPaused());

        QVERIFY(m_live->pickBackground(b.toString()));
        QVERIFY(!m_live->background().paused);
        sourceFor("/media/b")->fail("no picture");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QCOMPARE(m_live->background().playlist, playlist);
        QVERIFY(m_live->background().paused);

        // The old file was picked again from All Media before the pick that failed.
        QVERIFY(m_live->pickBackground(a.toString()));
        QVERIFY(m_live->pickBackground(b.toString(), playlist.toString()));
        sourceFor("/media/b")->fail("no picture");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->background().playlist.isNull());
    }

    // #495: each video loads with its asset's end action, looping or playing once.
    void aVideoLoopsOrPlaysOnceAsItsAssetSays()
    {
        const QUuid looping = add(true, "/media/loop"), once = add(true, "/media/once");
        m_playOnce << once;
        show(once, kCut);
        QVERIFY(sourceFor("/media/once")->playOnce);
        QCOMPARE(m_player->showingId(), once.toString(QUuid::WithoutBraces));

        show(looping, kCut);
        QVERIFY(!sourceFor("/media/loop")->playOnce);
        show(once, kCut);   // the slot that played it before
        QVERIFY(sourceFor("/media/once")->playOnce);
    }

    // #506: a looping motion background is silent, and a video that plays once, such as an
    // announcement, plays its sound.
    void aLoopingVideoIsSilentAndAPlayOnceVideoIsHeard()
    {
        const QUuid looping = add(true, "/media/loop"), once = add(true, "/media/once");
        m_playOnce << once;
        show(looping, kCut);
        QVERIFY(m_player->muted());
        QCOMPARE(sourceFor("/media/loop")->volume, 0.0);

        show(once, kCut);
        QVERIFY(!m_player->muted());
        QCOMPARE(sourceFor("/media/once")->volume, 1.0);
    }

    // #506: mute_background mutes or unmutes the video on screen while it stays on screen. The next
    // video starts muted or not by its own end action.
    void theOperatorMutesOrUnmutesTheVideoOnScreen()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::mutedChanged);
        QVERIFY(m_live->toggleBackgroundMuted());
        QVERIFY(!m_player->muted());
        QCOMPARE(sourceFor("/media/a")->volume, 1.0);
        QCOMPARE(changed.count(), 1);
        m_live->clearBackground();
        m_live->showBackground();
        QVERIFY(!m_player->muted());   // still the same video

        show(b, kCut);
        QVERIFY(m_player->muted());
        QCOMPARE(sourceFor("/media/b")->volume, 0.0);
        show(a, kCut);
        QVERIFY(m_player->muted());   // back on screen anew
    }

    // #506: while the next background loads, the video on screen keeps the operator's mute, and a
    // failed pick returns the mute to the layer.
    void aFailedPickKeepsTheOldOnesMute()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->toggleBackgroundMuted());
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QCOMPARE(m_live->background().muted, std::nullopt);   // a new background starts from its end action
        QVERIFY(!m_player->muted());
        QCOMPARE(sourceFor("/media/a")->volume, 1.0);
        sourceFor("/media/b")->fail("no frames");
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QCOMPARE(m_live->background().muted, std::optional(false));
        QVERIFY(!m_player->muted());
        QCOMPARE(sourceFor("/media/a")->volume, 1.0);
    }

    // #506: a mute pressed while the next background loads does nothing. The button still shows the
    // video on screen, so changing the next one's sound would do the opposite of what was meant.
    void aMutePressedWhileTheNextLoadsDoesNothing()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *heard = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(!m_live->toggleBackgroundMuted());
        QCOMPARE(heard->volume, 1.0);
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->muted());   // b loops
        QCOMPARE(sourceFor("/media/b")->volume, 0.0);

        m_playOnce << b;
        m_player->setAtEnd(b, MediaAsset::AtEnd::Hold);   // now heard by default
        QVERIFY(m_live->toggleBackgroundMuted());   // on screen now
        QCOMPARE(m_live->background().muted, std::optional(true));
        QCOMPARE(sourceFor("/media/b")->volume, 0.0);
    }

    // #506: until the operator mutes or unmutes it, a video's sound follows its end action, which can
    // change while it plays (#495).
    void theSoundFollowsTheEndActionUntilTheOperatorChooses()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::mutedChanged);
        m_playOnce << a;   // as the media library saves it
        m_player->setAtEnd(a, MediaAsset::AtEnd::Hold);
        QVERIFY(!m_player->muted());
        QCOMPARE(sourceFor("/media/a")->volume, 1.0);
        QCOMPARE(changed.count(), 1);

        QVERIFY(m_live->toggleBackgroundMuted());
        m_playOnce.remove(a);
        m_player->setAtEnd(a, MediaAsset::AtEnd::Loop);
        m_playOnce << a;
        m_player->setAtEnd(a, MediaAsset::AtEnd::Hold);
        QVERIFY(m_player->muted());   // the operator's choice stands
        QCOMPARE(sourceFor("/media/a")->volume, 0.0);
    }

    // #506: the volume slider sets how loud a heard video plays. The slider is perceptual and uses
    // Qt's logarithmic volume scale. Half way is about 15% of full amplitude.
    void theVolumeSetsHowLoudAHeardVideoPlays()
    {
        const QUuid once = add(true, "/media/once");
        m_playOnce << once;
        show(once, kCut);
        QCOMPARE(m_player->volume(), 1.0);
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::volumeChanged);
        m_player->setVolume(0.5);
        QCOMPARE(changed.count(), 1);
        QVERIFY2(qAbs(sourceFor("/media/once")->volume - 0.1505) < 0.001,
                 qPrintable(QString::number(sourceFor("/media/once")->volume)));
        m_player->setVolume(0);
        QCOMPARE(sourceFor("/media/once")->volume, 0.0);
        m_player->setVolume(2);
        QCOMPARE(m_player->volume(), 1.0);
        QCOMPARE(sourceFor("/media/once")->volume, 1.0);
    }

    // #506: a video loading in the back slot is silent until it shows. With a fade, the old video's
    // sound fades out as the new one's fades in, with a dip or a push as well (#414). With a cut,
    // the picture changes at once, but the sound ramps both ways over the minimum fade, as it does
    // for a cut clear (#525).
    void theSoundChangesWithTheBackgroundsTransition_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("fade") << TransitionKind::Fade;
        QTest::newRow("dip") << TransitionKind::Dip;
        QTest::newRow("push") << TransitionKind::Push;
    }
    void theSoundChangesWithTheBackgroundsTransition()
    {
        QFETCH(TransitionKind, kind);
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a << b << c;
        show(a, kCut);
        FakeSource *oldOne = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{kind, 400}));
        FakeSource *newOne = sourceFor("/media/b");
        QCOMPARE(newOne->volume, 0.0);   // loading
        QCOMPARE(oldOne->volume, 1.0);

        newOne->becomeReady();
        QTRY_VERIFY(newOne->volume > 0 && newOne->volume < 1);
        if (kind != TransitionKind::Dip)   // a dip's sound goes through silence (#529)
            QCOMPARE(oldOne->volume + newOne->volume, 1.0);
        QTRY_VERIFY(!m_player->changing());
        QCOMPARE(newOne->volume, 1.0);
        QCOMPARE(oldOne->volume, 0.0);

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(front().opacity, 1.0);   // the picture cuts...
        QCOMPARE(back().opacity, 0.0);
        QVERIFY(sourceFor("/media/c")->volume < 1);   // ...and the sound ramps, both ways (#525)
        QTRY_COMPARE(sourceFor("/media/c")->volume, 1.0);
        QCOMPARE(newOne->volume, 0.0);
    }

    // #414: after a pick mid-dip drops the unseen background, the old video's sound carries on
    // from where it was into the next change: it never jumps back up.
    void theSoundNeverJumpsBackAfterADroppedDip()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a << b << c;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Dip, 4000}));
        sourceFor("/media/b")->becomeReady();
        QTRY_VERIFY(back().opacity < 0.9 && front().opacity == 0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), Transition{TransitionKind::Fade, 4000}));   // drops b
        const double dropped = old->volume;
        QVERIFY(dropped < 1);
        sourceFor("/media/c")->becomeReady();
        QVERIFY2(old->volume <= dropped, qPrintable(QStringLiteral("%1 after %2").arg(old->volume).arg(dropped)));
    }

    // #529: in a dip, each video's sound follows its picture through black. The new video stays
    // silent while the old picture fades to black. The old video's sound reaches zero before the
    // new picture rises.
    void aDipsSoundFollowsItsPictures()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kCut);
        FakeSource *oldOne = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Dip, 400}));
        FakeSource *newOne = sourceFor("/media/b");
        newOne->becomeReady();
        QVERIFY(m_player->changing());
        bool sawFirstHalf = false;
        QElapsedTimer waited;
        waited.start();
        while (m_player->changing()) {
            QVERIFY(waited.elapsed() < 5000);
            sawFirstHalf |= front().opacity == 0 && back().opacity > 0;
            QCOMPARE(newOne->volume, front().opacity);
            QCOMPARE(oldOne->volume, back().opacity);
            QTest::qWait(10);
        }
        QVERIFY(sawFirstHalf);
        QCOMPARE(newOne->volume, 1.0);
    }

    // #414: a cleared video stays silent while the next background fades in over it: its sound
    // goes out with its picture, which was hidden.
    void aClearedVideoStaysSilentUnderTheNextChange()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        m_live->clearBackground();
        QTRY_COMPARE(old->volume, 0.0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Fade, 400}));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());
        while (m_player->changing()) {
            QCOMPARE(old->volume, 0.0);
            QTest::qWait(20);
        }
    }

    // #525: a cut away from a heard video cuts its picture at once. Its sound ramps out over the
    // minimum fade so it doesn't click off, as on a cut clear. Then the player stops its decoder.
    void aCutAwayFromAHeardVideoRampsItsSoundOut_data()
    {
        QTest::addColumn<QString>("to");
        QTest::addColumn<TransitionKind>("kind");   // at 0 ms any kind is a cut
        QTest::newRow("to a still") << "still" << TransitionKind::Cut;
        QTest::newRow("to a video") << "video" << TransitionKind::Cut;
        QTest::newRow("to no background") << "none" << TransitionKind::Cut;
        QTest::newRow("to a color") << "color" << TransitionKind::Cut;   // #399
        QTest::newRow("a 0 ms fade") << "video" << TransitionKind::Fade;
        QTest::newRow("a 0 ms dip") << "video" << TransitionKind::Dip;
    }
    void aCutAwayFromAHeardVideoRampsItsSoundOut()
    {
        QFETCH(QString, to);
        QFETCH(TransitionKind, kind);
        const QUuid a = add(true, "/media/a");
        const BackgroundRef b = to == "none"    ? BackgroundRef()
                                : to == "color" ? BackgroundRef::solid("#336699")
                                                : BackgroundRef::media(add(to == "video", "/media/b"));
        m_playOnce << a;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(b, Transition{kind, 0}));
        if (FakeSource *next = sourceFor("/media/b"))
            next->becomeReady();
        QCOMPARE(m_player->showing(), b);
        QCOMPARE(front().opacity, 1.0);   // the picture cuts at once
        QCOMPARE(back().opacity, 0.0);
        QVERIFY(old->running);
        QCOMPARE(runningVideos(), to == "video" ? 2 : 1);

        QTRY_VERIFY(old->volume > 0 && old->volume < 1);
        double last = old->volume;
        QElapsedTimer waited;
        waited.start();
        while (old->running) {
            QVERIFY(waited.elapsed() < 5000);
            QVERIFY2(old->volume <= last, qPrintable(QStringLiteral("%1 after %2").arg(old->volume).arg(last)));
            last = old->volume;
            QTest::qWait(10);
        }
        QCOMPARE(old->volume, 0.0);
        QCOMPARE(runningVideos(), to == "video" ? 1 : 0);
    }

    // A solid color (#399) needs nothing loaded, so it's in front immediately, in a slot of its own kind,
    // and the still before it stops. It has no transport. A color changes to and from other
    // backgrounds with the layer's transition, like a still.
    void aColorShowsAtOnceAndChangesLikeAStill()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        const BackgroundRef navy = BackgroundRef::solid("#000080");
        QVERIFY(m_live->setBackground(navy, kCut));
        QCOMPARE(m_player->showing(), navy);
        QCOMPARE(front().kind, QStringLiteral("color"));
        QCOMPARE(front().color, QStringLiteral("#000080"));
        QCOMPARE(front().opacity, 1.0);
        QCOMPARE(back().kind, QStringLiteral("none"));
        QCOMPARE(running(), QStringList{});
        QVERIFY(!m_player->hasTransport());
        QCOMPARE(m_player->showingId(), QStringLiteral("#000080"));
        QCOMPARE(m_player->status(), QStringLiteral("Showing a color"));   // Output settings shows it

        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kFade));
        QCOMPARE(m_player->showing(), navy);   // stays up while the still loads
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QVERIFY(m_player->changing());
        QCOMPARE(back().kind, QStringLiteral("color"));   // fading out under the still
        QTRY_VERIFY(!m_player->changing());
        QCOMPARE(back().kind, QStringLiteral("none"));

        const BackgroundRef red = BackgroundRef::solid("#CC0000");
        QVERIFY(m_live->setBackground(red, kFade));
        QCOMPARE(m_player->showing(), red);
        QVERIFY(m_player->changing());
        QTRY_VERIFY(!m_player->changing());
        QCOMPARE(front().color, QStringLiteral("#CC0000"));
        QCOMPARE(running(), QStringList{});
    }

    // #529: a pick made partway through a change away from a heard video needs that video's slot.
    // The picture jumps at once to where the change would have ended. The old video's sound ramps
    // out from its current level, as on a cut (#525). The pick loads once the old video stops.
    void aPickMidChangeRampsTheHeardOldVideoOut_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::addColumn<bool>("heardIn");   // the one coming in is a heard video too
        QTest::newRow("mid-fade") << TransitionKind::Fade << false;
        QTest::newRow("mid-push") << TransitionKind::Push << false;
        QTest::newRow("during a cut's ramp") << TransitionKind::Cut << false;
        QTest::newRow("mid-fade to a heard video") << TransitionKind::Fade << true;
        QTest::newRow("mid-push to a heard video") << TransitionKind::Push << true;
    }
    void aPickMidChangeRampsTheHeardOldVideoOut()
    {
        QFETCH(TransitionKind, kind);
        QFETCH(bool, heardIn);
        const QUuid a = add(true, "/media/a"), b = add(heardIn, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a << b << c;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{kind, kind == TransitionKind::Cut ? 0 : 4000}));
        FakeSource *in = sourceFor("/media/b");
        in->becomeReady();
        QVERIFY(m_player->changing());
        if (kind != TransitionKind::Cut)
            QTRY_VERIFY(old->volume < 1);   // partway
        old->volumes = {old->volume};
        in->volumes = {in->volume};

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 1.0);   // the picture is at the end of the change
        QCOMPARE(front().offset, 0.0);
        QCOMPARE(back().opacity, 0.0);
        QCOMPARE(sourceFor("/media/a"), old);   // c will load in its slot once it's free
        QVERIFY(old->volume > 0);
        if (heardIn)
            QVERIFY(in->volume < 1);   // rises on from where it was
        QElapsedTimer waited;
        waited.start();
        while (sourceFor("/media/a")) {
            QVERIFY(waited.elapsed() < 5000);
            QVERIFY(!sourceFor("/media/c"));   // waits for the old one's slot
            QTest::qWait(10);
        }
        // Every volume set since the pick: the old one's only falls, the new one's only rises.
        for (qsizetype i = 1; i < old->volumes.size(); ++i)
            QVERIFY2(old->volumes[i] <= old->volumes[i - 1], qPrintable(QStringLiteral("old: %1 after %2").arg(old->volumes[i]).arg(old->volumes[i - 1])));
        for (qsizetype i = 1; heardIn && i < in->volumes.size(); ++i)
            QVERIFY2(in->volumes[i] >= in->volumes[i - 1], qPrintable(QStringLiteral("new: %1 after %2").arg(in->volumes[i]).arg(in->volumes[i - 1])));
        QCOMPARE(old->volume, 0.0);
        QVERIFY(sourceFor("/media/c"));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QTRY_COMPARE(running(), QStringList{"/media/c"});   // after b's own ramp, when heard
        QTRY_COMPARE(sourceFor("/media/c")->volume, 1.0);   // heard in full
    }

    // #537: a pick made partway through a change to a heard video, from a background that isn't
    // heard, ramps the new video's sound on from where it was instead of jumping to full. The pick
    // waits for the old slot. Then the new video's sound ramps out under the pick.
    void aPickMidChangeRampsTheHeardNewVideoOn_data()
    {
        QTest::addColumn<bool>("fromVideo");   // the old one is a muted, looping video, not a still
        QTest::addColumn<TransitionKind>("kind");
        QTest::addColumn<bool>("atOnce");   // picked before the change's first frame
        QTest::newRow("mid-fade from a still") << false << TransitionKind::Fade << false;
        QTest::newRow("mid-push from a still") << false << TransitionKind::Push << false;
        QTest::newRow("in a dip's second half from a still") << false << TransitionKind::Dip << false;
        QTest::newRow("mid-fade from a muted video") << true << TransitionKind::Fade << false;
        // A push draws the new picture in full from the start, while its sound is still 0.
        QTest::newRow("a push's first frame from a still") << false << TransitionKind::Push << true;
    }
    void aPickMidChangeRampsTheHeardNewVideoOn()
    {
        QFETCH(bool, fromVideo);
        QFETCH(TransitionKind, kind);
        QFETCH(bool, atOnce);
        const QUuid a = add(fromVideo, "/media/a"), b = add(true, "/media/b"), c = add(false, "/media/c");
        m_playOnce << b;
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{kind, 4000}));
        FakeSource *in = sourceFor("/media/b");
        in->becomeReady();
        if (!atOnce)
            QTRY_VERIFY(in->volume > 0);   // partway; in a dip, in its second half
        const double before = in->volume;
        QVERIFY(before < 1);
        in->volumes.clear();

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QCOMPARE(front().opacity, 1.0);   // the picture is at the end of the change
        QCOMPARE(in->volume, before);     // the sound isn't
        QElapsedTimer waited;
        waited.start();
        while (!sourceFor("/media/c")) {   // waits for the old one's slot
            QVERIFY(waited.elapsed() < 5000);
            QTest::qWait(10);
        }
        QCOMPARE(in->volume, 1.0);
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QTRY_VERIFY(!in->running);   // after its own ramp out
        // The volumes set since the pick rise to full, then fall to silence.
        const qsizetype top = in->volumes.indexOf(1.0);
        QVERIFY(top >= 0);
        for (qsizetype i = 1; i < in->volumes.size(); ++i) {
            const double step = in->volumes[i] - in->volumes[i - 1];
            QVERIFY2(i <= top ? step >= 0 : step <= 0,
                     qPrintable(QStringLiteral("%1 after %2").arg(in->volumes[i]).arg(in->volumes[i - 1])));
        }
        QCOMPARE(in->volume, 0.0);
    }

    // #529: picks made while an earlier pick waits for a ramping video's slot. Only the newest pick
    // loads. Picking the background that's showing drops the waiting pick. In both cases the ramp
    // continues.
    void aPickWhileOneWaitsReplacesIt_data()
    {
        QTest::addColumn<bool>("backToShowing");
        QTest::newRow("a newer pick") << false;
        QTest::newRow("back to what's showing") << true;
    }
    void aPickWhileOneWaitsReplacesIt()
    {
        QFETCH(bool, backToShowing);
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c"),
                    d = add(true, "/media/d");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));   // waits
        QVERIFY(m_live->setBackground(BackgroundRef::media(backToShowing ? b : d), kCut));
        QCOMPARE(sourceFor("/media/a"), old);   // still ramping out
        QVERIFY(old->volume > 0);

        QTRY_VERIFY(!sourceFor("/media/a"));
        // The slot's video source plays a, then loads only the newest pick. Pick c never loads.
        QCOMPARE(old->loads, backToShowing ? 1 : 2);
        QVERIFY(!sourceFor("/media/c"));
        if (!backToShowing) {
            sourceFor("/media/d")->becomeReady();
            QCOMPARE(running(), QStringList{"/media/d"});
        } else {
            QCOMPARE(running(), QStringList{"/media/b"});
            QVERIFY(m_player->status() != QStringLiteral("Loading"));
        }
    }

    // #529: the player refuses a pick with no file at once, even while a ramping video holds the
    // slot.
    void aPickWithNoFileDuringTheRampIsRefusedAtOnce()
    {
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b"), c = QUuid::createUuid();
        m_playOnce << a;
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());   // a ramping out
        m_media[c] = {MediaAsset::Kind::Video, QString()};
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QCOMPARE(m_live->background().background.mediaAsset(), b);
        QVERIFY(!m_live->backgroundAlert().isEmpty());
        QVERIFY(m_player->status() != QStringLiteral("Loading"));
    }

    // #529: if the ramping video fails while a pick waits for its slot, the player doesn't refuse
    // the pick.
    void theRampingVideoFailingDoesNotRefuseTheWaitingPick()
    {
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        old->fail("decoder error");
        QCOMPARE(m_live->storedBackground().background.mediaAsset(), c);
        QTRY_VERIFY(sourceFor("/media/c"));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
    }

    // #525: while a cut-away video ramps out, the volume slider still lowers it, and the mute button
    // mutes only the video on screen.
    void theRampFollowsTheVolumeButNotTheMute()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_live->toggleBackgroundMuted());
        QCOMPARE(sourceFor("/media/b")->volume, 0.0);
        QVERIFY(old->running);
        QVERIFY(old->volume > 0);
        m_player->setVolume(0);
        QCOMPARE(old->volume, 0.0);
        QTRY_VERIFY(!old->running);
    }

    // #525: the operator's cut (#414) ramps the old sound out over a layer that fades.
    void anOperatorCutRampsTheSoundOutToo()
    {
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        m_live->setOperatorTransition(LiveState::Layer::Background, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kFade));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(front().opacity, 1.0);   // cut, not faded
        QCOMPARE(back().opacity, 0.0);
        QVERIFY(old->running);   // ramping out, not stopped at once
        QTRY_VERIFY(!old->running);
    }

    // #525: a cut away from a video that isn't heard stops it at once. It has no sound to ramp out,
    // so it never keeps a second decoder running.
    void aCutAwayFromASilentVideoStopsItAtOnce_data()
    {
        QTest::addColumn<QString>("why");
        QTest::newRow("it loops") << "loops";
        QTest::newRow("the operator muted it") << "muted";
        QTest::newRow("it's paused") << "paused";
        QTest::newRow("under black") << "black";
    }
    void aCutAwayFromASilentVideoStopsItAtOnce()
    {
        QFETCH(QString, why);
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        if (why != "loops")
            m_playOnce << a;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        if (why == "muted")
            QVERIFY(m_live->toggleBackgroundMuted());
        if (why == "paused")
            QVERIFY(m_live->toggleBackgroundPaused());
        if (why == "black")
            QVERIFY(m_live->goToBlack());
        QTRY_VERIFY(old->isPaused || old->volume == 0);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), b);
        QVERIFY(!m_player->changing());
        QVERIFY(!old->running);
        QCOMPARE(running(), QStringList{"/media/b"});
    }

    // #506: clearing the background fades its sound out with the picture. A cut clears the picture
    // at once, but the sound still fades out quickly, so it doesn't click off. fade_background and
    // Clear All clear it too. Showing it again brings the sound back.
    void clearingTheBackgroundTakesItsSoundWithIt()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, Transition{TransitionKind::Fade, 300});
        FakeSource *video = sourceFor("/media/a");
        m_live->clearBackground();
        QTRY_VERIFY(video->volume > 0 && video->volume < 1);
        QTRY_COMPARE(video->volume, 0.0);
        m_live->showBackground();
        QTRY_COMPARE(video->volume, 1.0);
        m_live->clearAll();
        QTRY_COMPARE(video->volume, 0.0);

        show(b, kCut);   // a new background un-clears the layer, and its sound fades in quickly
        video = sourceFor("/media/b");
        QTRY_COMPARE(video->volume, 1.0);
        m_live->clearBackground();
        QCOMPARE(m_player->opacity(), 0.0);   // a cut clears the picture at once...
        QVERIFY(video->volume > 0);           // ...and fades the sound
        QTRY_COMPARE(video->volume, 0.0);
        m_live->showBackground();
        QTRY_COMPARE(video->volume, 1.0);
        m_live->clearBackground();
        QTRY_COMPARE(video->volume, 0.0);
        QVERIFY(m_live->fadeBackground());
        QTRY_VERIFY(video->volume > 0 && video->volume < 1);
        QTRY_COMPARE(video->volume, 1.0);
        QVERIFY(m_live->fadeBackground());
        QTRY_COMPARE(video->volume, 0.0);
    }

    // #529: Clear and Show fade the sound one way only. Each volume the player sets moves toward
    // the target; none jumps to the end of the last fade first.
    void clearAndShowFadeTheSoundOneWayOnly()
    {
        const QUuid a = add(true, "/media/a");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *video = sourceFor("/media/a");
        m_live->clearBackground();
        QTRY_COMPARE(video->volume, 0.0);
        m_live->showBackground();
        QTRY_COMPARE(video->volume, 1.0);
        for (const bool clearing : {true, false}) {
            video->volumes = {video->volume};
            if (clearing)
                m_live->clearBackground();
            else
                m_live->showBackground();
            QTRY_COMPARE(video->volume, clearing ? 0.0 : 1.0);
            for (qsizetype i = 1; i < video->volumes.size(); ++i) {
                const double step = video->volumes[i] - video->volumes[i - 1];
                QVERIFY2(clearing ? step <= 0 : step >= 0,
                         qPrintable(QStringLiteral("%1 after %2").arg(video->volumes[i]).arg(video->volumes[i - 1])));
            }
        }
    }

    // #537: a pick that un-clears the layer while the cleared layer's sound still fades out lets
    // that sound fade on to silence. The sound never stops at once, and nothing of the cleared
    // layer shows meanwhile. Then the pick loads and is heard in full.
    void aPickThatUnclearsLetsTheClearedSoundFadeOut_data()
    {
        QTest::addColumn<bool>("rampingOut");   // a was cut away from just before the clear (#525)
        QTest::addColumn<int>("clearMs");       // 0: a cut clear
        QTest::newRow("a cut-away video ramping out, cut clear") << true << 0;
        QTest::newRow("the cleared video, cut clear") << false << 0;
        QTest::newRow("the cleared video, partway through a faded clear") << false << 4000;
    }
    void aPickThatUnclearsLetsTheClearedSoundFadeOut()
    {
        QFETCH(bool, rampingOut);
        QFETCH(int, clearMs);
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a << c;
        show(a, kCut);
        FakeSource *heard = sourceFor("/media/a");
        if (rampingOut) {
            QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
            sourceFor("/media/b")->becomeReady();
            QVERIFY(m_player->changing());
        }
        if (clearMs > 0)
            m_live->setOperatorTransition(LiveState::Layer::Background, Transition{TransitionKind::Fade, clearMs});
        m_live->clearBackground();
        if (clearMs > 0) {
            QTRY_VERIFY(heard->volume < 0.8);
            m_live->setOperatorTransition(LiveState::Layer::Background, std::nullopt);
        }
        const double before = heard->volume;
        QVERIFY(before > 0);
        heard->volumes.clear();

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));   // un-clears the layer
        QVERIFY(heard->running);
        QCOMPARE(heard->volume, before);
        QElapsedTimer waited;
        waited.start();
        while (!sourceFor("/media/c")) {   // waits for the sound
            QVERIFY(waited.elapsed() < 5000);
            QVERIFY(front().opacity == 0 || m_player->opacity() == 0);   // nothing of it shows
            QTest::qWait(10);
        }
        QCOMPARE(heard->volume, 0.0);
        for (qsizetype i = 1; i < heard->volumes.size(); ++i)
            QVERIFY2(heard->volumes[i] <= heard->volumes[i - 1],
                     qPrintable(QStringLiteral("%1 after %2").arg(heard->volumes[i]).arg(heard->volumes[i - 1])));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QCOMPARE(m_player->opacity(), 1.0);
        QTRY_COMPARE(running(), QStringList{"/media/c"});
        QTRY_COMPARE(sourceFor("/media/c")->volume, 1.0);
    }

    // #537, #529: the player at once refuses a pick with no file that would un-clear the layer,
    // even while the cleared layer's sound fades out. The layer stays as the operator left it.
    void aPickWithNoFileThatUnclearsIsRefusedAtOnce()
    {
        const QUuid a = add(true, "/media/a"), c = QUuid::createUuid();
        m_playOnce << a;
        show(a, kCut);
        FakeSource *video = sourceFor("/media/a");
        m_live->clearBackground();
        QVERIFY(video->volume > 0);   // fading out
        m_media[c] = {MediaAsset::Kind::Video, QString()};
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QCOMPARE(m_live->background().background.mediaAsset(), a);
        QVERIFY(m_live->backgroundCleared());
        QVERIFY(!m_live->backgroundAlert().isEmpty());
        QVERIFY(m_player->status() != QStringLiteral("Loading"));
        QTRY_COMPARE(video->volume, 0.0);
        QCOMPARE(m_player->opacity(), 0.0);
        QVERIFY(video->running);
    }

    // #537: an un-clearing pick waits for the cleared layer's sound to fade. Picking the cleared
    // background again ends the wait. The background shows at once, and its sound turns back up
    // from where it was without reaching silence. If the operator clears again instead, the player
    // loads the waiting pick, still cleared, once the sound is silent. Show then shows it.
    void theHoldEndsWithTheLayerAsTheOperatorLeftIt_data()
    {
        QTest::addColumn<bool>("backToCleared");
        QTest::newRow("back to the cleared background") << true;
        QTest::newRow("cleared again") << false;
    }
    void theHoldEndsWithTheLayerAsTheOperatorLeftIt()
    {
        QFETCH(bool, backToCleared);
        const QUuid a = add(true, "/media/a"), c = add(false, "/media/c");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *video = sourceFor("/media/a");
        m_live->clearBackground();
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));   // held
        QVERIFY(video->volume > 0);
        if (backToCleared) {
            video->volumes.clear();
            QVERIFY(m_live->setBackground(BackgroundRef::media(a), kCut));
            QCOMPARE(m_player->opacity(), 1.0);
            QCOMPARE(front().opacity, 1.0);
            QTRY_COMPARE(video->volume, 1.0);
            for (const double v : std::as_const(video->volumes))
                QVERIFY2(v > 0, qPrintable(QStringLiteral("%1").arg(v)));
            QCOMPARE(running(), QStringList{"/media/a"});
            return;
        }
        m_live->clearBackground();
        QTRY_VERIFY(sourceFor("/media/c"));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QCOMPARE(m_player->opacity(), 0.0);
        m_live->showBackground();
        QCOMPARE(m_player->opacity(), 1.0);
        QCOMPARE(front().opacity, 1.0);
        QTRY_COMPARE(running(), QStringList{"/media/c"});
    }

    // #537, #414: a clear partway through a change away from a heard video, then a pick. The hold
    // lets the change run on unseen. Once the sound is silent, the hold ends the change, so the old
    // video stops, and only then loads the newest pick. If that pick fails, the layer goes back to
    // the cleared background the change was bringing in.
    void aHoldEndsAChangeStillUnderWay_data()
    {
        QTest::addColumn<bool>("secondPick");   // another pick while the first one waits
        QTest::newRow("one pick") << false;
        QTest::newRow("a second pick while held") << true;
    }
    void aHoldEndsAChangeStillUnderWay()
    {
        QFETCH(bool, secondPick);
        const QUuid a = add(true, "/media/a"), b = add(false, "/media/b"), c = add(true, "/media/c"),
                    d = add(true, "/media/d");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *old = sourceFor("/media/a");
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Fade, 4000}));
        sourceFor("/media/b")->becomeReady();
        QTRY_VERIFY(front().opacity > 0);
        m_live->clearBackground();
        old->volumes.clear();

        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));   // held
        if (secondPick)
            QVERIFY(m_live->setBackground(BackgroundRef::media(d), kCut));
        const QString picked = secondPick ? "/media/d" : "/media/c";
        QVERIFY(m_player->changing());   // runs on under the hold
        QElapsedTimer waited;
        waited.start();
        while (!sourceFor(picked)) {
            QVERIFY(waited.elapsed() < 5000);
            QTest::qWait(10);
        }
        QVERIFY(!m_player->changing());
        QVERIFY(!sourceFor("/media/a"));   // its slot's source now loads the pick
        QCOMPARE(old->volumes.last(), 0.0);
        for (qsizetype i = 1; i < old->volumes.size(); ++i)
            QVERIFY2(old->volumes[i] <= old->volumes[i - 1],
                     qPrintable(QStringLiteral("%1 after %2").arg(old->volumes[i]).arg(old->volumes[i - 1])));
        QCOMPARE(old->loads, 2);   // a, then only the newest pick in its slot

        sourceFor(picked)->fail("no frames");
        QCOMPARE(m_live->storedBackground().background.mediaAsset(), b);
        QVERIFY(m_live->storedBackground().cleared);
        QCOMPARE(m_player->showing().mediaAsset(), b);
    }

    // #506: black and the logo cut the picture, but the sound fades out quickly so it doesn't
    // click off. The sound comes back when the cover goes.
    void blackAndTheLogoSilenceTheSound()
    {
        const QUuid a = add(true, "/media/a"), logo = add(false, "/media/logo");
        m_playOnce << a;
        show(a, kCut);
        FakeSource *video = sourceFor("/media/a");
        QVERIFY(m_live->goToBlack());
        QVERIFY(video->volume > 0);   // fading, not cut
        QTRY_COMPARE(video->volume, 0.0);
        QVERIFY(m_live->goToBlack());
        QTRY_COMPARE(video->volume, 1.0);

        m_live->setLogo(logo);
        QVERIFY(m_live->goToLogo());
        QTRY_COMPARE(video->volume, 0.0);
        QVERIFY(m_live->goToLogo());
        QTRY_COMPARE(video->volume, 1.0);
    }

    // #495: a video that plays once to its end pauses the layer, so Play starts it over.
    void theEndOfAVideoPausesTheLayer()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kCut);
        sourceFor("/media/a")->end();
        QVERIFY(m_live->background().paused);
        QVERIFY(m_player->paused());
        QVERIFY(sourceFor("/media/a")->isPaused);

        QVERIFY(m_live->toggleBackgroundPaused());
        QVERIFY(!sourceFor("/media/a")->isPaused);   // the engine plays it from the beginning

        // The old video ending while the next one loads doesn't pause the next one.
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/a")->end();
        QVERIFY(!m_live->background().paused);
    }

    // #495: a changed end action applies at once, without a reload, to the video on screen and to a
    // video still loading.
    void changingTheChoiceAppliesAtOnce()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b"), other = add(true, "/media/other");
        show(a, kCut);
        FakeSource *showing = sourceFor("/media/a");
        const int loads = showing->loads;

        m_player->setAtEnd(other, MediaAsset::AtEnd::Hold);   // not showing: nothing to change
        QVERIFY(!showing->playOnce);

        m_player->setAtEnd(a, MediaAsset::AtEnd::Hold);
        QVERIFY(showing->playOnce);
        QCOMPARE(showing->loads, loads);

        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        m_player->setAtEnd(b, MediaAsset::AtEnd::Hold);
        QVERIFY(sourceFor("/media/b")->playOnce);
        m_player->setAtEnd(a, MediaAsset::AtEnd::Loop);
        QVERIFY(!showing->playOnce);
        QVERIFY(sourceFor("/media/b")->playOnce);
    }

    // The same applies to a pick that waits for the old video's sound to ramp out before it loads (#529).
    void changingTheChoiceReachesAPickThatWaits()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a;   // heard
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QVERIFY(!sourceFor("/media/c"));   // waiting
        m_player->setAtEnd(c, MediaAsset::AtEnd::Hold);
        QTRY_VERIFY(sourceFor("/media/c"));
        QVERIFY(sourceFor("/media/c")->playOnce);
    }

    // #420: each file's own scaling decides whether its slot fits. The Still scaling setting decides
    // only for an image on the default. tst_mediabehavior covers every combination.
    void aSlotFitsAsItsFileSays()
    {
        const QUuid photo = add(false, "/media/photo"), portrait = add(false, "/media/portrait");
        const QUuid loop = add(true, "/media/loop"), tall = add(true, "/media/tall");
        m_scaling = {{portrait, MediaAsset::Scaling::Fit}, {tall, MediaAsset::Scaling::Fit}};
        show(photo, kCut);
        QVERIFY(!front().fit);
        show(portrait, kCut);
        QVERIFY(front().fit);
        show(loop, kCut);
        QVERIFY(!front().fit);
        show(tall, kCut);
        QVERIFY(front().fit);
        QVERIFY(!back().fit);   // empty

        m_player->setFillMode("fit");
        QVERIFY(m_live->setBackground(BackgroundRef::solid("#0000FF"), kCut));
        QVERIFY(!front().fit);
    }

    // Both slots follow the setting while they're drawn, except a file with its own choice.
    void theStillSettingMovesOnlyAnImageOnTheDefault()
    {
        const QUuid filled = add(false, "/media/filled"), plain = add(false, "/media/plain");
        m_scaling = {{filled, MediaAsset::Scaling::Fill}};
        show(filled, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(plain), Transition{TransitionKind::Fade, 5000}));
        sourceFor("/media/plain")->becomeReady();
        QVERIFY(m_player->changing());

        QSignalSpy redrawn(m_player.get(), &BackgroundPlayer::slotsChanged);
        m_player->setFillMode("fit");
        QVERIFY(redrawn.count() > 0);
        QVERIFY(front().fit);
        QVERIFY(!back().fit);
        m_player->setFillMode("fill");
        QVERIFY(!front().fit);
    }

    // #420: a changed scaling applies at once to the file on screen and doesn't affect the video's playback.
    void changingTheScalingAppliesWithoutAReload()
    {
        const QUuid a = add(true, "/media/a"), other = add(true, "/media/other");
        show(a, kCut);
        FakeSource *showing = sourceFor("/media/a");
        showing->seek(12'000);
        const int loads = showing->loads;
        QSignalSpy redrawn(m_player.get(), &BackgroundPlayer::slotsChanged);

        m_player->setScaling(other, MediaAsset::Scaling::Fit);   // not showing: nothing to change
        QVERIFY(!front().fit);
        QCOMPARE(redrawn.count(), 0);

        m_player->setScaling(a, MediaAsset::Scaling::Fit);
        QVERIFY(front().fit);
        QCOMPARE(redrawn.count(), 1);
        QVERIFY(!m_player->changing());
        QCOMPARE(showing->loads, loads);
        QCOMPARE(showing->at, 12'000);
        QVERIFY(showing->running && !showing->isPaused);

        // While the background is cleared, the change isn't visible. The file comes back with it.
        m_live->clearBackground();
        m_player->setScaling(a, MediaAsset::Scaling::Default);
        QVERIFY(!front().fit);
    }

    // The same applies while the file loads, and while it fades out beneath the next one.
    void changingTheScalingReachesAFileLoadingOrFadingOut()
    {
        const QUuid a = add(false, "/media/a"), b = add(false, "/media/b");
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Fade, 5000}));
        m_player->setScaling(b, MediaAsset::Scaling::Fit);
        QVERIFY(!front().fit);   // still a
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());
        QVERIFY(front().fit);
        QVERIFY(!back().fit);
        m_player->setScaling(a, MediaAsset::Scaling::Fit);
        QVERIFY(back().fit);
    }

    // A pick can wait for the old video's sound to ramp out before it loads (#529). Changes made during
    // the wait still apply to it.
    void changingTheScalingReachesAPickThatWaits()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b"), c = add(true, "/media/c");
        m_playOnce << a;   // heard
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());   // a's sound ramps out
        QVERIFY(m_live->setBackground(BackgroundRef::media(c), kCut));
        QVERIFY(!sourceFor("/media/c"));   // waiting
        m_player->setScaling(c, MediaAsset::Scaling::Fit);
        QTRY_VERIFY(sourceFor("/media/c"));
        sourceFor("/media/c")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), c);
        QVERIFY(front().fit);
    }

    // The tiles and the template editor use the same rule for a file that isn't live.
    void fitsAssetFollowsTheRuleAndTheSetting()
    {
        QVERIFY(!m_player->fitsAsset("default", "image"));
        QVERIFY(m_player->fitsAsset("fit", "video"));
        m_player->setFillMode("fit");
        QVERIFY(m_player->fitsAsset("default", "image"));
        QVERIFY(!m_player->fitsAsset("default", "video"));
        QVERIFY(!m_player->fitsAsset("fill", "image"));
        QVERIFY(!m_player->fitsAsset("", ""));   // no file
    }

    // A video that plays once shows its time left, rounded up like the stage timers (#563).
    // The text changes once per second shown, however often the position changes.
    void aVideoThatPlaysOnceShowsItsTimeLeft()
    {
        const QUuid a = add(true, "/media/a");
        m_playOnce << a;
        QCOMPARE(m_player->timeLeft(), QString());
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::timeLeftChanged);
        show(a, kCut);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:30"));
        QCOMPARE(changed.count(), 1);

        for (int ms = 100; ms < 1'000; ms += 100)
            m_player->seek(ms);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:30"));
        QCOMPARE(changed.count(), 1);
        m_player->seek(1'000);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:29"));
        QCOMPARE(changed.count(), 2);

        m_player->seek(29'999);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:01"));
        m_player->seek(12'000);   // a scrub back
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:18"));

        sourceFor("/media/a")->setLength(4'000'000);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("1:06:28"));
    }

    // A looping video has no end, and neither does a still or a color (#563).
    void onlyAVideoWithAnEndShowsItsTimeLeft()
    {
        const QUuid a = add(true, "/media/a"), still = add(false, "/media/still");
        show(a, kCut);
        QCOMPARE(m_player->timeLeft(), QString());
        m_player->setAtEnd(a, MediaAsset::AtEnd::Hold);   // the loop button, while it plays
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:30"));
        m_player->setAtEnd(a, MediaAsset::AtEnd::Loop);
        QCOMPARE(m_player->timeLeft(), QString());

        m_player->setAtEnd(a, MediaAsset::AtEnd::Hold);
        show(still, kCut);
        QCOMPARE(m_player->timeLeft(), QString());
        QVERIFY(m_live->setBackground(BackgroundRef::solid("#0000FF"), kCut));
        QCOMPARE(m_player->timeLeft(), QString());
    }

    void aPausedVideoKeepsItsTimeLeft()
    {
        const QUuid a = add(true, "/media/a");
        m_playOnce << a;
        show(a, kCut);
        m_player->seek(10'000);
        QVERIFY(m_live->toggleBackgroundPaused());
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:20"));
        m_player->seek(25'000);   // scrubbed while paused
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:05"));
        QVERIFY(m_live->toggleBackgroundPaused());
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:05"));
    }

    // After the last frame there is no time left, even if the position stopped just short of the
    // length. Scrubbing back or playing the video again brings the time left back.
    void anEndedVideoShowsNoTimeLeft()
    {
        const QUuid a = add(true, "/media/a");
        m_playOnce << a;
        show(a, kCut);
        m_player->seek(29'960);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:01"));
        sourceFor("/media/a")->end();
        QCOMPARE(m_player->timeLeft(), QString());

        m_player->seek(10'000);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:20"));
        sourceFor("/media/a")->end();
        QVERIFY(m_live->toggleBackgroundPaused());
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:30"));
    }

    void aVideoWithNoKnownLengthShowsNoTimeLeft()
    {
        const QUuid a = add(true, "/media/a");
        m_playOnce << a;
        show(a, kCut);
        sourceFor("/media/a")->setLength(0);
        QCOMPARE(m_player->timeLeft(), QString());
        m_player->seek(2'000);
        QCOMPARE(m_player->timeLeft(), QString());
        sourceFor("/media/a")->setLength(30'000);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:28"));
    }

    // A cleared video keeps playing unseen, so its time left disappears at once. When it comes back,
    // it matches the video's current position.
    void aClearedVideoShowsNoTimeLeft()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kFade);
        m_live->clearBackground();
        QCOMPARE(m_player->timeLeft(), QString());
        m_player->seek(10'000);
        QCOMPARE(m_player->timeLeft(), QString());
        m_live->showBackground();
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:20"));

        // A pick shows the layer again, but never the cleared video's time left.
        m_live->clearBackground();
        QTRY_COMPARE(m_player->opacity(), 0.0);
        QSignalSpy changed(m_player.get(), &BackgroundPlayer::timeLeftChanged);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QTRY_VERIFY(sourceFor("/media/b"));
        QCOMPARE(m_player->timeLeft(), QString());
        QCOMPARE(changed.count(), 0);
        sourceFor("/media/b")->length = 60'000;
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(m_player->timeLeft(), QStringLiteral("1:00"));
    }

    // Black and the logo cover the video but don't stop it, so it is still about to end.
    void blackAndTheLogoKeepTheTimeLeft()
    {
        const QUuid a = add(true, "/media/a"), logo = add(false, "/media/logo");
        m_playOnce << a;
        show(a, kCut);
        QVERIFY(m_live->goToBlack());
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:30"));
        QVERIFY(!sourceFor("/media/a")->isPaused);
        m_player->seek(5'000);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:25"));
        m_live->setLogo(logo);
        QVERIFY(m_live->goToLogo());
        QCOMPARE(m_live->cover(), LiveState::Cover::Logo);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:25"));
        QVERIFY(!sourceFor("/media/a")->isPaused);
    }

    // The time left is for the video on screen. A video that is still loading, or that a dip hasn't
    // brought in yet, doesn't show one.
    void theTimeLeftFollowsTheVideoOnScreen()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kCut);
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), Transition{TransitionKind::Dip, 400}));
        sourceFor("/media/b")->length = 90'000;
        sourceFor("/media/b")->seek(0);
        QCOMPARE(m_player->timeLeft(), QStringLiteral("0:30"));
        sourceFor("/media/b")->becomeReady();
        QCOMPARE(front().opacity, 0.0);
        QCOMPARE(m_player->timeLeft(), QString());
        QTRY_COMPARE(m_player->timeLeft(), QStringLiteral("1:30"));
        QVERIFY(front().opacity > 0);
    }

    // A fade shows the new video from its start, so the box on the stage never blinks empty between two
    // videos that play once (#563).
    void aFadeGoesStraightToTheNewVideosTimeLeft()
    {
        const QUuid a = add(true, "/media/a"), b = add(true, "/media/b");
        m_playOnce << a << b;
        show(a, kCut);
        QStringList shown;
        connect(m_player.get(), &BackgroundPlayer::timeLeftChanged, this, [&] { shown << m_player->timeLeft(); });
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kFade));
        sourceFor("/media/b")->length = 90'000;
        sourceFor("/media/b")->becomeReady();
        QVERIFY(m_player->changing());
        QTRY_VERIFY(!m_player->changing());
        QCOMPARE(shown, QStringList{"1:30"});
    }

    // #361: fade_background clears and shows the layer with a fade as long as the layer's
    // transition, and fades even when the transition is a cut.
    void fadeBackgroundFadesEvenACut()
    {
        const QUuid a = add(true, "/media/a");
        show(a, Transition{TransitionKind::Cut, 300});
        QVERIFY(m_live->fadeBackground());
        QVERIFY(m_player->opacity() > 0);   // not cut
        QTRY_VERIFY(m_player->opacity() > 0 && m_player->opacity() < 1);
        QTRY_COMPARE(m_player->opacity(), 0.0);
        QCOMPARE(running(), QStringList{"/media/a"});   // cleared, not stopped

        QVERIFY(m_live->fadeBackground());
        QTRY_VERIFY(m_player->opacity() > 0 && m_player->opacity() < 1);
        QTRY_COMPARE(m_player->opacity(), 1.0);

        m_live->clearBackground();   // the layer's own clear still cuts
        QCOMPARE(m_player->opacity(), 0.0);
    }

    // #414: Clear and Show fade the whole layer with a dip or a push, as with a fade.
    void aDipOrPushClearFadesTheLayer_data()
    {
        QTest::addColumn<TransitionKind>("kind");
        QTest::newRow("dip") << TransitionKind::Dip;
        QTest::newRow("push") << TransitionKind::Push;
    }
    void aDipOrPushClearFadesTheLayer()
    {
        QFETCH(TransitionKind, kind);
        const QUuid a = add(true, "/media/a");
        show(a, Transition{kind, 1000});
        m_live->clearBackground();
        QTRY_VERIFY(m_player->opacity() > 0 && m_player->opacity() < 1);
        QTRY_COMPARE(m_player->opacity(), 0.0);
        m_live->showBackground();
        QTRY_VERIFY(m_player->opacity() > 0 && m_player->opacity() < 1);
        QTRY_COMPARE(m_player->opacity(), 1.0);
    }

    void fadeBackgroundNeverCutsAZeroLengthTransition()
    {
        const QUuid a = add(true, "/media/a");
        show(a, Transition{TransitionKind::Fade, 0});
        QVERIFY(m_live->fadeBackground());
        QTRY_VERIFY(m_player->opacity() > 0 && m_player->opacity() < 1);
        QTRY_COMPARE(m_player->opacity(), 0.0);
    }

    // #361: the scrubber's entry point reaches the player. Play/pause and Fade run commands, so
    // their smoke tests are in tst_operator.
    void theScrubberSeeksTheBackground()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        QQmlEngine engine;
        std::unique_ptr<QObject> root = transportWindow(engine);
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));

        QQuickItem *scrubber = findItem(window->contentItem(), "backgroundScrubber");
        QVERIFY(scrubber);
        m_player->seek(20'000);
        QTRY_COMPARE(scrubber->property("value").toDouble(), 20'000.0);
        // While pressed, the slider keeps the video's position rather than jumping to 0:00.
        QTest::mousePress(window, Qt::LeftButton, {}, centreOf(*scrubber));
        QCOMPARE(scrubber->property("value").toDouble(), 20'000.0);
        QTest::mouseRelease(window, Qt::LeftButton, {}, centreOf(*scrubber));
        const qint64 at = sourceFor("/media/a")->at;
        QVERIFY2(qAbs(at - 15'000) < 3'000, qPrintable(QString::number(at)));   // about halfway
    }

    // #506: the volume slider reaches the player. The mute button runs mute_background, so its smoke
    // test is in tst_operator.
    void theVolumeSliderSetsThePlayersVolume()
    {
        const QUuid a = add(true, "/media/a");
        show(a, kCut);
        QQmlEngine engine;
        std::unique_ptr<QObject> root = transportWindow(engine);
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));

        QQuickItem *volume = findItem(window->contentItem(), "backgroundVolume");
        QVERIFY(volume);
        QCOMPARE(volume->property("value").toDouble(), 1.0);
        QTest::mouseClick(window, Qt::LeftButton, {}, centreOf(*volume));
        QVERIFY2(qAbs(m_player->volume() - 0.5) < 0.1, qPrintable(QString::number(m_player->volume())));
        m_player->setVolume(0.2);
        QCOMPARE(volume->property("value").toDouble(), 0.2);
    }

    void aPlayerMadeLaterShowsWhatsLive()
    {
        const QUuid a = add(false, "/media/a");
        m_live->setBackground(BackgroundRef::media(a), kCut);
        m_live->clearBackground();
        m_player.reset();
        m_sources.clear();
        m_player = std::make_unique<BackgroundPlayer>(m_live.get(), [this](MediaAsset::Kind kind) {
            auto source = std::make_unique<FakeSource>(kind);
            m_sources << source.get();
            return std::unique_ptr<BackgroundSource>(std::move(source));
        });
        QCOMPARE(m_player->opacity(), 0.0);
        sourceFor("/media/a")->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), a);
    }

    // #261: still scaling is saved, and the app's player reads it at the next start. The test goes
    // through the QML engine because the singleton's factory loads and saves the setting, so real
    // adapters run here.
    void theFillModeIsSavedAndTheNextStartReadsIt()
    {
        const auto restore = qScopeGuard([] { QSettings().remove("background/fillMode"); });
        {
            QQmlEngine engine;
            auto *player = engine.singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
            QVERIFY(player);
            QCOMPARE(player->fillMode(), QStringLiteral("fill"));
            player->setFillMode("fit");
            QCOMPARE(QSettings().value("background/fillMode").toString(), QStringLiteral("fit"));
        }
        QQmlEngine engine;
        auto *next = engine.singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
        QVERIFY(next);
        QCOMPARE(next->fillMode(), QStringLiteral("fit"));
    }

    void theVolumeIsSavedAndTheNextStartReadsIt()
    {
        const auto restore = qScopeGuard([] { QSettings().remove("background/volume"); });
        {
            QQmlEngine engine;
            auto *player = engine.singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
            QVERIFY(player);
            QCOMPARE(player->volume(), 1.0);
            player->setVolume(0.25);
            QCOMPARE(QSettings().value("background/volume").toDouble(), 0.25);
        }
        QQmlEngine engine;
        auto *next = engine.singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
        QVERIFY(next);
        QCOMPARE(next->volume(), 0.25);
    }

    // The still adapter's decoding (#98): at output size, never full resolution, turned as
    // the photo's EXIF says.
    void aHugeImageDecodesAtOutputSize()
    {
        QTemporaryDir dir;
        QImage huge(6000, 4000, QImage::Format_Grayscale8);
        huge.fill(128);
        const QString path = write(dir.filePath("huge.jpg"), jpeg(huge));
        QVERIFY(!path.isEmpty());
        const StillImage still = decodeStill(path, QSize(1920, 1080));
        QVERIFY2(still.error.isEmpty(), qPrintable(still.error));
        QCOMPARE(still.image.size(), QSize(1920, 1280));   // covers 1920 x 1080 at 3:2
    }

    // A panorama covering the output would overrun a GPU texture; it's capped at 8192 a side,
    // and at four times the output's pixels, keeping as much of its height as it can.
    void aPanoramaIsCappedAtTheTextureLimit()
    {
        QTemporaryDir dir;
        QImage wide(20000, 1500, QImage::Format_Grayscale8);
        wide.fill(90);
        const QString path = write(dir.filePath("wide.jpg"), jpeg(wide));
        const QSize size = decodeStill(path, QSize(1920, 1080)).image.size();
        QVERIFY2(size.width() == 8192 && qAbs(size.height() - 614) <= 1, qPrintable(QStringLiteral("%1x%2").arg(size.width()).arg(size.height())));
    }

    void aTallOutputSizedBudgetCapsTheArea()
    {
        QTemporaryDir dir;
        QImage square(6000, 6000, QImage::Format_Grayscale8);
        square.fill(90);
        const QString path = write(dir.filePath("square.jpg"), jpeg(square));
        // Covering a 4000 x 500 output needs 4000 x 4000 (16 MP), over 4 x 2 MP: 2828 x 2828.
        const QSize size = decodeStill(path, QSize(4000, 500)).image.size();
        QVERIFY2(qAbs(size.width() - 2828) <= 2 && size.width() == size.height(),
                 qPrintable(QStringLiteral("%1x%2").arg(size.width()).arg(size.height())));
    }

    void aSmallImageIsNotEnlarged()
    {
        QTemporaryDir dir;
        QImage small(640, 480, QImage::Format_RGB32);
        small.fill(Qt::green);
        const QString path = write(dir.filePath("small.jpg"), jpeg(small));
        QCOMPARE(decodeStill(path, QSize(1920, 1080)).image.size(), QSize(640, 480));
    }

    void exifOrientationIsApplied()
    {
        QTemporaryDir dir;
        QImage stored(4000, 2000, QImage::Format_RGB32);   // left red, right blue
        stored.fill(Qt::red);
        QPainter(&stored).fillRect(2000, 0, 2000, 2000, Qt::blue);
        const QString path = write(dir.filePath("sideways.jpg"), withOrientation(jpeg(stored), 6));
        const StillImage still = decodeStill(path, QSize(1000, 1000));
        QVERIFY2(still.error.isEmpty(), qPrintable(still.error));
        QCOMPARE(still.image.size(), QSize(1000, 2000));   // shown upright: tall, then covering
        // Turned clockwise, the left (red) half is now on top.
        QVERIFY(QColor(still.image.pixel(500, 200)).red() > 200);
        QVERIFY(QColor(still.image.pixel(500, 1800)).blue() > 200);
    }

    void aDamagedImageSaysWhy()
    {
        QTemporaryDir dir;
        const QString path = write(dir.filePath("bad.jpg"), QByteArray("\xFF\xD8 not really a jpeg"));
        const StillImage still = decodeStill(path, QSize(1920, 1080));
        QVERIFY(still.image.isNull());
        QVERIFY(!still.error.isEmpty());
    }

private:
    QUuid add(bool video, const QString &path)
    {
        const QUuid id = QUuid::createUuid();
        m_media[id] = {video ? MediaAsset::Kind::Video : MediaAsset::Kind::Image, path};
        return id;
    }

    // A window with the background transport for m_player.
    std::unique_ptr<QObject> transportWindow(QQmlEngine &engine)
    {
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    id: win\n"
                          "    width: 400; height: 80; visible: true\n"
                          "    required property BackgroundPlayer player\n"
                          "    BackgroundTransport { anchors.fill: parent; player: win.player }\n"
                          "}\n",
                          {});
        std::unique_ptr<QObject> root(component.createWithInitialProperties({{"player", QVariant::fromValue(m_player.get())}}));
        if (!root)
            qWarning().noquote() << component.errorString();
        return root;
    }

    // Sets the background and lets it load.
    void show(const QUuid &id, const Transition &t)
    {
        QVERIFY(m_live->setBackground(BackgroundRef::media(id), t));
        if (FakeSource *s = sourceFor(m_media[id].second))
            s->becomeReady();
        QCOMPARE(m_player->showing().mediaAsset(), id);
        QTRY_VERIFY(!m_player->changing());
    }

    FakeSource *sourceFor(const QString &path) const
    {
        for (FakeSource *s : m_sources) {
            if (s->running && s->path == path)
                return s;
        }
        return nullptr;
    }

    QStringList running() const
    {
        QStringList out;
        for (FakeSource *s : m_sources) {
            if (s->running)
                out << s->path;
        }
        out.sort();
        return out;
    }

    int runningVideos() const
    {
        return int(std::count_if(m_sources.begin(), m_sources.end(),
                                 [](FakeSource *s) { return s->running && s->kind == MediaAsset::Kind::Video; }));
    }

    BackgroundSlot front() const { return m_player->frontSlot() == 0 ? m_player->slotA() : m_player->slotB(); }
    BackgroundSlot back() const { return m_player->frontSlot() == 0 ? m_player->slotB() : m_player->slotA(); }

    static Song song()
    {
        Song s;
        s.title = "Joy to the World";   // public domain
        s.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"Joy to the world", "Let earth receive her King",
                                                               "Let every heart", "Prepare Him room"}}};
        return s;
    }

    std::unique_ptr<LiveState> m_live;
    std::unique_ptr<BackgroundPlayer> m_player;
    QList<FakeSource *> m_sources;
    QHash<QUuid, std::pair<MediaAsset::Kind, QString>> m_media;
    QSet<QUuid> m_playOnce;   // the videos set to hold their last frame at the end
    QHash<QUuid, MediaAsset::Scaling> m_scaling;   // the files with their own scaling (#420)
};

QTEST_MAIN(BackgroundPlayerTest)
#include "tst_backgroundplayer.moc"
