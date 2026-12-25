#include "input/inputmappings.h"
#include "library/grouplibrary.h"
#include "library/songlibrary.h"
#include "otherprogram.h"
#include "song/slidelist.h"
#include "song/songstore.h"
#include "unreadabletable.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

// The settings that a library stores as one text and the app edits (GuardedSetting). They are the mapping
// profiles and the group list. When the text can't be read, nothing is saved over it (#610).
class UnreadSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QSettings().clear();
        QVERIFY(m_dir.isValid());
        m_folder = m_dir.filePath(QString::number(++m_n));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
        m_mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        m_groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(m_mappings && m_groups);
    }

    void cleanup() { m_engine.reset(); }

    // #610. When the saved profiles are damaged, the default keys are used, and no edit saves them over the
    // stored text.
    void damagedProfilesAreNeverSavedOver()
    {
        QVERIFY(m_songs->library()->setSetting("input_mappings", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read.*damaged"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(!m_mappings->keyRows().isEmpty());
        QVERIFY2(m_mappings->readProblem().contains("damaged"), qPrintable(m_mappings->readProblem()));
        QVERIFY(m_mappings->damaged());

        const auto refused = [&](bool done) {
            const bool ok = !done && m_mappings->report().contains("damaged");
            m_mappings->cancelLearn();
            return ok && m_songs->library()->setting("input_mappings") == "{oops"
                && m_mappings->profiles() == MappingProfiles{defaultProfile()};
        };
        QVERIFY(refused(m_mappings->addKeyRow() >= 0));
        QVERIFY(refused(m_mappings->addMidiRow() >= 0));
        QVERIFY(refused(m_mappings->setRow(0, {{"command", "black"}})));
        QVERIFY(refused(m_mappings->removeRow(0)));
        QVERIFY(refused(m_mappings->addProfile() >= 0));
        QVERIFY(refused(m_mappings->duplicateProfile(0) >= 0));
        QVERIFY(refused(m_mappings->renameProfile(0, "Mine")));
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n"));
        const std::optional<Song> song = SongStore(*m_songs->library()).load(QUuid(m_songs->selectedId()));
        QVERIFY(song);
        QVERIFY(refused(m_mappings->setSlideHotKey(m_songs->selectedId(), slideKey(song->groups[0].id, 0), "F6")));
    }

    // #610. A failed read is retried before an edit. The edit named a row of the default profile, so it
    // isn't applied to the operator's own rows.
    void anEditAfterAFailedReadBringsTheProfilesBack()
    {
        const int row = m_mappings->addMidiRow();
        QVERIFY(row >= 0);
        const MappingProfiles own = m_mappings->profiles();
        const QString stored = m_songs->library()->setting("input_mappings");
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        m_mappings->reload();
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QVERIFY(!m_mappings->readProblem().isEmpty() && !m_mappings->damaged());

        QVERIFY(settings.restore());
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QVERIFY2(m_mappings->report().contains("again"), qPrintable(m_mappings->report()));
        QCOMPARE(m_mappings->readProblem(), QString());
        QCOMPARE(m_mappings->profiles(), own);
        QCOMPARE(m_songs->library()->setting("input_mappings"), stored);

        QVERIFY(m_mappings->setRow(0, {{"command", "black"}}));
        QCOMPARE(m_mappings->report(), QString());
        QCOMPARE(m_mappings->activeProfile().mappings[row], own[0].mappings[row]);
    }

    // #610. A read that failed only because another program had locked the library is retried automatically.
    void aBusyReadOfTheProfilesIsTriedAgainByItself()
    {
        QVERIFY(m_mappings->addProfile() >= 0);
        QVERIFY(m_mappings->addMidiRow() >= 0);
        const MappingProfiles own = m_mappings->profiles();
        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read.*in use"));
        QElapsedTimer t;
        t.start();
        m_mappings->reload();
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(m_mappings->readProblem().contains("in use"));
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QVERIFY(m_mappings->report().contains("in use"));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());

        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_mappings->profiles(), own);
        QCOMPARE(m_mappings->readProblem(), QString());
        QCOMPARE(m_mappings->report(), QString());
        QCOMPARE(m_mappings->activeIndex(), 1);   // this computer's pick is kept too
    }

    // #610. The default profile's rows don't say what the operator's own rows run.
    void whatARowRunsIsUnknownWhileTheProfilesCantBeRead()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCOMPARE(m_mappings->runs("set_background", asset), QVariant(false));
        QVERIFY(m_mappings->setRow(m_mappings->addKeyRow(), {{"command", "set_background"}, {"argument", asset}}));
        QCOMPARE(m_mappings->runs("set_background", asset), QVariant(true));
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        m_mappings->reload();
        QVERIFY(!m_mappings->runs("set_background", asset).isValid());
    }

    // #610. An edit keeps the profiles that this version can't use.
    void anEditKeepsASkippedProfile()
    {
        QVERIFY(m_songs->library()->setSetting("input_mappings", R"({"profiles": [
            {"id": "a", "name": "A", "mappings": [{"key": "N", "command": "next_slide"}]},
            {"name": "Sunday band", "mappings": [{"midi": "note_on", "number": 61, "command": "black"}]}]})").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Skipped mapping profile \"Sunday band\""));
        QVERIFY(m_songs->openLibrary(m_folder));
        QVERIFY(m_mappings->setRow(0, {{"key", "M"}}));
        QVERIFY(m_songs->library()->setting("input_mappings").contains("Sunday band"));
    }

    // #610. When the saved list is damaged, the built-in list is used, and no edit saves it over the stored
    // text.
    void aDamagedListIsNeverSavedOver()
    {
        QVERIFY(m_songs->library()->setSetting("group_list", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(m_groups->readProblem().contains("damaged"));

        const auto refused = [&](bool done) {
            return !done && m_groups->report().contains("damaged") && m_groups->groups() == builtInGroups()
                && m_songs->library()->setting("group_list") == "{oops";
        };
        QVERIFY(refused(m_groups->setName(0, "Strophe")));
        QVERIFY(refused(m_groups->setColor(0, "#010203")));
        QVERIFY(refused(m_groups->setHotKey(0, "x")));
        QVERIFY(refused(m_groups->add() >= 0));
        QVERIFY(refused(m_groups->remove(0)));
    }

    // #610. A failed read is retried before an edit. The edit named a row of the built-in list, so it isn't
    // applied to the church's own list.
    void anEditAfterAFailedReadBringsTheListBack()
    {
        QVERIFY(m_groups->remove(0));
        const GroupList own = m_groups->groups();
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read"));
        m_groups->reload();
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(settings.restore());
        QVERIFY(!m_groups->remove(0));
        QVERIFY(m_groups->report().contains("again"));
        QCOMPARE(m_groups->readProblem(), QString());
        QCOMPARE(m_groups->groups(), own);
        QVERIFY(m_groups->remove(0));
    }

    void aBusyReadOfTheListIsTriedAgainByItself()
    {
        QVERIFY(m_groups->remove(0));
        const GroupList own = m_groups->groups();
        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read.*in use"));
        m_groups->reload();
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_groups->groups(), own);
        QCOMPARE(m_groups->readProblem(), QString());
    }

    // #610. An edit keeps the entries that this version can't use.
    void anEditKeepsASkippedGroup()
    {
        QVERIFY(m_songs->library()->setSetting("group_list", R"([{"name": "Verse"}, {"title": "Spoken Word"}])").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Skipped a group with no name"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_groups->names(), QStringList{"Verse"});
        QVERIFY(m_groups->setHotKey(0, "x"));
        QVERIFY(m_songs->library()->setting("group_list").contains("Spoken Word"));
    }

    // #610. A list of skipped entries alone would be read as damaged, and every later edit refused.
    void theLastUsableGroupStaysWhileEntriesAreSkipped()
    {
        QVERIFY(m_songs->library()->setSetting("group_list", R"([{"name": "Verse"}, {"title": "Spoken Word"}])").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Skipped a group with no name"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QVERIFY(!m_groups->remove(0));
        QVERIFY2(m_groups->report().contains("Add another group first"), qPrintable(m_groups->report()));
        QCOMPARE(m_groups->add(), 1);
        QVERIFY(m_groups->remove(0));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Skipped a group with no name"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_groups->names(), QStringList{"New Group"});
        QCOMPARE(m_groups->readProblem(), QString());
    }

private:
    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    InputMappings *m_mappings = nullptr;
    GroupLibrary *m_groups = nullptr;
};

QTEST_MAIN(UnreadSettingsTest)
#include "tst_unreadsettings.moc"
