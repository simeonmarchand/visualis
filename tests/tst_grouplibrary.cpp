#include "library/grouplibrary.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "otherprogram.h"
#include "song/songstore.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

QStringList names(const GroupList &groups)
{
    QStringList out;
    for (const GroupPreset &g : groups)
        out << g.name;
    return out;
}

// What QML's delegate for `row` reads as `role`.
QVariant roleData(const QAbstractItemModel *model, int row, const QByteArray &role)
{
    return model->data(model->index(row, 0), int(model->roleNames().key(role, -1)));
}

} // namespace

// The church-wide group list in the app (#429). The library stores it, Settings edits it,
// and new songs and the group hot keys follow it.
class GroupLibraryTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_folder = m_dir.filePath(QString::number(++m_n));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
    }

    void cleanup() { m_engine.reset(); }

    void aNewLibraryStartsWithTheBuiltInList()
    {
        QCOMPARE(m_groups->groups(), builtInGroups());
        QCOMPARE(m_groups->rowCount(), builtInGroups().size());
        QCOMPARE(roleData(m_groups, 0, "name").toString(), "Verse");
        QCOMPARE(roleData(m_groups, 0, "color").toString(), "#4A90E2");
        QCOMPARE(roleData(m_groups, 0, "hotKey").toString(), "V");
    }

    // Edit mode's Add Group menu lists these names (#508).
    void namesFollowTheList()
    {
        const QStringList builtIn = names(builtInGroups());
        QCOMPARE(m_groups->names(), builtIn);

        QSignalSpy changed(m_groups, &GroupLibrary::groupsChanged);
        QStringList expected = builtIn;
        QVERIFY(m_groups->setName(2, "Spoken Word"));   // Chorus
        expected[2] = "Spoken Word";
        QCOMPARE(m_groups->names(), expected);
        QCOMPARE(m_groups->add(), builtIn.size());
        expected << "New Group";
        QCOMPARE(m_groups->names(), expected);
        QVERIFY(m_groups->remove(0));   // Verse
        expected.removeFirst();
        QCOMPARE(m_groups->names(), expected);
        QCOMPARE(m_groups->property("names").toStringList(), expected);
        QCOMPARE(changed.count(), 3);

        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        QCOMPARE(changed.count(), 4);
        QCOMPARE(m_groups->names(), builtIn);
    }

    // An edit changes only its own row, so Settings keeps the other rows' fields and the field
    // Tab moved to, instead of rebuilding them all (thermo #8).
    void anEditChangesOnlyItsRow()
    {
        QSignalSpy rowChanged(m_groups, &QAbstractItemModel::dataChanged);
        QSignalSpy reset(m_groups, &QAbstractItemModel::modelReset);
        QVERIFY(m_groups->setName(2, "Spoken Word"));
        QCOMPARE(rowChanged.count(), 1);
        QCOMPARE(rowChanged[0][0].value<QModelIndex>().row(), 2);
        QCOMPARE(roleData(m_groups, 2, "name").toString(), "Spoken Word");

        QSignalSpy inserted(m_groups, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(m_groups, &QAbstractItemModel::rowsRemoved);
        const int added = m_groups->add();
        QCOMPARE(inserted.count(), 1);
        QVERIFY(m_groups->remove(added));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(reset.count(), 0);
    }

    void editsAreKeptInTheLibrary()
    {
        QSignalSpy changed(m_groups, &GroupLibrary::groupsChanged);
        QVERIFY(m_groups->setName(0, "Strophe"));
        QVERIFY(m_groups->setColor(0, "#00ff00"));
        QVERIFY(m_groups->setHotKey(0, "s"));
        const int added = m_groups->add();
        QCOMPARE(added, builtInGroups().size());
        QVERIFY(m_groups->setName(added, "Spoken Word"));
        QVERIFY(m_groups->remove(1));   // Pre-Chorus
        QCOMPARE(changed.count(), 6);

        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        QCOMPARE(m_groups->groups(), builtInGroups());   // another library, its own list
        QVERIFY(m_songs->openLibrary(m_folder));
        const GroupList list = m_groups->groups();
        QCOMPARE(list.first(), (GroupPreset{"Strophe", "#00FF00", "S"}));
        QCOMPARE(list.last().name, "Spoken Word");
        QVERIFY(!m_groups->names().contains("Pre-Chorus"));
        QVERIFY(m_groups->report().isEmpty());
    }

    void badEditsAreRefusedWithAReason()
    {
        QVERIFY(!m_groups->setName(0, "  "));
        QVERIFY(!m_groups->report().isEmpty());
        QVERIFY(!m_groups->setName(0, "chorus"));   // Chorus is already there
        QVERIFY(m_groups->report().contains("chorus", Qt::CaseInsensitive));
        // A name that a song's label can't tell apart from another entry's would never be used
        // (thermo #4).
        QVERIFY(!m_groups->setName(0, "Pre Chorus"));
        QVERIFY(m_groups->report().contains("Pre-Chorus"));
        QVERIFY(!m_groups->setName(0, "Spanish - Bridge"));
        QVERIFY(!m_groups->setName(0, "-"));
        QVERIFY(!m_groups->setHotKey(0, "7"));
        QVERIFY(!m_groups->setColor(0, "not a color"));
        QVERIFY(!m_groups->setName(99, "Verse 9"));
        QCOMPARE(m_groups->groups(), builtInGroups());

        QVERIFY(m_groups->setHotKey(0, ""));   // no key is fine
        QVERIFY(m_groups->setColor(0, ""));    // and no color
        QCOMPARE(m_groups->groups().first(), (GroupPreset{"Verse", "", ""}));
        QVERIFY(m_groups->report().isEmpty());
    }

    void anEditTheLibraryCantTakeIsUndoneAndSaysSo()
    {
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_groups->setName(0, "Strophe"));
        QVERIFY(t.elapsed() < 1000);   // didn't wait on the lock
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(m_groups->report().contains("in use"));
        QVERIFY(other.releaseLock());
        // The reason belongs to the library it happened in.
        QSignalSpy reportChanged(m_groups, &GroupLibrary::reportChanged);
        QVERIFY(m_songs->openLibrary(m_folder));
        QVERIFY(m_groups->report().isEmpty());
        QCOMPARE(reportChanged.count(), 1);
    }

    // #610: while the saved list is damaged, the built-in one stands in and no edit saves it over the
    // stored text.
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

    // #610: a read that failed is tried again before an edit. The edit named a row of the built-in list, so
    // it isn't made to the church's own.
    void anEditAfterAFailedReadBringsTheListBack()
    {
        QVERIFY(m_groups->remove(0));
        const GroupList own = m_groups->groups();
        QSqlDatabase db = m_songs->library()->database();
        QVERIFY(QSqlQuery(db).exec("ALTER TABLE setting RENAME TO unreadable"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read"));
        m_groups->reload();
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(QSqlQuery(db).exec("ALTER TABLE unreadable RENAME TO setting"));
        QVERIFY(!m_groups->remove(0));
        QVERIFY(m_groups->report().contains("again"));
        QCOMPARE(m_groups->readProblem(), QString());
        QCOMPARE(m_groups->groups(), own);
        QVERIFY(m_groups->remove(0));
    }

    void aBusyReadIsTriedAgainByItself()
    {
        QVERIFY(m_groups->remove(0));
        const GroupList own = m_groups->groups();
        QSqlQuery mode(m_songs->library()->database());
        QVERIFY(mode.exec("PRAGMA journal_mode = DELETE") && mode.next());
        mode.finish();
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read.*in use"));
        m_groups->reload();
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_groups->groups(), own);
        QCOMPARE(m_groups->readProblem(), QString());
    }

    void pastedSongsFollowTheList()
    {
        QVERIFY(m_groups->setColor(2, "#010203"));   // Chorus
        QVERIFY(m_songs->createFromPaste("Song", "Chorus\nHallelujah\n"));
        const std::optional<Song> song = SongStore(*m_songs->library()).load(QUuid(m_songs->selectedId()));
        QVERIFY(song);
        QCOMPARE(song->groups.first().color, "#010203");
    }

    void theSongEditorsNewGroupsFollowTheList()
    {
        QVERIFY(m_groups->setColor(4, "#0A0B0C"));   // Bridge
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n"));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        std::unique_ptr<SongEditor> editor(qobject_cast<SongEditor *>(component.create()));
        QVERIFY2(editor, qPrintable(component.errorString()));
        editor->setSongId(m_songs->selectedId());

        editor->addGroup("Bridge", "");
        editor->applyLyrics(editor->lyrics() + "\n\n[Bridge 2]\nTwo");
        const std::optional<Song> song = SongStore(*m_songs->library()).load(QUuid(m_songs->selectedId()));
        QVERIFY(song);
        QCOMPARE(song->groups.size(), 3);
        QCOMPARE(song->groups[1].color, "#0A0B0C");
        QCOMPARE(song->groups[2].color, "#0A0B0C");
    }

    void hotKeysFollowTheList()
    {
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"));
        QVERIFY(m_songs->goLive(0));
        QVERIFY(!live->goToGroupWithHotKey("x"));
        QVERIFY(m_groups->setHotKey(2, "x"));   // Chorus
        QCOMPARE(m_groups->hotKeyFor("Chorus"), "X");
        QVERIFY(live->goToGroupWithHotKey("x"));
        QCOMPARE(live->groupLabel(), "Chorus");
    }

private:
    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    GroupLibrary *m_groups = nullptr;
};

QTEST_MAIN(GroupLibraryTest)
#include "tst_grouplibrary.moc"
