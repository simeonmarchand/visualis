#include "input/inputmappings.h"
#include "library/cclilicense.h"
#include "library/churchlogo.h"
#include "library/grouplibrary.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "media/mediastore.h"
#include "otherprogram.h"
#include "scripture/biblelibrary.h"
#include "song/slidelist.h"
#include "song/songstore.h"
#include "unreadabletable.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

using namespace visualis;

// These are the library settings that the app reads through GuardedSetting. When the mapping profiles or the
// group list can't be read, the app refuses every edit (#610). The other settings are single values, so a new
// pick replaces a value that can't be read (#611).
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
        m_logo = m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        m_license = m_songs->ccliLicenseSetting();
        QVERIFY(m_mappings && m_groups && m_logo && m_live && m_services);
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

    // #612. Start Over keeps the damaged text and brings back the built-in list. The operator can then edit it.
    void startingOverKeepsTheDamagedText_data() { bothLists(); }
    void startingOverKeepsTheDamagedText()
    {
        const Guarded list = guarded();
        QVERIFY(damage(list, "{oops"));
        QVERIFY2(list.startOver(), qPrintable(list.report()));
        QCOMPARE(keptCopies(list), QStringList{"{oops"});
        QVERIFY(!list.damaged());
        QCOMPARE(list.problem(), QString());
        QCOMPARE(list.report(), QString());
        QVERIFY(list.isBuiltIn());

        QVERIFY2(list.edit(), qPrintable(list.report()));
        QVERIFY(!list.isBuiltIn());
        QVERIFY(m_songs->openLibrary(m_folder));   // the edit was saved, and the library reads it back
        QCOMPARE(list.problem(), QString());
        QVERIFY(!list.isBuiltIn());
        QCOMPARE(keptCopies(list), QStringList{"{oops"});
    }

    // #612. Each kept copy has its own dated key, so a later Start Over doesn't overwrite an earlier copy.
    void everyStartOverKeepsItsCopy_data() { bothLists(); }
    void everyStartOverKeepsItsCopy()
    {
        const Guarded list = guarded();
        for (const char *text : {"{first", "{second", "{third"}) {
            QVERIFY(damage(list, text));
            QVERIFY2(list.startOver(), qPrintable(list.report()));
            const QDateTime kept = QDateTime::currentDateTime();
            QTRY_VERIFY(QDateTime::currentDateTime() > kept);   // two copies in one millisecond would have the same key
        }
        QCOMPARE(keptCopies(list), QStringList({"{first", "{second", "{third"}));
    }

    // #612. A list is also damaged if none of its entries can be used. The entries stay in the kept copy, and
    // the first edit doesn't bring them back.
    void startingOverDropsTheUnusableEntries()
    {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Skipped a group with no name"));
        const QString stored = R"([{"title": "Spoken Word"}])";
        const Guarded list = groupList();
        QVERIFY(damage(list, stored));
        QVERIFY(list.startOver());
        QVERIFY(list.edit());
        QVERIFY(!m_songs->library()->setting("group_list").contains("Spoken Word"));
        QCOMPARE(keptCopies(list), QStringList{stored});
    }

    // #612. If either write fails, the library keeps neither.
    void aFailedStartOverChangesNothing_data()
    {
        QTest::addColumn<QString>("listName");
        QTest::addColumn<QString>("failing");
        for (const char *name : {"mappings", "groups"}) {
            QTest::addRow("%s, keeping the copy", name) << name << "NEW.key LIKE '%.damaged.%'";
            QTest::addRow("%s, saving the built-in list", name) << name << "NEW.key NOT LIKE '%.damaged.%'";
        }
    }
    void aFailedStartOverChangesNothing()
    {
        QFETCH(QString, failing);
        const Guarded list = guarded();
        QVERIFY(damage(list, "{oops"));
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER fail BEFORE INSERT ON setting WHEN " + failing
                       + " BEGIN SELECT RAISE(ABORT, 'disk trouble'); END"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't (copy|save) setting.*disk trouble"));
        QVERIFY(!list.startOver());
        QVERIFY2(list.report().contains("disk trouble"), qPrintable(list.report()));
        QVERIFY(list.damaged());
        QCOMPARE(m_songs->library()->setting(list.key), "{oops");
        QCOMPARE(keptCopies(list), QStringList());

        QVERIFY(q.exec("DROP TRIGGER fail"));
        QVERIFY(list.startOver());
        QCOMPARE(keptCopies(list), QStringList{"{oops"});
    }

    // #612. If another program holds the lock, Start Over fails at once and changes nothing.
    void startingOverDoesntWaitForALock_data() { bothLists(); }
    void startingOverDoesntWaitForALock()
    {
        const Guarded list = guarded();
        QVERIFY(damage(list, "{oops"));
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!list.startOver());
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QVERIFY2(list.report().contains("in use by another program"), qPrintable(list.report()));
        QVERIFY(list.damaged());
        QVERIFY(other.releaseLock());
        QCOMPARE(m_songs->library()->setting(list.key), "{oops");
        QVERIFY(list.startOver());
    }

    // #612. If a read failed or the library was busy, the operator's own list is probably fine.
    void onlyDamageCanBeStartedOver_data() { bothLists(); }
    void onlyDamageCanBeStartedOver()
    {
        const Guarded list = guarded();
        QVERIFY(list.edit());
        const QString own = m_songs->library()->setting(list.key);
        const auto refused = [&] { return !list.startOver() && list.report().contains("isn't damaged"); };
        QVERIFY(refused());   // a good list
        QVERIFY(!list.isBuiltIn());

        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        list.reload();
        QVERIFY(!list.problem().isEmpty());
        QVERIFY(settings.restore());
        QVERIFY(refused());

        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read.*in use"));
        list.reload();
        QVERIFY(refused());
        QVERIFY(other.releaseLock());
        QVERIFY(refused());   // before the retry has read it

        QCOMPARE(m_songs->library()->setting(list.key), own);
        QCOMPARE(keptCopies(list), QStringList());
    }

    // #612. Another program repaired the list after the pane showed it as damaged.
    void aListThatCanBeReadAgainIsntReplaced_data() { bothLists(); }
    void aListThatCanBeReadAgainIsntReplaced()
    {
        const Guarded list = guarded();
        QVERIFY(list.edit());
        const QString own = m_songs->library()->setting(list.key);
        QVERIFY(damage(list, "{oops"));
        QVERIFY(m_songs->library()->setSetting(list.key, own).ok());
        QVERIFY(!list.startOver());
        QVERIFY2(list.report().contains("changed in the meantime"), qPrintable(list.report()));
        QCOMPARE(list.problem(), QString());
        QVERIFY(!list.isBuiltIn());
        QCOMPARE(m_songs->library()->setting(list.key), own);
        QCOMPARE(keptCopies(list), QStringList());
    }

    // #612. The operator agreed to replace only the text that was shown as damaged, not any other text.
    void otherDamageIsntReplacedUntilAskedAgain_data() { bothLists(); }
    void otherDamageIsntReplacedUntilAskedAgain()
    {
        const Guarded list = guarded();
        QVERIFY(damage(list, "{oops"));
        QVERIFY(m_songs->library()->setSetting(list.key, "{else").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read.*damaged"));
        QVERIFY(!list.startOver());
        QVERIFY2(list.report().contains("changed in the meantime"), qPrintable(list.report()));
        QVERIFY(list.damaged());
        QCOMPARE(m_songs->library()->setting(list.key), "{else");
        QCOMPARE(keptCopies(list), QStringList());

        QVERIFY(list.startOver());
        QCOMPARE(keptCopies(list), QStringList{"{else"});
    }

    // #612. The default profile is then the only profile. This computer's saved pick doesn't change, so a
    // restored backup opens on the operator's own profile again.
    void startingOverKeepsThisComputersPick()
    {
        QVERIFY(m_mappings->addProfile() >= 0);
        const QString own = m_songs->library()->setting("input_mappings");
        QVERIFY(damage(mappingList(), "{oops"));
        QVERIFY(m_mappings->startOver());
        QCOMPARE(m_mappings->activeIndex(), 0);
        QCOMPARE(m_mappings->profileNames().size(), 1);

        QVERIFY(m_songs->library()->setSetting("input_mappings", own).ok());   // as a restored backup would
        m_mappings->reload();
        QCOMPARE(m_mappings->activeIndex(), 1);
    }

    // #611. The app doesn't treat a logo that it can't read as a logo that was never set.
    void anUnreadLogoSaysWhyAndANewPickReplacesIt()
    {
        QCOMPARE(m_logo->readProblem(), QString());   // never set
        const QString stored = newId();
        QVERIFY(m_logo->choose(stored));
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("saved logo couldn't be read"));
        QSignalSpy problemChanged(m_logo, &ChurchLogo::reportChanged);
        m_logo->reload();
        QCOMPARE(m_logo->assetId(), QString());
        QVERIFY2(m_logo->readProblem().contains("setting"), qPrintable(m_logo->readProblem()));
        QCOMPARE(problemChanged.count(), 1);

        QVERIFY(settings.restore());
        QCOMPARE(m_songs->library()->setting(kChurchLogoSetting), stored);
        const QString picked = newId();
        QVERIFY(m_logo->choose(picked));
        QCOMPARE(m_logo->readProblem(), QString());
        QCOMPARE(problemChanged.count(), 2);
        QCOMPARE(m_songs->library()->setting(kChurchLogoSetting), picked);
    }

    // #611. "No logo" also counts as a pick, even though no logo shows while the saved logo can't be read.
    void anUnreadLogoCanBeCleared()
    {
        QVERIFY(m_logo->choose(newId()));
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("saved logo couldn't be read"));
        m_logo->reload();
        QVERIFY(settings.restore());
        QVERIFY(m_logo->choose(""));
        QCOMPARE(m_logo->readProblem(), QString());
        QCOMPARE(m_songs->library()->setting(kChurchLogoSetting), QString());
    }

    // #611. The next Go to Logo shows a logo that was read late. What is on screen stays the same.
    void aBusyReadOfTheLogoIsTriedAgainByItself()
    {
        const QString stored = newId();
        QVERIFY(m_logo->choose(stored));
        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("saved logo couldn't be read.*in use"));
        m_logo->reload();
        QVERIFY(m_logo->readProblem().contains("in use"));
        QCOMPARE(m_live->logoId(), QString());
        QVERIFY(!m_live->goToLogo());
        QVERIFY(m_live->goToBlack());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_logo->choose(newId()));   // refused by the lock, and the report says so
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());

        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_logo->assetId(), stored);
        QCOMPARE(m_logo->readProblem(), QString());
        QVERIFY(m_logo->report().contains("Couldn't save"));   // the pick still wasn't saved
        QCOMPARE(m_live->logoId(), stored);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
    }

    // #611. After a pick is saved, the retry of the failed read doesn't run.
    void aPickEndsTheRetry()
    {
        QVERIFY(useRollbackJournal(*m_songs->library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("saved logo couldn't be read"));
        m_logo->reload();
        QVERIFY(other.releaseLock());
        const QString picked = newId();
        QVERIFY(m_logo->choose(picked));
        QVERIFY(m_songs->library()->setSetting(kChurchLogoSetting, newId()).ok());   // as another program would
        QTest::qWait(700);
        QCOMPARE(m_logo->assetId(), picked);
    }

    // #611. The app doesn't treat a license number that it can't read as a number that was never set.
    void anUnreadLicenseNumberSaysWhyAndANewOneReplacesIt()
    {
        QCOMPARE(m_license->readProblem(), QString());   // never set
        QVERIFY(m_license->setNumber("7654321"));
        for (const QString &typed : {QStringLiteral("1112223"), QString()}) {
            UnreadableTable settings(m_songs->library()->database(), "setting");
            QVERIFY(settings.hide());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("license number couldn't be read"));
            QSignalSpy problemChanged(m_license, &CcliLicense::reportChanged);
            m_license->reload();
            QCOMPARE(m_license->number(), QString());
            QVERIFY(!m_license->readProblem().isEmpty());
            QCOMPARE(problemChanged.count(), 1);

            QVERIFY(settings.restore());
            QVERIFY(!m_songs->library()->setting("ccli_license").isEmpty());
            QVERIFY(m_license->setNumber(typed));
            QCOMPARE(m_license->readProblem(), QString());
            QCOMPARE(m_songs->library()->setting("ccli_license"), typed);
        }
    }

    // #611. The templates and the Bibles can change before the service list follows a new library. By then the
    // old library is gone, so the service list must not use its store.
    void noServiceOutlivesItsLibrary()
    {
        QVERIFY(m_services->createService("Running"));
        QVERIFY(m_songs->createFromPaste("Joy", "Verse 1\nJoy to the world\n"));
        QVERIFY(m_services->addSong(m_songs->selectedId()));
        QVERIFY(m_services->goLive(0));
        QVERIFY(m_services->createService("Open"));   // not the live one, which has to be loaded to follow a change
        QStringList openThen;
        connect(m_songs, &SongLibrary::templatesChanged, m_services, [&] { openThen << m_services->openId(); });
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        connect(bibles, &BibleLibrary::changed, m_services, [&] { openThen << m_services->openId(); });
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QVERIFY(openThen.size() >= 2);
        QCOMPARE(openThen, QStringList(openThen.size(), QString()));
        QVERIFY(m_live->serviceId().isNull());
        QVERIFY(m_services->services().isEmpty());
        QVERIFY(m_services->createService("New"));
    }

    // #611. The service that was open last time opens once the app can read which service it was.
    void theLastServiceOpensLate()
    {
        const std::unique_ptr<ServiceList> services = startLocked();
        QVERIFY(services);
        QTRY_COMPARE(services->openId(), m_services->openId());
        QCOMPARE(services->report(), QString());
    }

    void theLastServiceStaysClosedIfItCantBeRead()
    {
        QCOMPARE(m_services->openId(), QString());   // none was ever open
        QVERIFY(m_services->createService("Sunday"));
        const QString stored = m_services->openId();
        UnreadableTable settings(m_songs->library()->database(), "setting");
        QVERIFY(settings.hide());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("service that was open last time couldn't be read"));
        emit m_songs->libraryChanged();
        QCOMPARE(m_services->openId(), QString());
        QVERIFY(settings.restore());
        QCOMPARE(m_songs->library()->setting("operator.lastService"), stored);
    }

    // #611. The last service never replaces what the operator opened, picked or showed in the meantime.
    void theLastServiceStaysClosedOnceSomethingIsPicked_data()
    {
        QTest::addColumn<QString>("pick");
        QTest::newRow("another service") << "service";
        QTest::newRow("a library song") << "song";
        QTest::newRow("a song to edit") << "edit";
        QTest::newRow("a passage") << "passage";
    }

    void theLastServiceStaysClosedOnceSomethingIsPicked()
    {
        QFETCH(QString, pick);
        const std::unique_ptr<ServiceList> services = startLocked();
        QVERIFY(services);
        if (pick == "service")
            QVERIFY(services->createService("Evening"));
        else if (pick == "song")
            services->showLibrarySong();
        else if (pick == "edit")
            QVERIFY(m_songs->createFromPaste("Joy", "Verse 1\nJoy to the world\n"));   // selects it
        else
            services->showPassage();
        // Opening Evening also made it the last service. The retry must find Sunday, or it would only open Evening again.
        QVERIFY(m_songs->library()->setSetting("operator.lastService", m_services->openId()).ok());
        const QString shown = services->openId();
        QCOMPARE(shown.isEmpty(), pick != "service");
        QTest::qWait(700);
        QCOMPARE(services->openId(), shown);
    }

private:
    // One of the two lists that GuardedSetting protects, so that a test can run on both.
    struct Guarded {
        QString key;
        std::function<void()> reload;
        std::function<bool()> startOver;
        std::function<bool()> edit;        // makes the list differ from the built-in one
        std::function<bool()> isBuiltIn;
        std::function<bool()> damaged;
        std::function<QString()> problem;
        std::function<QString()> report;
    };

    Guarded mappingList()
    {
        return {"input_mappings",
                [this] { m_mappings->reload(); },
                [this] { return m_mappings->startOver(); },
                [this] { return m_mappings->removeRow(0); },
                [this] { return m_mappings->profiles() == MappingProfiles{defaultProfile()}; },
                [this] { return m_mappings->damaged(); },
                [this] { return m_mappings->readProblem(); },
                [this] { return m_mappings->report(); }};
    }

    Guarded groupList()
    {
        return {"group_list",
                [this] { m_groups->reload(); },
                [this] { return m_groups->startOver(); },
                [this] { return m_groups->remove(0); },
                [this] { return m_groups->groups() == builtInGroups(); },
                [this] { return m_groups->damaged(); },
                [this] { return m_groups->readProblem(); },
                [this] { return m_groups->report(); }};
    }

    static void bothLists()
    {
        QTest::addColumn<QString>("listName");
        QTest::newRow("mappings") << "mappings";
        QTest::newRow("groups") << "groups";
    }

    // The list that the data row names.
    Guarded guarded()
    {
        QFETCH(QString, listName);
        return listName == "mappings" ? mappingList() : groupList();
    }

    bool damage(const Guarded &list, const QString &text)
    {
        if (!m_songs->library()->setSetting(list.key, text).ok())
            return false;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read.*damaged"));
        list.reload();
        return list.damaged() && list.isBuiltIn();
    }

    // The damaged texts that were kept for the list, oldest first. Each key ends in a date and a time, such as
    // "2026-12-25 10:42:07.315".
    QStringList keptCopies(const Guarded &list)
    {
        QStringList texts;
        QSqlQuery q(m_songs->library()->database());
        q.prepare("SELECT value FROM setting WHERE key LIKE ? ORDER BY key");
        q.addBindValue(list.key + ".damaged.____-__-__ __:__:__.___");
        q.exec();
        while (q.next())
            texts << q.value(0).toString();
        return texts;
    }

    // Makes a service list while another program has the library locked, as can happen when the app starts.
    // "Sunday" was open last time, but the app can't read that yet. The lock is gone when this returns, before
    // the retry.
    std::unique_ptr<ServiceList> startLocked()
    {
        if (!m_services->createService("Sunday") || !useRollbackJournal(*m_songs->library()))
            return nullptr;
        OtherProgram other(m_folder);
        if (!other.holdExclusiveLock())
            return nullptr;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("service that was open last time couldn't be read.*in use"));
        auto started = std::make_unique<ServiceList>(m_songs, m_live);
        return started->openId().isEmpty() ? std::move(started) : nullptr;
    }

    static QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    InputMappings *m_mappings = nullptr;
    GroupLibrary *m_groups = nullptr;
    ChurchLogo *m_logo = nullptr;
    CcliLicense *m_license = nullptr;
    LiveState *m_live = nullptr;
    ServiceList *m_services = nullptr;
};

QTEST_MAIN(UnreadSettingsTest)
#include "tst_unreadsettings.moc"
