#include "library/mediaplaylists.h"
#include "live/savedliststore.h"
#include "media/mediastore.h"
#include "operatorharness.h"

#include <QSignalSpy>

using namespace visualis;

// Tests for the media playlists (#419) in the app: the edits the media pane makes, and importing
// files into a playlist. tst_sidebar has the pane's own tests.
class MediaPlaylistsTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_playlists = m_engine->singletonInstance<MediaPlaylists *>("Visualis.Ui", "MediaPlaylists");
        QVERIFY(m_playlists);
    }
    void cleanup() { m_engine.reset(); }

    void editsAreSavedInTheLibrary()
    {
        const QStringList files = importStills({"a.png", "b.png", "c.png"});
        const QString loops = m_playlists->add(" Loops ");
        const QString christmas = m_playlists->add("Christmas", {files[1]});
        QVERIFY(!loops.isEmpty() && !christmas.isEmpty());
        QVERIFY(m_playlists->addMedia(loops, {files[2], files[0]}));
        QVERIFY(m_playlists->addMedia(loops, {files[0], files[1], files[1]}));   // only b.png is new
        QVERIFY(m_playlists->rename(christmas, "Advent"));
        QCOMPARE(names(loops), (QStringList{"c.png", "a.png", "b.png"}));
        QVERIFY(m_playlists->removeMedia(loops, files[0]));
        QCOMPARE(names(loops), (QStringList{"c.png", "b.png"}));
        QCOMPARE(names(christmas), QStringList{"b.png"});
        QCOMPARE(media()->assets().size(), 3);   // the files themselves stay
        QVERIFY(m_playlists->report().isEmpty());

        const QVariantList saved = m_playlists->entries();
        QCOMPARE(saved, (QVariantList{QVariantMap{{"id", loops}, {"name", "Loops"}},
                                      QVariantMap{{"id", christmas}, {"name", "Advent"}}}));
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY(m_playlists->entries().isEmpty());
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_playlists->entries(), saved);
        QCOMPARE(names(loops), (QStringList{"c.png", "b.png"}));

        QVERIFY(m_playlists->remove(loops));
        QCOMPARE(m_playlists->entries().size(), 1);
        QVERIFY(m_playlists->mediaIn(loops).isEmpty());
    }

    void namesAreNeededAndUnique()
    {
        const QString loops = m_playlists->add("Loops");
        const QString other = m_playlists->add("Other");
        for (const QString &name : {QStringLiteral("  "), QStringLiteral("loops ")}) {
            QVERIFY(m_playlists->add(name).isEmpty());
            QVERIFY(!m_playlists->report().isEmpty());
            QVERIFY(!m_playlists->rename(other, name));
            QVERIFY(!m_playlists->report().isEmpty());
        }
        QVERIFY(m_playlists->report().contains("already"));
        QCOMPARE(m_playlists->entries().size(), 2);
        QVERIFY(m_playlists->rename(loops, "LOOPS"));   // its own name in capitals
        QVERIFY(m_playlists->report().isEmpty());
        QVERIFY(!m_playlists->rename("not-an-id", "A"));
        QVERIFY(!m_playlists->report().isEmpty());
    }

    void aFileMovesWithinItsPlaylist_data()
    {
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("to");
        QTest::addColumn<QStringList>("order");
        QTest::newRow("later") << 0 << 2 << QStringList{"b.png", "c.png", "a.png", "d.png"};
        QTest::newRow("earlier") << 3 << 1 << QStringList{"a.png", "d.png", "b.png", "c.png"};
        QTest::newRow("to the start") << 2 << 0 << QStringList{"c.png", "a.png", "b.png", "d.png"};
        QTest::newRow("to the end") << 0 << 3 << QStringList{"b.png", "c.png", "d.png", "a.png"};
        QTest::newRow("before the start") << 1 << -1 << QStringList{"b.png", "a.png", "c.png", "d.png"};
        QTest::newRow("after the end") << 1 << 9 << QStringList{"a.png", "c.png", "d.png", "b.png"};
        QTest::newRow("where it is") << 1 << 1 << QStringList{"a.png", "b.png", "c.png", "d.png"};
    }
    void aFileMovesWithinItsPlaylist()
    {
        QFETCH(int, from);
        QFETCH(int, to);
        const QStringList files = importStills({"a.png", "b.png", "c.png", "d.png"});
        const QString loops = m_playlists->add("Loops", files);
        QVERIFY(m_playlists->moveMedia(loops, files[from], to));
        QTEST(names(loops), "order");
    }

    void movingAFileThatIsNotInThePlaylistIsRefused()
    {
        const QStringList files = importStills({"a.png", "b.png"});
        const QString loops = m_playlists->add("Loops", {files[0]});
        QVERIFY(!m_playlists->moveMedia(loops, files[1], 0));
        QVERIFY(!m_playlists->report().isEmpty());
        QCOMPARE(names(loops), QStringList{"a.png"});
    }

    void aBusyLibraryChangesNothing()
    {
        const QStringList files = importStills({"a.png", "b.png"});
        const QString loops = m_playlists->add("Loops", files);
        const int revision = m_playlists->revision();
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        const QList<std::function<bool()>> edits{
            [&] { return !m_playlists->add("More").isEmpty(); },
            [&] { return m_playlists->rename(loops, "More"); },
            [&] { return m_playlists->removeMedia(loops, files[0]); },
            [&] { return m_playlists->moveMedia(loops, files[0], 1); },
            [&] { return m_playlists->remove(loops); },
        };
        for (const auto &edit : edits) {
            m_playlists->clearReport();
            QVERIFY(!edit());
            QVERIFY2(m_playlists->report().contains("in use by another program"), qPrintable(m_playlists->report()));
        }
        QCOMPARE(m_playlists->revision(), revision);
        QCOMPARE(names(loops), (QStringList{"a.png", "b.png"}));
    }

    void aDamagedListIsReportedAndLeftAsItIs()
    {
        const QString setting = savedMediaPlaylists().setting;
        QVERIFY(m_songs->library()->setSetting(setting, "not json").ok());
        QVERIFY(m_playlists->add("Loops").isEmpty());
        QVERIFY(m_playlists->report().contains("couldn't be read"));
        QCOMPARE(m_songs->library()->setting(setting), QStringLiteral("not json"));
    }

    void theSearchFiltersAPlaylistAndKeepsItsOrder()
    {
        const QStringList files = importStills({"wave a.png", "cross.png", "wave b.png"});
        const QString loops = m_playlists->add("Loops", {files[2], files[1], files[0]});
        media()->setSearch("wave");
        QCOMPARE(names(loops), (QStringList{"wave b.png", "wave a.png"}));
        media()->setSearch("");
    }

    void aDeletedFileLeavesEveryPlaylist()
    {
        const QStringList files = importStills({"a.png", "b.png"});
        const QString loops = m_playlists->add("Loops", files);
        const QString other = m_playlists->add("Other", {files[0]});
        QVERIFY(media()->removeAsset(files[0]));
        QCOMPARE(m_playlists->mediaIn(loops), QStringList{files[1]});
        QVERIFY(m_playlists->mediaIn(other).isEmpty());
    }

    // The file can go while the list can't be saved. Its id is then left in the playlist, doesn't show,
    // and is dropped by the playlist's next edit.
    void aFileDeletedBehindTheListIsDroppedByTheNextEdit()
    {
        const QStringList files = importStills({"a.png", "b.png", "c.png"});
        const QString loops = m_playlists->add("Loops", files);
        writeOutside("DELETE FROM media_asset WHERE id = ?", {files[0]});
        m_songs->notifyItemsImported();   // the app reads the library again
        QCOMPARE(names(loops), (QStringList{"b.png", "c.png"}));
        QCOMPARE(m_playlists->mediaIn(loops).size(), 3);

        QVERIFY(m_playlists->moveMedia(loops, files[1], 1));   // the position among the files shown
        QCOMPARE(m_playlists->mediaIn(loops), (QStringList{files[2], files[1]}));
        QVERIFY(!m_playlists->addMedia(loops, {files[0]}));
        QVERIFY(!m_playlists->report().isEmpty());
        QCOMPARE(m_playlists->mediaIn(loops).size(), 2);
    }

    // An import or another program can change the list while the app shows it.
    void anEditKeepsWhatWasAddedMeanwhile()
    {
        const QString loops = m_playlists->add("Loops");
        const MediaPlaylist imported{QUuid::createUuid(), "Imported", {}, {}};
        QVERIFY(addToSavedList(*m_songs->library(), savedMediaPlaylists(), {imported}).error.isEmpty());
        QVERIFY(m_playlists->rename(loops, "Backgrounds"));
        QCOMPARE(m_playlists->entries().size(), 2);
        QCOMPARE(m_playlists->entries()[1].toMap().value("name").toString(), QStringLiteral("Imported"));
    }

    void theMenuListsThePlaylistsAFileCanBeAddedTo()
    {
        const QStringList files = importStills({"a.png"});
        m_playlists->add("Loops", files);
        const QString other = m_playlists->add("Other");
        QCOMPARE(m_playlists->entriesWithout(files[0]), (QVariantList{QVariantMap{{"id", other}, {"name", "Other"}}}));
    }

private:
    QStringList importStills(const QStringList &fileNames)
    {
        QStringList ids;
        for (const QString &name : fileNames)
            ids << importStill(name, QColor::fromHsv(int(ids.size()) * 40, 255, 255));   // one file per color
        return ids;
    }
    // The files the pane shows for the playlist.
    QStringList names(const QString &playlist) const
    {
        QStringList out;
        for (const QVariant &asset : media()->assetsIn(m_playlists->mediaIn(playlist)))
            out << asset.toMap().value("name").toString();
        return out;
    }

    MediaPlaylists *m_playlists = nullptr;
};

QTEST_MAIN(MediaPlaylistsTest)
#include "tst_mediaplaylists.moc"
