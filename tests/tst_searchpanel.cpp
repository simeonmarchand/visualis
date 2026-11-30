#include "operatorharness.h"

#include "library/globalsearch.h"
#include "library/medialibrary.h"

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
    // the panel shows only the first 50. A song found by its lyrics shows the line.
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
        QVERIFY(!findItem(window->contentItem(), "searchGroup_media"));

        field->setProperty("text", "chains are");
        QTRY_COMPARE(snippet(window, "searchSong0"), QStringLiteral("My chains are gone / I've been set free"));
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

    static QString snippet(QQuickWindow *window, const QString &row)
    {
        QQuickItem *found = findItem(window->contentItem(), row);
        QQuickItem *text = found ? findItem(found, "searchSnippet") : nullptr;
        return text ? text->property("text").toString() : QString();
    }

    // Imports a one-colour image as `title`.png.
    void importImage(const QString &title)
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
