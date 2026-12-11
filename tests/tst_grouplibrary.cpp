#include "library/grouplibrary.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "otherprogram.h"
#include "song/songstore.h"
#include "testkeychain.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

QStringList names(const QVariantList &entries)
{
    QStringList out;
    for (const QVariant &v : entries)
        out << v.toMap().value("name").toString();
    return out;
}

} // namespace

// The church-wide group list in the app (#429): kept in the library, edited in Settings, and
// followed by new songs and the group hot keys.
class GroupLibraryTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }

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
        const QVariantMap first = m_groups->entries().value(0).toMap();
        QCOMPARE(first.value("name").toString(), "Verse");
        QCOMPARE(first.value("color").toString(), "#4A90E2");
        QCOMPARE(first.value("hotKey").toString(), "V");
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
        QVERIFY(!names(m_groups->entries()).contains("Pre-Chorus"));
        QVERIFY(m_groups->report().isEmpty());
    }

    void badEditsAreRefusedWithAReason()
    {
        QVERIFY(!m_groups->setName(0, "  "));
        QVERIFY(!m_groups->report().isEmpty());
        QVERIFY(!m_groups->setName(0, "chorus"));   // Chorus is already there
        QVERIFY(m_groups->report().contains("chorus", Qt::CaseInsensitive));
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
        QVERIFY(QSqlQuery(other.database()).exec("BEGIN IMMEDIATE"));
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_groups->setName(0, "Strophe"));
        QVERIFY(t.elapsed() < 1000);   // didn't wait on the lock
        QCOMPARE(m_groups->groups(), builtInGroups());
        QVERIFY(m_groups->report().contains("in use"));
        QVERIFY(QSqlQuery(other.database()).exec("ROLLBACK"));
    }

    void anUnreadableStoredListFallsBackToTheBuiltInOne()
    {
        QVERIFY(m_songs->library()->setSetting("group_list", "{oops").ok());
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_groups->groups(), builtInGroups());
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
