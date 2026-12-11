#include "song/grouplist.h"
#include "song/lyricspaste.h"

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
        const GroupList list{{"Verse", "#111111", "V"},   {"Verse 2", "#222222", "W"},
                             {"Chorus", "#333333", "C"},  {"Pre-Chorus", "#444444", "P"},
                             {"Spoken Word", "", "S"}};
        const GroupPreset *found = findGroup(list, label);
        QCOMPARE(found ? found->name : QString(), entry);
    }

    void colorsComeFromTheEntry()
    {
        const GroupList list{{"Verse", "#111111", "V"}, {"Tag", "", "T"}};
        QCOMPARE(groupColor(list, "Verse 4"), "#111111");
        QCOMPARE(groupColor(list, "Tag"), "");
        QCOMPARE(groupColor(list, "Chorus"), "");
    }

    void hotKeysComeFromTheEntryElseTheFirstLetter()
    {
        const GroupList list{{"Verse", "", "A"}, {"Tag", "", ""}};
        QCOMPARE(groupHotKey(list, "Verse 1"), "A");
        QCOMPARE(groupHotKey(list, "Tag"), "");          // the list took its key away
        QCOMPARE(groupHotKey(list, "chorus 2"), "C");     // no entry: as before #429
        QCOMPARE(groupHotKey(list, "1 Corinthians"), "");
        QCOMPARE(groupHotKey(list, ""), "");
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

    // The built-in list keeps the colors new groups got before #429.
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
        QCOMPARE(groupColor(builtInGroups(), label), color);
        QCOMPARE(defaultGroupColor(label), color);
        QCOMPARE(groupHotKey(builtInGroups(), label), key);
    }

    void jsonRoundTrips()
    {
        const GroupList list{{"Verse", "#111111", "V"}, {"Spoken Word", "", ""}};
        QStringList warnings;
        QCOMPARE(groupListFromJson(groupListToJson(list), &warnings), list);
        QVERIFY(warnings.isEmpty());
        QCOMPARE(groupListFromJson(groupListToJson({})), GroupList());   // every entry removed
    }

    void unreadableJsonFailsSoft()
    {
        QStringList warnings;
        QCOMPARE(groupListFromJson("not json", &warnings), builtInGroups());
        QCOMPARE(warnings.size(), 1);

        warnings.clear();
        const QString json = R"([{"name": "Verse", "color": "blue", "hotKey": "VV"},
                                 {"color": "#123456"}, 7,
                                 {"name": "Chorus", "color": "#e05263", "hotKey": "c"}])";
        QCOMPARE(groupListFromJson(json, &warnings),
                 (GroupList{{"Verse", "", ""}, {"Chorus", "#E05263", "C"}}));
        QCOMPARE(warnings.size(), 4);   // the color, the key, the nameless entry, the 7
    }
};

QTEST_GUILESS_MAIN(GroupListTest)
#include "tst_grouplist.moc"
