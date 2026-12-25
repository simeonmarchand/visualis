#include "song/grouplist.h"

#include <QtTest>

using namespace visualis;

class GroupListTest : public QObject
{
    Q_OBJECT

private slots:
    void findsTheEntryALabelBelongsTo_data()
    {
        QTest::addColumn<QString>("label");
        QTest::addColumn<QString>("entry");
        QTest::newRow("same name") << "Chorus" << "Chorus";
        QTest::newRow("case and spelling") << "pre chorus" << "Pre-Chorus";
        QTest::newRow("numbered, entry has none") << "Verse 3" << "Verse";
        QTest::newRow("numbered entry first") << "Verse 2" << "Verse 2";
        QTest::newRow("language ignored") << "Spanish - Chorus" << "Chorus";
        QTest::newRow("custom name") << "spoken word" << "Spoken Word";
        QTest::newRow("no entry") << "Outro" << "";
    }

    void findsTheEntryALabelBelongsTo()
    {
        QFETCH(QString, label);
        QFETCH(QString, entry);
        const GroupMatcher list(GroupList{{"Verse", "#111111", "V"},   {"Verse 2", "#222222", "W"},
                                          {"Chorus", "#333333", "C"},  {"Pre-Chorus", "#444444", "P"},
                                          {"Spoken Word", "", "S"}});
        const GroupPreset *found = list.find(label);
        QCOMPARE(found ? found->name : QString(), entry);
    }

    // The duplicate-name check uses the same match as the lookups, so no entry is shadowed.
    void aNameIsTheSameGroupAsAnEntryItWouldMatch()
    {
        const GroupMatcher m(GroupList{{"Pre-Chorus", "", ""}, {"Chorus", "", ""}, {"Verse", "", ""}, {"Verse 1", "", ""}});
        QCOMPARE(m.sameAs("Pre Chorus"), 0);
        QCOMPARE(m.sameAs("Spanish - Chorus"), 1);
        QCOMPARE(m.sameAs("verse 1"), 3);
        QCOMPARE(m.sameAs("Verse 2"), -1);   // "Verse" would cover it, but the entry is its own
        QCOMPARE(m.sameAs("Chorus", 1), -1);   // itself
        QCOMPARE(m.sameAs("Bridge"), -1);
    }

    void colorsComeFromTheEntry()
    {
        const GroupMatcher list(GroupList{{"Verse", "#111111", "V"}, {"Tag", "", "T"}});
        QCOMPARE(list.color("Verse 4"), "#111111");
        QCOMPARE(list.color("Tag"), "");
        QCOMPARE(list.color("Chorus"), "");
    }

    void hotKeysComeFromTheEntryElseTheFirstLetter()
    {
        const GroupMatcher list(GroupList{{"Verse", "", "A"}, {"Tag", "", ""}});
        QCOMPARE(list.hotKey("Verse 1"), "A");
        QCOMPARE(list.hotKey("Tag"), "");          // the list took its key away
        QCOMPARE(list.hotKey("chorus 2"), "C");     // no entry: as before #429
        QCOMPARE(list.hotKey("1 Corinthians"), "");
        QCOMPARE(list.hotKey(""), "");
    }

    void hotKeysAreOneLetter()
    {
        QCOMPARE(normalizedHotKey("c"), "C");
        QCOMPARE(normalizedHotKey(" Z "), "Z");
        QCOMPARE(normalizedHotKey("CC"), "");
        QCOMPARE(normalizedHotKey("1"), "");
        QCOMPARE(normalizedHotKey("é"), "");
        QCOMPARE(normalizedHotKey(""), "");
    }

    // The built-in list keeps the colors that new groups got before #429.
    void builtInListMatchesTheOldDefaults_data()
    {
        QTest::addColumn<QString>("label");
        QTest::addColumn<QString>("color");
        QTest::addColumn<QString>("key");
        QTest::newRow("verse") << "Verse 2" << "#4A90E2" << "V";
        QTest::newRow("chorus") << "Chorus" << "#E05263" << "C";
        QTest::newRow("post-chorus") << "Post-Chorus" << "#E05263" << "P";
        QTest::newRow("pre-chorus") << "PreChorus" << "#27AE60" << "P";
        QTest::newRow("bridge") << "Bridge 1" << "#9B51E0" << "B";
        QTest::newRow("tag") << "Tag" << "#27AE60" << "T";
        QTest::newRow("intro") << "Intro" << "#E2A03F" << "I";
        QTest::newRow("instrumental") << "Instrumental" << "#E2A03F" << "I";
        QTest::newRow("custom") << "Spoken Word" << "" << "S";
    }

    void builtInListMatchesTheOldDefaults()
    {
        QFETCH(QString, label);
        QFETCH(QString, color);
        QFETCH(QString, key);
        QCOMPARE(GroupMatcher(builtInGroups()).color(label), color);
        QCOMPARE(defaultGroupColor(label), color);
        QCOMPARE(GroupMatcher(builtInGroups()).hotKey(label), key);
    }

    void jsonRoundTrips()
    {
        const GroupList list{{"Verse", "#111111", "V"}, {"Spoken Word", "", ""}};
        const SavedGroups read = groupListFromJson(groupListToJson(list));
        QCOMPARE(read.groups, list);
        QVERIFY(read.warnings.isEmpty() && read.error.isEmpty());
        const SavedGroups emptied = groupListFromJson(groupListToJson({}));   // every entry removed
        QCOMPARE(emptied.groups, GroupList());
        QCOMPARE(emptied.error, QString());
    }

    // #610. The built-in list stands in, and the error keeps the caller from saving it over the stored text.
    void anUnusableListGivesTheBuiltInOneAndAnError()
    {
        for (const QString json : {"not json", "{}", "[7, {}]"}) {
            const SavedGroups read = groupListFromJson(json);
            QCOMPARE(read.groups, builtInGroups());
            QVERIFY2(!read.error.isEmpty(), qPrintable(json));
        }
    }

    void unusableEntriesAreSkippedAndWrittenBack()
    {
        const QString json = R"([{"name": "Verse", "color": "blue", "hotKey": "VV"},
                                 {"color": "#123456"}, 7,
                                 {"name": "Chorus", "color": "#e05263", "hotKey": "c"}])";
        const SavedGroups read = groupListFromJson(json);
        QCOMPARE(read.groups, (GroupList{{"Verse", "", ""}, {"Chorus", "#E05263", "C"}}));
        QCOMPARE(read.warnings.size(), 4);   // the color, the key, the nameless entry, the 7
        QCOMPARE(read.error, QString());
        QCOMPARE(read.skipped.size(), 2);
        QCOMPARE(groupListFromJson(groupListToJson(read.groups, read.skipped)).skipped, read.skipped);
    }
};

QTEST_GUILESS_MAIN(GroupListTest)
#include "tst_grouplist.moc"
