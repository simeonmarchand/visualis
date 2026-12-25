#include "library/library.h"
#include "song/songjson.h"
#include "song/songlimits.h"
#include "song/songstore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QtTest>

using namespace visualis;

namespace {

const QString fixtures = QStringLiteral(FIXTURES_DIR "/songs");

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

Song fixture(const QString &name)
{
    const SongJsonResult r = songFromJson(readFile(fixtures + "/" + name + ".visualis-song.json"));
    if (!r.song)
        qFatal("fixture %s: %s", qPrintable(name), qPrintable(r.error));
    return *r.song;
}

// A saved-looking song: every id and both timestamps set.
Song fullSong()
{
    Song s = fixture("Amazing Grace");
    s.id = QUuid::createUuid();
    s.credits.ccliNumber = "22025";
    s.pcoSongId = "31176997";
    s.arrangements[0].pcoArrangementId = "36584590";
    s.created = QDateTime(QDate(2026, 11, 21), QTime(9, 30, 15, 123), QTimeZone::UTC);
    s.updated = s.created.addSecs(3600);
    s.defaultBackground = BackgroundRef::media(QUuid::createUuid());   // #99
    s.groups[0].defaultBackground = BackgroundRef::solid("#336699");   // a solid color (#399)
    s.groups[1].regionText = {{"reference", "John 3:16"}, {"attribution", "KJV &amp; more"}};   // #205
    s.credits.artist = "Chris Tomlin";   // #403
    s.credits.album = "See the Morning";
    s.credits.publisher = "worshiptogether.com songs";
    s.credits.year = "2006";
    s.artwork = QUuid::createUuid();
    return s;
}

QString errorFor(const QByteArray &json)
{
    const SongJsonResult r = songFromJson(json);
    return r.song ? QString() : r.error;
}

} // namespace

class SongJsonTest : public QObject
{
    Q_OBJECT

private slots:
    void roundTripsExactly()
    {
        const Song s = fullSong();
        const SongJsonResult r = songFromJson(songToJson(s));
        QVERIFY2(r.song, qPrintable(r.error));
        QCOMPARE(*r.song, s);
    }

    void isHumanReadable()
    {
        const QString json = QString::fromUtf8(songToJson(fullSong()));
        QVERIFY(json.contains("\"title\": \"Amazing Grace\""));
        QVERIFY(json.contains("\"label\": \"Verse 1\""));
        QVERIFY(json.contains("That saved a wretch like me"));
        QVERIFY(json.count('\n') > 20);   // indented, one field per line
    }

    // #205: region text is written only for a group that has some, so older files read the same.
    void regionTextIsOptional()
    {
        const Song s = fullSong();
        const QByteArray json = songToJson(s);
        QCOMPARE(json.count("\"regionText\""), 1);
        QVERIFY(!fixture("Amazing Grace").groups[0].regionText.size());
        const QByteArray bad = R"({"format": "visualis-song", "version": 1, "title": "T",
                                   "groups": [{"label": "Verse", "slides": ["a"], "regionText": {"reference": 3}}]})";
        const SongJsonResult r = songFromJson(bad);
        QVERIFY2(r.song, qPrintable(r.error));
        QVERIFY(r.song->groups[0].regionText.isEmpty());
        QCOMPARE(r.warnings.size(), 1);
    }

    void handWrittenFixturesUseLabels()
    {
        const Song s = fixture("Amazing Grace");
        QCOMPARE(s.groups.size(), 4);
        QVERIFY(!s.groups[0].id.isNull());   // generated
        QCOMPARE(s.arrangements[0].sequence.size(), 5);
        QCOMPARE(s.arrangements[0].sequence[1], s.groups[1].id);
        QCOMPARE(s.arrangements[0].sequence[4], s.groups[1].id);   // Verse 1 again
        QCOMPARE(s.defaultArrangement, s.arrangements[0].id);      // named "Sunday"
        QCOMPARE(s.credits.authors, QStringLiteral("John Newton"));

        const Song holy = fixture("Holy Holy Holy");
        QCOMPARE(holy.title, QStringLiteral("Holy, Holy, Holy"));
        QCOMPARE(holy.groups[2].slides[0], QString::fromUtf8("¡Santo, santo, santo!\nGrande, compasivo"));
        QVERIFY(holy.arrangements.isEmpty());
    }

    void fixturesSaveToTheLibrary()
    {
        QTemporaryDir tmp;
        auto lib = Library::open(tmp.path()).library;
        SongStore store(*lib);
        for (const QString &name : {"Amazing Grace", "Holy Holy Holy"}) {
            Song s = fixture(name);
            const SongStore::Result r = store.save(s);
            QVERIFY2(r.ok, qPrintable(r.error));
            QCOMPARE(*store.load(s.id), s);
        }
    }

    void unknownFieldsAreIgnored()
    {
        const QByteArray json = R"({"format": "visualis-song", "version": 1, "title": "T", "futureField": [1, 2],
                                    "groups": [{"label": "Verse", "slides": ["a"], "fontSize": 40}]})";
        const SongJsonResult r = songFromJson(json);
        QVERIFY2(r.song, qPrintable(r.error));
        QCOMPARE(r.song->groups[0].slides, QStringList{"a"});
    }

    void rejectsWhatItCannotRead_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<QString>("error");
        QTest::newRow("not json") << QByteArray("{title: oops") << "not valid JSON";
        QTest::newRow("array") << QByteArray("[]") << "not a Visualis song file";
        QTest::newRow("other format") << QByteArray(R"({"format": "propresenter", "version": 1, "title": "T"})") << "format is";
        QTest::newRow("no version") << QByteArray(R"({"format": "visualis-song", "title": "T"})") << "no valid version";
        QTest::newRow("newer") << QByteArray(R"({"format": "visualis-song", "version": 2, "title": "T"})") << "newer Visualis";
        QTest::newRow("no title") << QByteArray(R"({"format": "visualis-song", "version": 1, "title": "  "})") << "no title";
        QTest::newRow("unknown group") << QByteArray(R"({"format": "visualis-song", "version": 1, "title": "T",
            "groups": [{"label": "Verse 1"}], "arrangements": [{"name": "A", "sequence": ["Bridge"]}]})") << "no group \"Bridge\"";
        QTest::newRow("ambiguous label") << QByteArray(R"({"format": "visualis-song", "version": 1, "title": "T",
            "groups": [{"label": "Chorus"}, {"label": "Chorus"}], "arrangements": [{"name": "A", "sequence": ["Chorus"]}]})")
            << "more than one group";
        QTest::newRow("unknown default") << QByteArray(R"({"format": "visualis-song", "version": 1, "title": "T",
            "arrangements": [{"name": "A", "sequence": []}], "defaultArrangement": "B"})") << "default arrangement";
        QTest::newRow("duplicate ids") << QByteArray(R"({"format": "visualis-song", "version": 1, "title": "T",
            "groups": [{"id": "4c3a1c56-0b44-4b4f-9a7e-0d6f1b5d2a10"}, {"id": "4c3a1c56-0b44-4b4f-9a7e-0d6f1b5d2a10"}]})")
            << "two groups have the id";
    }
    void rejectsWhatItCannotRead()
    {
        QFETCH(QByteArray, json);
        QFETCH(QString, error);
        const QString got = errorFor(json);
        QVERIFY2(got.contains(error), qPrintable(QStringLiteral("got: '%1'").arg(got)));
    }

    void fileNames()
    {
        QCOMPARE(songFileName("Amazing Grace"), QStringLiteral("Amazing Grace.visualis-song.json"));
        // Windows takes these names, whatever follows the first dot, for devices.
        QCOMPARE(songFileName("Nul"), QStringLiteral("Nul_.visualis-song.json"));
        QCOMPARE(songFileName("com1.live"), QStringLiteral("com1_.live.visualis-song.json"));
        QCOMPARE(songFileName("Console"), QStringLiteral("Console.visualis-song.json"));
        QCOMPARE(songFileName("CONIN$"), QStringLiteral("CONIN$_.visualis-song.json"));
        QCOMPARE(songFileName(QStringLiteral("LPT\u00b2")), QStringLiteral("LPT\u00b2_.visualis-song.json"));
        QCOMPARE(songFileName("AC/DC: Live?"), QStringLiteral("AC-DC- Live-.visualis-song.json"));
        QCOMPARE(songFileName("  "), QStringLiteral("Untitled.visualis-song.json"));
        QCOMPARE(songFileName("..hidden"), QStringLiteral("hidden.visualis-song.json"));
        QVERIFY(songFileName(QString(300, 'x')).size() < 150);
    }

    void exportsAndImportsALibrary()
    {
        QTemporaryDir a, b, out;
        auto libA = Library::open(a.path()).library;
        SongStore storeA(*libA);
        QList<Song> songs = {fixture("Amazing Grace"), fixture("Holy Holy Holy"), fixture("Amazing Grace")};
        songs[2].title = "amazing grace";   // same title, different case: must not overwrite the first file
        for (Song &s : songs)
            QVERIFY(storeA.save(s).ok);

        const SongExportReport exported = exportSongs(storeA, storeA.list(), out.path());
        QCOMPARE(exported.written.size(), 3);
        QVERIFY(exported.failed.isEmpty());
        QCOMPARE(QDir(out.path()).entryList({"*.visualis-song.json"}).size(), 3);

        auto libB = Library::open(b.path()).library;
        SongStore storeB(*libB);
        const SongImportReport imported = importSongs(out.path(), storeB);
        QCOMPARE(imported.imported.size(), 3);
        for (const Song &s : songs) {
            std::optional<Song> back = storeB.load(s.id);   // same ids
            QVERIFY(back);
            QCOMPARE(back->groups, s.groups);
            QCOMPARE(back->arrangements, s.arrangements);
            QCOMPARE(back->created, s.created);
        }

        // Importing again never overwrites.
        const SongImportReport again = importSongs(out.path(), storeB);
        QVERIFY(again.imported.isEmpty());
        QCOMPARE(again.skipped.size(), 3);
    }

    // #65: the collision suffix used to be cut off by the length limit, so the loop never
    // found a free name and export hung.
    void longTitlesThatCollideExportAsSeparateFiles()
    {
        QTemporaryDir lib, out;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        const QString longTitle = QString(130, 'x');
        for (int i = 0; i < 3; ++i) {
            Song s = fixture("Amazing Grace");
            s.title = longTitle;
            QVERIFY(store.save(s).ok);
        }
        const SongExportReport exported = exportSongs(store, store.list(), out.path());
        QVERIFY(exported.failed.isEmpty());
        QCOMPARE(exported.written.size(), 3);
        QCOMPARE(QSet<QString>(exported.written.begin(), exported.written.end()).size(), 3);
        QCOMPARE(QDir(out.path()).entryList({"*.visualis-song.json"}).size(), 3);
        QVERIFY(exported.written.contains(QString(120, 'x') + " (2).visualis-song.json"));
    }

    // Truncation never splits a character: an emoji straddling the limit is left out whole.
    void truncationKeepsCharactersWhole_data()
    {
        QTest::addColumn<QString>("title");
        const QString emoji = QString::fromUtf8("\xF0\x9F\x98\x80");   // U+1F600, a surrogate pair
        QTest::newRow("emoji at the limit") << QString(118, 'x') + emoji + "tail";
        QTest::newRow("115 x and emoji") << QString(115, 'x') + emoji + emoji + emoji;
        QTest::newRow("all emoji") << emoji.repeated(40);
        QTest::newRow("accents") << QString::fromUtf8("\xC3\xA9").repeated(80);   // é, 2 bytes each
    }
    void truncationKeepsCharactersWhole()
    {
        QFETCH(QString, title);
        const QString name = songFileName(title);
        for (qsizetype i = 0; i < name.size(); ++i) {
            if (name[i].isHighSurrogate()) {
                QVERIFY2(i + 1 < name.size() && name[i + 1].isLowSurrogate(), qPrintable(name));
                ++i;   // the pair's second half
            } else {
                QVERIFY2(!name[i].isLowSurrogate(), qPrintable(name));
            }
        }
        QCOMPARE(QString::fromUtf8(name.toUtf8()), name);   // survives a UTF-8 round trip
        QVERIFY(name.toUtf8().size() <= 120 + 19);
        QVERIFY(title.startsWith(name.chopped(19)));
    }

    // Names are limited in bytes, not characters: long CJK and emoji titles, colliding, still
    // export (APFS and ext4 refuse names over 255 UTF-8 bytes).
    void wideCharacterTitlesExportWithinTheByteLimit_data()
    {
        QTest::addColumn<QString>("title");
        QTest::newRow("CJK") << QString::fromUtf8("\xE8\xAF\x97").repeated(130);   // 3 bytes each
        QTest::newRow("emoji") << QString(115, 'x') + QString::fromUtf8("\xF0\x9F\x98\x80").repeated(20);
    }
    void wideCharacterTitlesExportWithinTheByteLimit()
    {
        QFETCH(QString, title);
        QTemporaryDir lib, out;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        for (int i = 0; i < 3; ++i) {
            Song s = fixture("Amazing Grace");
            s.title = title;
            QVERIFY(store.save(s).ok);
        }
        const SongExportReport exported = exportSongs(store, store.list(), out.path());
        QVERIFY2(exported.failed.isEmpty(), qPrintable(exported.failed.value(0).second));
        QCOMPARE(QDir(out.path()).entryList({"*.visualis-song.json"}).size(), 3);
        for (const QString &name : exported.written) {
            QVERIFY2(name.toUtf8().size() <= 255, qPrintable(name));
            QCOMPARE(QString::fromUtf8(name.toUtf8()), name);
        }
    }

    void importReportsBadFilesAndTitleClashes()
    {
        QTemporaryDir lib, in;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        Song existing = fixture("Holy Holy Holy");
        QVERIFY(store.save(existing).ok);

        QFile::copy(fixtures + "/Holy Holy Holy.visualis-song.json", in.filePath("Holy Holy Holy.visualis-song.json"));
        QFile bad(in.filePath("Broken.visualis-song.json"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{ not json");
        bad.close();
        QFile other(in.filePath("notes.json"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("{}");
        other.close();

        const SongImportReport r = importSongs(in.path(), store);
        QCOMPARE(r.imported, QStringList{"Holy, Holy, Holy"});   // no id in the file, so it's a new song
        QCOMPARE(r.warnings.size(), 1);                          // ...whose title is already taken
        QCOMPARE(r.failed.size(), 1);
        QCOMPARE(r.failed[0].first, QStringLiteral("Broken.visualis-song.json"));
        QCOMPARE(store.list().size(), 2);
    }

    // #80 review: "both are kept" only for a song that was kept.
    void aTitleClashThatFailsToSaveIsNotReportedAsKept()
    {
        QTemporaryDir lib, in;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        Song existing = fixture("Holy Holy Holy");
        QVERIFY(store.save(existing).ok);

        // The fixture has no id, so it's a new song with a taken title. A read-only database
        // makes its save fail.
        QFile::copy(fixtures + "/Holy Holy Holy.visualis-song.json", in.filePath("Clash.visualis-song.json"));
        QVERIFY(QSqlQuery(library->database()).exec("PRAGMA query_only = ON"));

        const SongImportReport r = importSongs(in.path(), store);
        QVERIFY(r.imported.isEmpty());
        QCOMPARE(r.failed.size(), 1);
        QCOMPARE(r.failed[0].first, QStringLiteral("Clash.visualis-song.json"));
        QVERIFY2(r.warnings.isEmpty(), qPrintable(r.warnings.join('\n')));
        QCOMPARE(store.list().size(), 1);
    }

    // #77 review: a batch whose commit fails reports its songs failed, and files skipped as
    // duplicates of them too; skips for songs already in the library stand; order is kept.
    void importWriterReportsARolledBackBatchAsFailed()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        ImportWriter writer(store, ImportWriter::Duplicates::SkipSameTitle);
        writer.add({"first.json", fixture("Amazing Grace"), {}, {}, {}});
        const Song holy = fixture("Holy Holy Holy");
        {
            SongStore::Batch batch(store);
            writer.startBatch();
            writer.add({"b1.json", holy, {}, {}, {"a warning"}});
            writer.add({"b2.json", holy, {}, {}, {}});                      // a duplicate of b1
            writer.add({"notes.json", {}, "not a song", {}, {}});
            writer.add({"c.json", fixture("Amazing Grace"), {}, {}, {}});   // a duplicate of the library's
        }   // the commit never happened: rolled back
        writer.batchFailed("disk full");
        QCOMPARE(store.list().size(), 1);
        QCOMPARE(writer.report().imported, QStringList{"Amazing Grace"});
        QCOMPARE(writer.report().failed,
                 (QList<std::pair<QString, QString>>{{"b1.json", "disk full"}, {"b2.json", "disk full"}}));
        QCOMPARE(writer.report().skipped.size(), 2);
        QCOMPARE(writer.report().skipped[0].first, QStringLiteral("notes.json"));
        QCOMPARE(writer.report().skipped[1].first, QStringLiteral("c.json"));
        // What the parser noticed stands (#80); it was about the file, not the save.
        QCOMPARE(writer.report().warnings, QStringList{"b1.json: a warning"});
        writer.add({"again.json", holy, {}, {}, {}});   // its title is free again
        QCOMPARE(writer.report().imported.size(), 2);
    }

    // #80 with #77: "both are kept" goes when the batch that kept the song rolls back; the
    // parser's warnings for skipped and failed files stay.
    void importWriterDropsBothKeptForARolledBackSong()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        Song existing = fixture("Holy Holy Holy");
        QVERIFY(store.save(existing).ok);
        ImportWriter writer(store, ImportWriter::Duplicates::SkipSameIdWarnSameTitle);
        {
            SongStore::Batch batch(store);
            writer.startBatch();
            writer.add({"clash.json", fixture("Holy Holy Holy"), {}, {}, {"its own warning"}});
            QCOMPARE(writer.report().warnings.size(), 2);
            writer.add({"notes.json", {}, "not a song", {}, {"no groups"}});
            writer.add({"bad.json", {}, {}, "unreadable", {"odd header"}});
        }
        writer.batchFailed("disk full");
        // The song's own parser warning stays; only "both are kept" goes with the save.
        QCOMPARE(writer.report().warnings,
                 (QStringList{"clash.json: its own warning", "notes.json: no groups", "bad.json: odd header"}));
        QCOMPARE(writer.report().failed,
                 (QList<std::pair<QString, QString>>{{"clash.json", "disk full"}, {"bad.json", "unreadable"}}));
        QCOMPARE(store.list().size(), 1);
    }

    // #77 review: the operator can add, rename, or delete songs between batches; each batch
    // sees the library as it is.
    void importWriterSeesTitlesChangedBetweenBatches()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        ImportWriter pro(store, ImportWriter::Duplicates::SkipSameTitle);
        ImportWriter json(store, ImportWriter::Duplicates::SkipSameIdWarnSameTitle);

        Song operators = fixture("Holy Holy Holy");   // the operator pastes it mid-import
        QVERIFY(store.save(operators).ok);
        pro.startBatch();
        pro.add({"holy.pro", fixture("Holy Holy Holy"), {}, {}, {}});
        QCOMPARE(pro.report().skipped.size(), 1);
        json.startBatch();
        json.add({"holy.json", fixture("Holy Holy Holy"), {}, {}, {}});
        QCOMPARE(json.report().warnings.size(), 1);   // a different song with that title

        operators.title = "Holy (Short)";   // renamed...
        QVERIFY(store.save(operators).ok);
        for (const SongSummary &s : store.list()) {   // ...and the imported copy deleted
            if (s.id != operators.id)
                QVERIFY(store.remove(s.id).ok);
        }
        pro.startBatch();
        pro.add({"holy again.pro", fixture("Holy Holy Holy"), {}, {}, {}});
        QCOMPARE(pro.report().imported, QStringList{"Holy, Holy, Holy"});
    }

    // #555: an import saves one batch per GUI tick. Reading every title for each batch made a long
    // import take quadratic time. If nothing else writes, the import reads the titles once.
    void importWriterReadsTheTitlesOnceWhileNothingElseWrites()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        ImportWriter writer(store, ImportWriter::Duplicates::SkipSameTitle);
        for (const QString title : {"One", "Two", "Three"}) {
            SongStore::Batch batch(store);
            writer.startBatch();
            Song song = fixture("Amazing Grace");
            song.title = title;
            writer.add({title + ".pro", song, {}, {}, {}});
            QVERIFY(batch.commit().ok);
        }
        QCOMPARE(writer.titleReads(), 1);   // the constructor's
        SongStore::Batch batch(store);
        writer.startBatch();
        QCOMPARE(writer.titleReads(), 1);
        Song again = fixture("Amazing Grace");
        again.title = "two";   // its own saves still count
        writer.add({"two again.pro", again, {}, {}, {}});
        QCOMPARE(writer.report().imported, (QStringList{"One", "Two", "Three"}));
        QCOMPARE(writer.report().skipped.size(), 1);
    }

    // #555: another program, such as sqlite3 or a sync tool, can also rename a song during an import.
    void importWriterSeesTitlesAnotherProgramChanged()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        Song holy = fixture("Holy Holy Holy");
        QVERIFY(store.save(holy).ok);
        ImportWriter writer(store, ImportWriter::Duplicates::SkipSameTitle);
        {
            QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "other program");
            other.setDatabaseName(library->databasePath());
            QVERIFY(other.open());
            QVERIFY(QSqlQuery(other).exec("UPDATE song SET title = 'Renamed'"));
        }
        QSqlDatabase::removeDatabase("other program");
        Song mine = fixture("Amazing Grace");   // the writer's own save after it doesn't hide it
        writer.add({"grace.pro", mine, {}, {}, {}});
        writer.startBatch();
        writer.add({"holy.pro", fixture("Holy Holy Holy"), {}, {}, {}});
        QCOMPARE(writer.report().imported, (QStringList{"Amazing Grace", "Holy, Holy, Holy"}));
    }

    // #555 review: a title read that fails is tried again at the next batch, with no other write
    // to prompt it. Otherwise a ProPresenter import would save every song already in the library again.
    void importWriterReadsTheTitlesAgainAfterAFailedRead()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        Song holy = fixture("Holy Holy Holy");
        QVERIFY(store.save(holy).ok);
        ImportWriter writer(store, ImportWriter::Duplicates::SkipSameTitle);
        QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "other program");
        other.setDatabaseName(library->databasePath());
        QVERIFY(other.open());
        QVERIFY(QSqlQuery(other).exec("ALTER TABLE song RENAME TO song_away"));   // reads of song fail

        writer.startBatch();
        QCOMPARE(writer.titleReads(), 2);
        writer.add({"holy.pro", fixture("Holy Holy Holy"), {}, {}, {}});
        QCOMPARE(writer.report().skipped.size(), 1);   // the titles of the last read that worked
        writer.startBatch();
        QCOMPARE(writer.titleReads(), 3);

        QVERIFY(QSqlQuery(other).exec("ALTER TABLE song_away RENAME TO song"));
        other.close();
        other = {};
        QSqlDatabase::removeDatabase("other program");
        writer.startBatch();
        writer.add({"holy again.pro", fixture("Holy Holy Holy"), {}, {}, {}});
        QCOMPARE(writer.report().skipped.size(), 2);
    }

    // #83: the worker's reader refuses a song over the limits, so it never reaches a save.
    void anOversizedSongIsSkippedWhenRead()
    {
        QTemporaryDir files, lib;
        Song huge = fixture("Amazing Grace");
        huge.title = "Huge";
        const Group verse = huge.groups[0];
        huge.groups.clear();
        for (int i = 0; i <= songlimits::kGroups; ++i) {
            Group g = verse;
            g.id = QUuid::createUuid();
            huge.groups << g;
        }
        for (Arrangement &a : huge.arrangements)
            a.sequence = {huge.groups[0].id};
        QFile f(files.filePath(songFileName(huge.title)));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(songToJson(huge));
        f.close();

        const ImportFile read = readSongFile(QFileInfo(f.fileName()));
        QVERIFY(!read.song);
        QVERIFY(read.error.isEmpty());
        QCOMPARE(read.skipped, QStringLiteral("too many groups: 501; the limit is 500"));

        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        const SongImportReport r = importSongs(files.path(), store);
        QVERIFY(r.imported.isEmpty());
        QCOMPARE(r.skipped, (QList<std::pair<QString, QString>>{{QFileInfo(f).fileName(), read.skipped}}));
        QVERIFY(store.list().isEmpty());
    }

    // #83: each limit is checked by the worker's reader, not only the group count.
    void theReaderRefusesASongOverAnyLimit_data()
    {
        using namespace songlimits;
        QTest::addColumn<QString>("limit");
        QTest::addColumn<QString>("reason");
        QTest::newRow("slides in a group") << "slides per group"
            << QStringLiteral("too many slides in \"Verse 1\": 501; the limit is 500");
        QTest::newRow("slides") << "slides" << QStringLiteral("too many slides: 10,001; the limit is 10,000");
        QTest::newRow("arrangements") << "arrangements" << QStringLiteral("too many arrangements: 101; the limit is 100");
        QTest::newRow("steps") << "steps" << QStringLiteral("too many steps in arrangement \"Long\": 1,001; the limit is 1,000");
        QTest::newRow("characters") << "characters"
            << QStringLiteral("too many characters in a slide of \"Verse 1\": 10,001; the limit is 10,000");
        QTest::newRow("region text") << "region text"
            << QStringLiteral("too many characters in region \"reference\" of \"Verse 1\": 10,001; the limit is 10,000");
        QTest::newRow("regions") << "regions" << QStringLiteral("too many regions in \"Verse 1\": 33; the limit is 32");
    }
    void theReaderRefusesASongOverAnyLimit()
    {
        using namespace songlimits;
        QFETCH(QString, limit);
        QFETCH(QString, reason);
        Song s;
        s.id = QUuid::createUuid();
        s.title = "Over";
        s.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"line"}}};
        if (limit == "slides per group") {
            s.groups[0].slides = QStringList(kSlidesPerGroup + 1, "line");
        } else if (limit == "slides") {
            s.groups.clear();
            for (int i = 0; i <= kSlides / kSlidesPerGroup; ++i)   // 21 groups of 500
                s.groups << Group{QUuid::createUuid(), QStringLiteral("Verse %1").arg(i + 1), "",
                                  QStringList(i == 0 ? 1 : kSlidesPerGroup, "line")};
        } else if (limit == "arrangements") {
            for (int i = 0; i <= kArrangements; ++i)
                s.arrangements << Arrangement{QUuid::createUuid(), QStringLiteral("A %1").arg(i), {s.groups[0].id}, {}};
        } else if (limit == "steps") {
            s.arrangements = {Arrangement{QUuid::createUuid(), "Long", QList<QUuid>(kSteps + 1, s.groups[0].id), {}}};
        } else if (limit == "region text") {
            s.groups[0].regionText = {{"reference", QString(kCharactersPerSlide + 1, QChar('a'))}};
        } else if (limit == "regions") {
            for (int i = 0; i <= kRegionTexts; ++i)
                s.groups[0].regionText.insert(QStringLiteral("r%1").arg(i), "a");
        } else {
            s.groups[0].slides = {QString(kCharactersPerSlide + 1, QChar('a'))};
        }
        QCOMPARE(songLimitError(s), reason);
        QTemporaryDir files;
        QFile f(files.filePath(songFileName(s.title)));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(songToJson(s));
        f.close();
        const ImportFile read = readSongFile(QFileInfo(f.fileName()));
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        QVERIFY(!read.song);
        QCOMPARE(read.skipped, reason);
    }

    // #83: a song handed straight to the writer is refused by the save, and reported failed.
    void importWriterRefusesAnOversizedSong()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        ImportWriter writer(store, ImportWriter::Duplicates::SkipSameIdWarnSameTitle);
        Song huge = fixture("Amazing Grace");
        const Group verse = huge.groups[0];
        huge.groups.clear();
        for (int i = 0; i <= songlimits::kGroups; ++i) {
            Group g = verse;
            g.id = QUuid::createUuid();
            huge.groups << g;
        }
        for (Arrangement &a : huge.arrangements)
            a.sequence = {huge.groups[0].id};
        writer.add({"huge.json", huge, {}, {}, {"a warning"}});
        QVERIFY(writer.report().imported.isEmpty());
        QCOMPARE(writer.report().failed,
                 (QList<std::pair<QString, QString>>{{"huge.json", "too many groups: 501; the limit is 500"}}));
        QCOMPARE(writer.report().warnings, QStringList{"huge.json: a warning"});
        QVERIFY(store.list().isEmpty());
    }

    // #69
    void importSkipsFilesTooLargeToBeSongsAndReportsProgress()
    {
        QTemporaryDir lib, in;
        auto library = Library::open(lib.path()).library;
        SongStore store(*library);
        QFile::copy(fixtures + "/Amazing Grace.visualis-song.json", in.filePath("Amazing Grace.visualis-song.json"));
        QFile huge(in.filePath("Huge.visualis-song.json"));
        QVERIFY(huge.open(QIODevice::WriteOnly));
        QVERIFY(huge.resize(kMaxSongFileBytes + 1));
        huge.close();

        QList<std::pair<int, int>> calls;
        const SongImportReport r = importSongs(in.path(), store, [&](int done, int total) {
            calls << std::pair{done, total};
            return true;
        });
        QCOMPARE(r.imported, QStringList{"Amazing Grace"});
        QCOMPARE(r.skipped.size(), 1);
        QCOMPARE(r.skipped[0].first, QStringLiteral("Huge.visualis-song.json"));
        QCOMPARE(calls, (QList<std::pair<int, int>>{{0, 2}, {1, 2}, {2, 2}}));
    }
};

QTEST_GUILESS_MAIN(SongJsonTest)
#include "tst_songjson.moc"
