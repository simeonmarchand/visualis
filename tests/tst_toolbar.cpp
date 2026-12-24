#include "operatorharness.h"

#include "library/churchlogo.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

// Tests the toolbar's Clear All (#582). tst_outputdisplays checks that the toolbar fits a narrow window.
class ToolbarTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // The toolbar's Clear All (#582) has the same words, look and place in every mode. It is lit while
    // there is something to clear, and it names the cover that hides the live state. Esc clears only in
    // Show mode, so the tooltip names Esc only in that mode.
    void theToolbarsClearAllIsTheSameInEveryMode()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(importImage("Logo")));
        item(window, "editView")->setProperty("available", true);
        QQuickItem *button = item(window, "toolbarClearAll");
        QQuickItem *tag = item(window, "toolbarClearAllTag");
        auto *tip = window->findChild<QObject *>("toolbarClearAllTip");
        QVERIFY(tip);
        const auto lit = [&] { return button->property("layerActive").toBool(); };
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        const auto snapshot = [&](const QString &name) {
            for (int width : {900, 1400}) {
                if (dir.isEmpty())
                    return;
                window->resize(width, 800);
                QTRY_COMPARE(qRound(item(window, "operatorToolbar")->width()), width);
                QTest::qWait(150);   // the colors' animations
                window->grabWindow().save(dir + QStringLiteral("/%1-%2.png").arg(name).arg(width));
            }
        };
        for (const QString &mode : {"show", "edit", "reflow", "theme"}) {
            QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode)));
            QCOMPARE(window->property("mode").toString(), mode);
            window->grabWindow();   // runs the layouts' polish
            QVERIFY(button->isVisible());
            QCOMPARE(button->property("text").toString(), QStringLiteral("Clear All"));
            QCOMPARE(tip->property("shortcutText").toString(), mode == "show" ? QStringLiteral("Esc") : QString());
            // Clear All is always at the toolbar's right margin.
            QCOMPARE(qRound(window->width() - button->mapToScene(QPointF(button->width(), 0)).x()), 12);

            // Far enough from the rail toggle that a click just past the toggle doesn't clear anything.
            if (QQuickItem *toggle = item(window, "toggleRightRail"); toggle->isVisible()) {
                const qreal end = toggle->mapToScene(QPointF(toggle->width(), 0)).x();
                QVERIFY2(button->mapToScene(QPointF()).x() - end >= 18, qPrintable(mode));
            }

            QVERIFY(m_live->goToSlide(0));
            QVERIFY2(lit() && !tag->isVisible(), qPrintable(mode));
            snapshot(mode + "-live");
            click(window, button);
            QVERIFY2(m_live->textCleared() && !lit(), qPrintable(mode));
            QVERIFY(button->isEnabled());
            snapshot(mode + "-cleared");

            // A cover lights Clear All even when nothing is under the cover.
            m_live->goToBlack();
            QVERIFY2(lit() && tag->isVisible(), qPrintable(mode));
            QCOMPARE(tag->property("text").toString(), QStringLiteral("BLACK"));
            snapshot(mode + "-black");
            m_live->goToLogo();
            QVERIFY(lit());
            QCOMPARE(tag->property("text").toString(), QStringLiteral("LOGO"));
            window->grabWindow();
            click(window, button);
            QCOMPARE(m_live->cover(), visualis::LiveState::Cover::None);
            QVERIFY2(!lit() && !tag->isVisible(), qPrintable(mode));
        }
    }

    // Clear All keeps one width (#582). If it grew under black or the logo, it would move the pills and
    // the right rail toggle, and a click meant for one of them could clear everything.
    void nothingInTheToolbarMovesWhenTheLiveStateChanges_data()
    {
        QTest::addColumn<int>("width");
        QTest::newRow("900") << 900;
        QTest::newRow("1400") << 1400;
    }
    void nothingInTheToolbarMovesWhenTheLiveStateChanges()
    {
        QFETCH(int, width);
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(importImage("Logo")));
        window->resize(width, 800);
        QTRY_COMPARE(qRound(item(window, "operatorToolbar")->width()), width);

        const auto places = [&] {
            window->grabWindow();   // runs the layouts' polish
            QMap<QString, QRectF> found;
            for (const char *name : {"modeShowButton", "modeEditButton", "modeReflowButton", "modeThemeButton",
                                     "toolbarEditStageButton", "globalSearchField", "midiActivityLight",
                                     "audienceOutputToggle", "stageOutputToggle", "outputDisplaySettings",
                                     "toggleRightRail", "toolbarClearAll"}) {
                const QQuickItem *i = item(window, name);
                found[name] = i->mapRectToScene(QRectF(0, 0, i->width(), i->height()));
            }
            return found;
        };
        const QMap<QString, QRectF> live = places();
        const auto moved = [&] {
            QStringList names;
            const QMap<QString, QRectF> now = places();
            for (auto it = live.cbegin(); it != live.cend(); ++it) {
                if (now[it.key()] != it.value())
                    names << it.key();
            }
            return names.join(", ");
        };
        m_live->clearAll();
        QCOMPARE(moved(), QString());
        m_live->goToBlack();
        QCOMPARE(moved(), QString());
        m_live->goToLogo();
        QCOMPARE(moved(), QString());
    }
};

QTEST_MAIN(ToolbarTest)
#include "tst_toolbar.moc"
