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

    void theCursorPicksItsGroupsSlide_data()
    {
        QTest::addColumn<QString>("at");
        QTest::addColumn<int>("tile");
        QTest::newRow("Chorus") << "[Chorus]" << 1;
        // The tile is 4 only while the preview shows each group once. The arrangement would put it at 5.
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

    // #578: the live slide's block has the same mark as in Show, in the text and in the preview. Showing,
    // changing or hiding the mark never moves the text, the caret or the scroll position, or interrupts typing.
    void theLiveSlidesBlockIsMarked()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *text = lyricsText(window);
        QQuickItem *mark = findItem(text, "reflowLive");
        QQuickItem *bar = item(window, "reflowOnScreenBar");
        QVERIFY(mark);
        putCursorAt(window, "second verse");
        QQuickItem *flickable = text->parentItem()->parentItem();
        const auto place = [&] {
            return QVariantList{text->mapToScene(QPointF()), text->width(), text->property("contentHeight"),
                                text->property("cursorPosition"), text->property("cursorRectangle"),
                                flickable->property("contentY"), text->hasActiveFocus()};
        };
        QTRY_COMPARE(preview(window)->property("pickedIndex").toInt(), 2);
        const QVariantList before = place();
        QVERIFY(!mark->isVisible());
        QVERIFY(!bar->isVisible());

        // The song plays Verse 1, Chorus, Verse 2, Chorus, Verse 3's two slides, Chorus.
        QVERIFY(m_songs->goLive(5));
        QTRY_VERIFY(mark->isVisible());
        QCOMPARE(mark->property("text").toString(), QStringLiteral("LIVE"));
        QCOMPARE(bar->property("text").toString(), QStringLiteral("On screen now"));
        QVERIFY(bar->isVisible());
        const int at = int(text->property("text").toString().indexOf("And its second slide"));
        QRectF line;
        QVERIFY(QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, line), Q_ARG(int, at)));
        QVERIFY2(qAbs(mark->y() + mark->height() / 2 - line.center().y()) <= 1, "the mark isn't on the slide's first line");
        QCOMPARE(place(), before);
        QCOMPARE(preview(window)->property("liveRow").toInt(), 4);

        m_live->clearText();
        QTRY_COMPARE(mark->property("text").toString(), QStringLiteral("CLEARED"));
        QCOMPARE(bar->property("text").toString(), QStringLiteral("Live, but cleared"));
        QCOMPARE(place(), before);

        QTest::keyClick(window, 'x');
        QVERIFY(text->property("text").toString().contains("xsecond verse"));
        QVERIFY(m_songs->goLive(0));
        QTRY_VERIFY(mark->y() < line.top());
        QVERIFY(text->property("text").toString().contains("xsecond verse"));
        QVERIFY(text->hasActiveFocus());
    }

    // Splitting a slide after the live one may hide the mark, but only until the typing pause applies the split.
    void splittingALaterSlideKeepsTheMark()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *mark = findItem(lyricsText(window), "reflowLive");
        QVERIFY(mark);
        QVERIFY(m_songs->goLive(4));   // Verse 3's first slide
        QTRY_VERIFY(mark->isVisible());
        putCursorAt(window, "second slide");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(session(window)->lyrics().contains("And its\n\nsecond slide"));
        QTRY_VERIFY(mark->isVisible());
    }

    // A song live from the library stays as it went live (#44). Splitting a slide before the live one gives
    // the live slide's key to a different slide. That slide must not say LIVE, before or after the typing pause.
    void splittingAnEarlierSlideMarksNoOtherSlide()
    {
        QQuickWindow *window = reflowWindow();
        QQuickItem *text = lyricsText(window);
        QQuickItem *mark = findItem(text, "reflowLive");
        QVERIFY(mark);
        QVERIFY(m_songs->goLive(5));   // Verse 3's second slide
        QTRY_VERIFY(mark->isVisible());
        putCursorAt(window, "third verse");
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(!mark->isVisible());
        QTRY_VERIFY2(session(window)->lyrics().contains("The\n\nthird verse"), qPrintable(session(window)->lyrics()));
        QTRY_COMPARE(preview(window)->property("liveRow").toInt(), -1);
        QVERIFY(!mark->isVisible());
        QVERIFY(item(window, "reflowOnScreenBar")->isVisible());   // the song is still on screen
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
