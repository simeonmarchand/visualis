#include "live/commands.h"
#include "outputharness.h"

using namespace visualis;

// Tests what the audience sees while a macro runs (#428). It's the state before the macro, then the state after its
// last step.
class MacroScreenTest : public QObject, protected OutputHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(startEngine());
        openLibrary();
    }
    void cleanup() { closeOutputs(); }

    void noFrameShowsAStateBetweenTwoSteps_data()
    {
        QTest::addColumn<bool>("fades");
        QTest::newRow("cut") << false;
        QTest::newRow("fade") << true;
    }

    void noFrameShowsAStateBetweenTwoSteps()
    {
        QFETCH(bool, fades);
        const Transition change = fades ? Transition{TransitionKind::Fade, kLongFadeMs} : Transition{};
        Song song;
        song.title = "Three";
        song.groups = {Group{QUuid::createUuid(), "Verse", "", {"one", "two", "three"}}};
        song.arrangements = {Arrangement{QUuid::createUuid(), "Default", {song.groups[0].id}, {}}};
        QQuickWindow *w = output("audience");
        m_live->show(throughTemplate(song, [&](Template &t) {
            t.regions[0].style = plainBox();
            t.transitions = {change, change};
        }));
        m_live->pickBackground("#000000");
        QTRY_COMPARE(shownLyrics(w), "one");
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 2 * kLongFadeMs);
        const auto corner = [w] { return w->grabWindow().pixelColor(2, 2); };
        QTRY_COMPARE_WITH_TIMEOUT(corner(), QColor("#000000"), 2 * kLongFadeMs);

        // The words in each frame, read from its layers when the frame draws.
        QStringList drawn;
        connect(w, &QQuickWindow::afterAnimating, this, [&] {
            for (const char *name : {"lyricsA", "lyricsB"}) {
                const auto *words = w->findChild<QQuickItem *>(name);
                if (words && words->opacity() > 0 && !drawn.contains(words->property("text").toString()))
                    drawn << words->property("text").toString();
            }
        });
        const Macro macro{.id = QUuid::createUuid(), .name = "Sermon",
                          .steps = {{"next_slide"}, {"set_background", "#ff0000"}, {"next_slide"}, {"set_background", "#0000ff"}}};
        m_live->setMacros({macro});
        QVERIFY(runCommand(*m_live, "run_macro", macro.id.toString()));
        if (fades) {
            // The old slide and background fade out, so the first frames still show them.
            QTRY_VERIFY(visibleLyrics(w)->opacity() > 0.05);
            QCOMPARE(shownLyrics(w), "three");
            const auto *outgoing = w->findChild<QQuickItem *>(visibleLyrics(w)->objectName() == "lyricsA" ? "lyricsB" : "lyricsA");
            QCOMPARE(outgoing->property("text").toString(), "one");
            QVERIFY(outgoing->opacity() > 0);
        } else {
            QCOMPARE(corner(), QColor("#0000ff"));
            QCOMPARE(visibleLyrics(w)->opacity(), 1.0);
        }
        QList<QColor> seen;
        QTRY_VERIFY_WITH_TIMEOUT((seen << corner()).last() == QColor("#0000ff"), 2 * kLongFadeMs);
        QTRY_COMPARE_WITH_TIMEOUT(visibleLyrics(w)->opacity(), 1.0, 2 * kLongFadeMs);
        for (const QColor &c : seen)
            QVERIFY2(c.red() == 0, qPrintable("the first step's background was drawn: " + c.name()));
        QVERIFY2(!drawn.contains("two"), qPrintable(drawn.join(", ")));
        QCOMPARE(shownLyrics(w), "three");
    }
};

QTEST_MAIN(MacroScreenTest)
#include "tst_macroscreen.moc"
