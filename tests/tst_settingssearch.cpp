#include "operatorharness.h"
#include "quickitems.h"
#include "ui/settingssearch.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QtTest>

class SettingsSearchTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        m_engine.reset();
    }

    void emptyOrWhitespaceQueryReturnsNoResults()
    {
        SettingsSearch index;
        QVERIFY(index.search(QString()).isEmpty());
        QVERIFY(index.search(QStringLiteral("   \t\n  ")).isEmpty());
    }

    void tabsListMatchesAllEightSettingsPanes()
    {
        const QStringList tabs = SettingsSearch::tabNames();
        QCOMPARE(tabs, QStringList({"Planning Center", "Bibles", "Displays", "MIDI",
                                    "Mappings", "Groups", "Labels", "General", "Backup"}));
    }

    void everyIndexedTabIsValidAndEveryTabIsSearchable()
    {
        SettingsSearch index;
        const QStringList tabs = index.tabs();
        const QSet<QString> tabSet(tabs.cbegin(), tabs.cend());

        for (const QString &tab : tabs) {
            const QVariantList results = index.search(tab);
            QVERIFY2(!results.isEmpty(), qPrintable(tab));
            bool foundOwnTab = false;
            for (const QVariant &v : results) {
                const QVariantMap row = v.toMap();
                const QString rowTab = row.value(QStringLiteral("tab")).toString();
                QVERIFY2(tabSet.contains(rowTab), qPrintable(rowTab));
                QVERIFY(!row.value(QStringLiteral("title")).toString().isEmpty());
                QVERIFY(!row.value(QStringLiteral("description")).toString().isEmpty());
                if (rowTab == tab)
                    foundOwnTab = true;
            }
            QVERIFY2(foundOwnTab, qPrintable(tab));
        }
    }

    void commonSettingsQueriesFindTheExpectedTab()
    {
        SettingsSearch index;
        struct Case {
            QString query;
            QString expectedTab;
            QString titleContains;
        };
        const QList<Case> cases = {
            {QStringLiteral("library folder"), QStringLiteral("General"), QStringLiteral("Library")},
            {QStringLiteral("ccli"), QStringLiteral("General"), QStringLiteral("CCLI")},
            {QStringLiteral("logo"), QStringLiteral("General"), QStringLiteral("Logo")},
            {QStringLiteral("still fit"), QStringLiteral("General"), QStringLiteral("Backgrounds")},
            {QStringLiteral("missing media"), QStringLiteral("General"), QStringLiteral("Missing media")},
            {QStringLiteral("api key"), QStringLiteral("Bibles"), QStringLiteral("API keys")},
            {QStringLiteral("fallback translation"), QStringLiteral("Bibles"), QStringLiteral("Translations")},
            {QStringLiteral("livestream"), QStringLiteral("Displays"), QStringLiteral("Livestream")},
            {QStringLiteral("stage template"), QStringLiteral("Displays"), QStringLiteral("Stage")},
            {QStringLiteral("mask"), QStringLiteral("Displays"), QStringLiteral("Mask")},
            {QStringLiteral("rounded corners"), QStringLiteral("Displays"), QStringLiteral("Mask")},
            {QStringLiteral("color bars"), QStringLiteral("Displays"), QStringLiteral("Test pattern")},
            {QStringLiteral("ableton"), QStringLiteral("MIDI"), QStringLiteral("MIDI")},
            {QStringLiteral("cue log"), QStringLiteral("MIDI"), QStringLiteral("Cue log")},
            {QStringLiteral("shortcut"), QStringLiteral("Mappings"), QStringLiteral("mappings")},
            {QStringLiteral("group color"), QStringLiteral("Groups"), QStringLiteral("Groups")},
            {QStringLiteral("slide label"), QStringLiteral("Labels"), QStringLiteral("Slide labels")},
            {QStringLiteral("personal access token"), QStringLiteral("Planning Center"), QStringLiteral("Planning Center")},
            {QStringLiteral("restore"), QStringLiteral("Backup"), QStringLiteral("Restore")},
            {QStringLiteral("backup schedule"), QStringLiteral("Backup"), QStringLiteral("schedule")},
        };

        for (const Case &c : cases) {
            const QVariantList results = index.search(c.query);
            QVERIFY2(!results.isEmpty(), qPrintable("No results for: " + c.query));
            const QVariantMap top = results.first().toMap();
            QCOMPARE(top.value(QStringLiteral("tab")).toString(), c.expectedTab);
            QVERIFY2(top.value(QStringLiteral("title")).toString().contains(c.titleContains, Qt::CaseInsensitive),
                     qPrintable(c.query + " -> " + top.value(QStringLiteral("title")).toString()));
        }
    }

    void headingMatchesRankAheadOfDescriptionAndKeywordMatches()
    {
        SettingsSearch index;
        // "library" appears in the title of "Library folder" and only in the description of
        // "Restore from backup", so "Library folder" must rank first.
        const QVariantList results = index.search(QStringLiteral("library"));
        QVERIFY(results.size() >= 2);
        QCOMPARE(results.first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Library folder"));
        QCOMPARE(results.first().toMap().value(QStringLiteral("tab")).toString(), QStringLiteral("General"));
    }

    void unknownQueryReturnsEmpty()
    {
        SettingsSearch index;
        QVERIFY(index.search(QStringLiteral("xyzzynothinghere")).isEmpty());
    }

    // UI smoke test: covers every search entry point in SettingsWindow (typing + click, Return,
    // Escape, Cmd+F shortcut, clicking a tab while searching, and bringToFront clearing search).
    void settingsSearchFieldFiltersAndJumpsToMatchingTab()
    {
        QVERIFY(initHarness());
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>(QStringLiteral("settingsWindow"));
        QVERIFY(settings);
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, QStringLiteral("Planning Center"))));

        QQuickItem *tabs = findItem(settings->contentItem(), QStringLiteral("settingsTabs"));
        QQuickItem *searchField = findItem(settings->contentItem(), QStringLiteral("settingsSearch"));
        QObject *findShortcut = settings->findChild<QObject *>(QStringLiteral("settingsSearchShortcut"));
        QVERIFY(tabs && searchField && findShortcut);
        QCOMPARE(tabs->property("currentIndex").toInt(), 0);
        QVERIFY(findShortcut->property("enabled").toBool());

        // 1. Typing + clicking a result jumps to its tab and clears the search.
        searchField->setProperty("text", QStringLiteral("restore"));
        QQuickItem *results = findItem(settings->contentItem(), QStringLiteral("settingsSearchResults"));
        QVERIFY(results);
        QTRY_VERIFY(results->isVisible());
        QTRY_VERIFY(results->property("count").toInt() >= 1);

        QQuickItem *firstRow = nullptr;
        QTRY_VERIFY((firstRow = findItem(results, QStringLiteral("settingsSearchResult0"))) != nullptr);
        QVERIFY(QMetaObject::invokeMethod(firstRow, "click"));

        QCOMPARE(searchField->property("text").toString(), QString());
        QCOMPARE(tabs->property("currentIndex").toInt(),
                 tabs->property("model").toStringList().indexOf(QStringLiteral("Backup")));
        QVERIFY(!results->isVisible());

        // 2. Cmd+F shortcut focuses searchField; Return opens the top result.
        QVERIFY(QMetaObject::invokeMethod(findShortcut, "activated"));
        QTRY_VERIFY(searchField->hasActiveFocus());
        searchField->setProperty("text", QStringLiteral("ccli"));
        QTRY_VERIFY(results->isVisible());
        QTest::keyClick(settings, Qt::Key_Return);
        QCOMPARE(searchField->property("text").toString(), QString());
        QCOMPARE(tabs->property("currentIndex").toInt(),
                 tabs->property("model").toStringList().indexOf(QStringLiteral("General")));

        // 3. Escape clears an active search.
        searchField->forceActiveFocus();
        searchField->setProperty("text", QStringLiteral("livestream"));
        QTRY_VERIFY(results->isVisible());
        QTest::keyClick(settings, Qt::Key_Escape);
        QCOMPARE(searchField->property("text").toString(), QString());
        QVERIFY(!results->isVisible());

        // 4. Activating a tab while searching clears the search and shows that tab.
        searchField->setProperty("text", QStringLiteral("midi"));
        QTRY_VERIFY(results->isVisible());
        const int groupsIndex = tabs->property("model").toStringList().indexOf(QStringLiteral("Groups"));
        QVERIFY(QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, groupsIndex)));
        QCOMPARE(searchField->property("text").toString(), QString());
        QCOMPARE(tabs->property("currentIndex").toInt(), groupsIndex);

        // 5. Opening Settings directly to another tab clears any search left in the field.
        searchField->setProperty("text", QStringLiteral("midi"));
        QTRY_VERIFY(results->isVisible());
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, QStringLiteral("Displays"))));
        QCOMPARE(searchField->property("text").toString(), QString());
        QCOMPARE(tabs->property("currentIndex").toInt(),
                 tabs->property("model").toStringList().indexOf(QStringLiteral("Displays")));
    }
};

QTEST_MAIN(SettingsSearchTest)
#include "tst_settingssearch.moc"
