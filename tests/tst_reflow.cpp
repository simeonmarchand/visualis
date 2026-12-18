#include "library/songeditor.h"
#include "operatorharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Reflow mode (#158, #185): the song's text, each group once in the song's group order, beside
// a preview of those slides that follows the text cursor. Nothing in it goes live.
class ReflowTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // The arrangement plays the Chorus three times; Reflow's text and preview show it once.
    void aRepeatedGroupShowsOnce()
    {
        QQuickWindow *window = reflowWindow();
        QCOMPARE(session(window)->previewSlides().size(), 7);   // the arrangement, for comparison
        QCOMPARE(lyricsText(window)->property("text").toString().count("[Chorus]"), 1);
        QCOMPARE(labels(window), (QStringList{"Verse 1", "Chorus", "Verse 2", "Verse 3", "Verse 3"}));
    }

    void theCursorPicksItsGroupsSlide_data()
    {
        QTest::addColumn<QString>("at");
        QTest::addColumn<int>("tile");
        QTest::newRow("Verse 1") << "first verse" << 0;
        QTest::newRow("Chorus") << "[Chorus]" << 1;
        QTest::newRow("Verse 3") << "third verse" << 3;
        QTest::newRow("Verse 3's second slide") << "its second slide" << 4;
    }
    void theCursorPicksItsGroupsSlide()
    {
        QFETCH(QString, at);
        QFETCH(int, tile);
        QQuickWindow *window = reflowWindow();
        putCursorAt(window, at);
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), tile);
        QTRY_VERIFY(tileInView(window, tile));
        QQuickItem *picked = placedItem(preview(window), tile);
        QVERIFY(picked);
        QTRY_VERIFY(picked->property("isSelected").toBool());
        for (int i = 0; i < labels(window).size(); ++i) {
            const QQuickItem *other = placedItem(preview(window), i);
            if (i != tile && other)   // a tile scrolled out of view may not exist
                QVERIFY(!other->property("isSelected").toBool());
        }
    }

    // Following the cursor is the preview's own: Edit's selected slides stay as they were.
    void theCursorLeavesEditsSelectionAlone()
    {
        QQuickWindow *window = reflowWindow();
        const QStringList before = session(window)->selectedKeys();
        putCursorAt(window, "third verse");
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), 3);
        QCOMPARE(session(window)->selectedKeys(), before);
    }

    // The save after a typing pause rebuilds the preview; it stays on the slide being edited.
    void theSlideStaysInViewAfterATypingPause()
    {
        QQuickWindow *window = reflowWindow();
        QVERIFY(!tileInView(window, 4));   // below the fold until the cursor goes there
        putCursorAt(window, "its second slide");
        QTRY_VERIFY(tileInView(window, 4));
        QTest::keyClick(window, 'x');
        QTRY_VERIFY(session(window)->lyrics().contains("xits second slide"));
        QTRY_VERIFY(tileInView(window, 4));
        QTest::qWait(100);   // and doesn't jump away a moment later
        QVERIFY(tileInView(window, 4));
    }

    // A group typed in is followed once the typing pause applies it.
    void aNewGroupIsFollowedOnceApplied()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *text = lyricsText(window);
        text->forceActiveFocus();
        text->setProperty("cursorPosition", text->property("length"));
        for (const char ch : QByteArray("\n\n[Bridge]\nnew")) {
            if (ch == '\n')
                QTest::keyClick(window, Qt::Key_Return);
            else
                QTest::keyClick(window, ch);
        }
        QTRY_COMPARE(labels(window).size(), 6);
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), 5);
    }

    // Typing on one slide, then on another, is two undo steps (#404): the cursor leaving the
    // slide ends the first.
    void typingOnAnotherSlideIsAnotherUndoStep()
    {
        QQuickWindow *window = reflowWindow();
        putCursorAt(window, "third verse");
        QTest::keyClick(window, 'x');
        QTRY_VERIFY(session(window)->lyrics().contains("xthird verse"));
        putCursorAt(window, "its second slide");
        QTest::keyClick(window, 'y');
        QTRY_VERIFY(session(window)->lyrics().contains("yits second slide"));
        window->contentItem()->forceActiveFocus();   // out of the text
        session(window)->undo();
        QVERIFY(!session(window)->lyrics().contains("yits second slide"));
        QVERIFY(session(window)->lyrics().contains("xthird verse"));
    }

    // A new slide being typed waits for the typing pause like any typing: its first key doesn't
    // apply the text at once (#404), so the step doesn't end one key into the slide.
    void typingANewSlideWaitsForThePause()
    {
        QQuickWindow *window = reflowWindow();
        const QString before = session(window)->lyrics();
        QQuickItem *text = lyricsText(window);
        text->forceActiveFocus();
        text->setProperty("cursorPosition", text->property("length"));
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, 'n');
        QCOMPARE(session(window)->lyrics(), before);   // not yet
        QTRY_VERIFY(session(window)->lyrics().endsWith("\n\nn"));
    }

    // Moving through the text never touches what's live, and the live keys stay off.
    void nothingGoesLive()
    {
        QQuickWindow *window = reflowWindow();
        QVERIFY(m_songs->goLive(0));
        const QString liveSong = m_live->songId();
        QVERIFY(!liveSong.isEmpty());
        for (const char *at : {"third verse", "its second slide", "[Chorus]"}) {
            putCursorAt(window, at);
            QTest::keyClick(window, Qt::Key_Down);
            QTest::keyClick(window, Qt::Key_Space);
        }
        QCOMPARE(m_live->songId(), liveSong);
        QCOMPARE(m_live->slideIndex(), 0);
    }

private:
    // A song with Chorus played three times; Verse 3 has two slides. Open in Reflow.
    QQuickWindow *reflowWindow()
    {
        if (!m_songs->createFromPaste("Repeats",
                                      "Verse 1\nThe first verse\n\nChorus\nSing it\n\nVerse 2\nThe second verse\n\nChorus\n\n"
                                      "Verse 3\nThe third verse\n\nAnd its second slide\n\nChorus\n"))
            qFatal("couldn't create the test song");
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        if (!QTest::qWaitFor([&] { return window->property("mode").toString() == "reflow" && session(window)->loaded(); }))
            qFatal("Reflow didn't open the song");
        // Laid out, as when the operator clicks into the text.
        if (!QTest::qWaitFor([&] { return preview(window)->height() > 0 && preview(window)->property("contentHeight").toReal() > preview(window)->height(); }))
            qFatal("the preview wasn't laid out");
        return window;
    }

    static QQuickItem *lyricsText(QQuickWindow *window) { return findItem(item(window, "reflowView"), "lyricsText"); }
    static QQuickItem *preview(QQuickWindow *window) { return item(window, "reflowPreview"); }
    static SongEditor *session(QQuickWindow *window)
    {
        return item(window, "reflowView")->property("session").value<SongEditor *>();
    }

    // Tile `index` exists and lies wholly within the preview's visible area.
    static bool tileInView(QQuickWindow *window, int index)
    {
        QQuickItem *view = preview(window);
        const QQuickItem *tile = placedItem(view, index);
        const qreal top = view->property("contentY").toReal();
        return tile && tile->isVisible() && tile->y() >= top && tile->y() + tile->height() <= top + view->height();
    }

    // The preview's group labels, tile by tile.
    static QStringList labels(QQuickWindow *window)
    {
        QStringList out;
        const QVariantList slides = preview(window)->property("model").toList();
        for (const QVariant &s : slides)
            out << s.toMap().value("groupLabel").toString();
        return out;
    }

    // As a click there would: the text has focus and the cursor is just before `before`.
    static void putCursorAt(QQuickWindow *window, const QString &before)
    {
        QQuickItem *text = lyricsText(window);
        const qsizetype at = text->property("text").toString().indexOf(before);
        if (at < 0)
            qFatal("no \"%s\" in the text: %s", qPrintable(before), qPrintable(text->property("text").toString()));
        text->forceActiveFocus();
        text->setProperty("cursorPosition", int(at));
    }
};

QTEST_MAIN(ReflowTest)
#include "tst_reflow.moc"
