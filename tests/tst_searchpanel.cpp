#include "operatorharness.h"

#include "library/globalsearch.h"
#include "library/medialibrary.h"
#include "library/songeditor.h"

#include <QImage>

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The toolbar search (#160): Cmd+F, the SearchPanel popover off the field, and its Open,
// Add to service and Show actions. A result never goes live without Show.
class SearchPanelTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }
    void init()
    {
        QVERIFY(initHarness());
        m_search = m_engine->singletonInstance<GlobalSearch *>("Visualis.Ui", "GlobalSearch");
        QVERIFY(m_search);
    }
    void cleanup() { m_engine.reset(); }

    // Cmd+F reaches the field from any mode; the panel it opens isn't a dialog, so it
    // doesn't hold the keys (the field does, while it has focus).
    void commandFFocusesTheSearchFromAnyMode()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        typeText(window, "grace");
        QCOMPARE(m_search->query(), QStringLiteral("grace"));
        QTRY_VERIFY(panel(window)->property("visible").toBool());
        QVERIFY(!window->property("dialogOpen").toBool());
        QTest::keyClick(window, Qt::Key_Down);   // walks the results, not the slides
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 0);

        QTest::keyClick(window, Qt::Key_Escape);
        item(window, "editView")->setProperty("available", true);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "edit")));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
    }

    // Esc leaves the field and closes the panel; it's the next Esc, with no field focused,
    // that clears the output.
    void escClosesThePanelWithoutClearing()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *field = searchFor(window, "grace");
        QTRY_VERIFY(panel(window)->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!field->hasActiveFocus());
        QTRY_VERIFY(!panel(window)->property("visible").toBool());
        QVERIFY(!m_live->textCleared() && !m_live->backgroundCleared());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
    }

    // A click elsewhere does what it does, closes the panel and leaves the field, so the
    // keys drive the output again.
    void aClickOutsideClosesThePanelAndLeavesTheField()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *field = searchFor(window, "grace");
        QTRY_VERIFY(panel(window)->property("visible").toBool());

        click(window, item(window, "toggleRightRail"));
        QVERIFY(!window->property("rightRailVisible").toBool());   // the click still lands
        QTRY_VERIFY(!panel(window)->property("visible").toBool());
        QVERIFY(!field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Results come grouped as Songs, Media, Services and Items, with a group's total when
    // the panel shows only the first 50. A song found by its lyrics shows the line, and a
    // search that finds nothing says so.
    void resultsAreGroupedWithTotalsAndLyricSnippets()
    {
        for (int i = 1; i <= 55; ++i)
            QVERIFY(m_songs->createFromPaste(QStringLiteral("Hymn %1").arg(i), "Verse 1\nHoly holy holy\n"));
        const QString grace = makeSongs({"Amazing Grace"}).value(0);
        QVERIFY(m_services->createService("Grace Sunday"));
        QVERIFY(m_services->addSong(grace));
        importImage("Grace");
        QQuickWindow *window = activeOperatorWindow();

        QQuickItem *field = searchFor(window, "grace");
        for (const char *group : {"songs", "media", "services", "items"})
            QVERIFY2(item(window, QStringLiteral("searchGroup_%1").arg(group)), group);
        QCOMPARE(item(window, "searchCount_songs")->property("text").toString(), QString());

        field->setProperty("text", "hymn");
        QTRY_COMPARE(item(window, "searchCount_songs")->property("text").toString(), QStringLiteral("50 of 55"));
        QQuickItem *media = findItem(window->contentItem(), "searchGroup_media");   // may be pooled
        QVERIFY(!media || !media->isVisible());

        field->setProperty("text", "nothing like this");
        QTRY_VERIFY(item(window, "searchEmpty")->isVisible());

        field->setProperty("text", "chains are");
        QTRY_COMPARE(snippet(window, "searchSong0"), QStringLiteral("My chains are gone / I've been set free"));
    }

    // Return opens the first result: a song opens in the editor. Nothing goes live.
    void returnOpensASongForEditingWithoutGoingLive()
    {
        const QString grace = makeSongs({"Amazing Grace"}).value(0);
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = searchFor(window, "amazing");
        item(window, "searchSong0");
        QTest::keyClick(window, Qt::Key_Return);

        QCOMPARE(window->findChild<SongEditor *>()->songId(), grace);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QVERIFY(!field->hasActiveFocus());
        QVERIFY(!m_live->hasSlide());
    }

    // Return before the typing pause is over searches first; the highlighted result is the
    // one opened if the new search still has it.
    void returnOpensTheHighlightedResultAfterSearchingAgain()
    {
        const QStringList ids = makeSongs({"Hymn One", "Hymn Two", "Psalm Two"});
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = searchFor(window, "o");
        item(window, "searchSong2");
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Down);   // Psalm Two
        field->setProperty("text", "two");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_search->songs().size(), 2);
        QCOMPARE(window->findChild<SongEditor *>()->songId(), ids[2]);
    }

    // Down moves to the next result; Return on an item opens its service and selects it.
    // A click on a service opens it. Nothing goes live.
    void openingAnItemOrServiceSelectsWithoutGoingLive()
    {
        const QString grace = makeSongs({"Amazing Grace"}).value(0);
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Welcome"));
        QVERIFY(m_services->addSong(grace));
        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QQuickWindow *window = activeOperatorWindow();

        QQuickItem *field = searchFor(window, "amazing");
        item(window, "searchItem0");
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_services->openId(), sunday);
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(!field->hasActiveFocus());

        searchFor(window, "evening");
        click(window, item(window, "searchService0"));
        QCOMPARE(m_services->openId(), evening);
        QVERIFY(!field->hasActiveFocus());
        QVERIFY(!m_live->hasSlide());
    }

    // Songs and media go into the open service from the panel, which stays up for the next.
    // With no service open there's nowhere to add them.
    void songsAndMediaAreAddedToTheOpenService()
    {
        makeSongs({"Amazing Grace"});
        importImage("Grace");
        QQuickWindow *window = activeOperatorWindow();
        QQuickItem *field = searchFor(window, "grace");
        QQuickItem *addSong = action(window, "searchSong0", "searchAdd");
        QQuickItem *addMedia = action(window, "searchMedia0", "searchAdd");
        QVERIFY(!addSong->isEnabled());

        QVERIFY(m_services->createService("Sunday"));
        QTRY_VERIFY(addSong->isEnabled());
        click(window, addSong);
        click(window, addMedia);
        QStringList titles;
        for (const QVariant &it : m_services->items())
            titles << it.toMap().value("kind").toString() + ":" + it.toMap().value("title").toString();
        QCOMPARE(titles, QStringList({"song:Amazing Grace", "media:Grace"}));
        QVERIFY(field->hasActiveFocus());
        QVERIFY(panel(window)->property("visible").toBool());
        QVERIFY(!m_live->hasSlide());
    }

    // Show switches to Show mode and takes a song live from its first slide, as a click on
    // its first tile would.
    void showTakesASongLiveInShowMode()
    {
        const QString grace = makeSongs({"Amazing Grace"}).value(0);
        makeSongs({"Other"});   // selected in the library, so Show has to pick Grace
        QQuickWindow *window = activeOperatorWindow();
        item(window, "editView")->setProperty("available", true);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "edit")));

        QQuickItem *field = searchFor(window, "amazing");
        click(window, action(window, "searchSong0", "searchShow"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QVERIFY(!field->hasActiveFocus());
        QCOMPARE(m_live->songId(), grace);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->itemIndex(), -1);   // from the library, not a service item
        QVERIFY(!item(window, "showView")->property("showsService").toBool());
    }

    // Show takes an item of the open service live; an item of another service can't be
    // shown from here (open it first).
    void showTakesAnOpenServiceItemLive()
    {
        const QString grace = makeSongs({"Amazing Grace"}).value(0);
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->addSong(grace));
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addHeader(m_services->openId(), "Welcome"));
        QVERIFY(m_services->addSong(grace));
        QQuickWindow *window = activeOperatorWindow();

        searchFor(window, "amazing");
        item(window, "searchItem1");
        const QVariantList items = m_search->items();
        const int sundayRow = items[0].toMap().value("serviceTitle") == "Sunday" ? 0 : 1;
        QVERIFY(!action(window, QStringLiteral("searchItem%1").arg(1 - sundayRow), "searchShow")->isEnabled());
        click(window, action(window, QStringLiteral("searchItem%1").arg(sundayRow), "searchShow"));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(item(window, "showView")->property("showsService").toBool());
    }

    // #163: opening service B from search (by clicking a result, or pressing Return) while
    // service A is live must not change A's content, background, or what Next does.
    void openingAnotherServiceFromSearchKeepsLiveContentBackgroundAndNext_data()
    {
        QTest::addColumn<bool>("useReturn");
        QTest::newRow("click") << false;
        QTest::newRow("return") << true;
    }

    void openingAnotherServiceFromSearchKeepsLiveContentBackgroundAndNext()
    {
        QFETCH(bool, useReturn);
        const QStringList songs = makeSongs({"Song One", "Song Two", "Song Three"});
        const QString eveningBg = importImage("Sunrise");

        QVERIFY(m_services->createService("Evening"));
        const QString evening = m_services->openId();
        QVERIFY(m_services->addSong(songs[2]));
        QVERIFY(m_services->setServiceBackground(evening, eveningBg));

        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addSong(songs[1]));

        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song One"));
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->backgroundId(), QString());
        const QString liveText = m_live->currentText();

        QQuickItem *field = searchFor(window, "evening");
        QQuickItem *row = item(window, "searchService0");
        if (useReturn)
            QTest::keyClick(window, Qt::Key_Return);
        else
            click(window, row);

        QCOMPARE(m_services->openId(), evening);
        QVERIFY(!field->hasActiveFocus());
        QCOMPARE(m_live->serviceIdString(), sunday);
        QCOMPARE(m_live->liveServiceIdString(), sunday);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song One"));
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->currentText(), liveText);
        QCOMPARE(m_live->backgroundId(), QString());

        // Advance within Sunday's first song: Evening's default background must not appear.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song One"));
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->backgroundId(), QString());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_live->backgroundId(), QString());

        // From Sunday's Song One's last slide, Next continues into Sunday's Song Two.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->songTitle(), QStringLiteral("Song Two"));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->backgroundId(), QString());
        QCOMPARE(m_services->openId(), evening);
    }

private:
    QQuickWindow *activeOperatorWindow()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // A result row's button, such as searchShow.
    static QQuickItem *action(QQuickWindow *window, const QString &row, const char *name)
    {
        QQuickItem *button = findItem(item(window, row), QString::fromLatin1(name));
        if (!button)
            qFatal("no %s on %s", name, qPrintable(row));
        return button;
    }

    static QString snippet(QQuickWindow *window, const QString &row)
    {
        QQuickItem *found = findItem(window->contentItem(), row);
        QQuickItem *text = found ? findItem(found, "searchSnippet") : nullptr;
        return text ? text->property("text").toString() : QString();
    }

    // Imports a one-colour image as `title`.png and returns its asset id.
    QString importImage(const QString &title)
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(Qt::red);
        const QString file = in.filePath(title + ".png");
        if (!image.save(file))
            qFatal("couldn't write the test image");
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        if (!media->importFiles({QUrl::fromLocalFile(file)}) || !finished.wait(10'000))
            qFatal("the test image didn't import");
        for (const QVariant &a : media->assets())
            if (a.toMap().value("name").toString() == title + ".png")
                return a.toMap().value("id").toString();
        qFatal("no imported asset %s", qPrintable(title));
    }

    // Cmd+F and `text` typed into the toolbar search.
    static QQuickItem *searchFor(QQuickWindow *window, const QString &text)
    {
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        if (!QTest::qWaitFor([field] { return field->hasActiveFocus(); }))
            qFatal("the search field didn't take focus");
        typeText(window, text);
        return field;
    }

    static void typeText(QQuickWindow *window, const QString &text)
    {
        for (const QChar ch : text)
            QTest::keyClick(window, ch.toLatin1());
    }

    static QObject *panel(QQuickWindow *window)
    {
        QObject *found = window->findChild<QObject *>("searchPanel");
        if (!found)
            qFatal("no search panel");
        return found;
    }

    GlobalSearch *m_search = nullptr;
};

QTEST_MAIN(SearchPanelTest)
#include "tst_searchpanel.moc"
