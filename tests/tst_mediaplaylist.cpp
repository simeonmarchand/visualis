#include "live/savedliststore.h"
#include "media/mediaplaylist.h"

#include <QTemporaryDir>
#include <QTest>

using namespace visualis;

// Tests for the library's media playlists (#419) as the library stores them.
class MediaPlaylistTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = Library::open(m_dir->path()).library;
        QVERIFY(m_library);
    }
    void cleanup() { m_library.reset(); }

    void aLibraryStartsWithNone()
    {
        const SavedList<MediaPlaylist> list = load();
        QVERIFY(list.error.isEmpty());
        QVERIFY(list.items.isEmpty());
    }

    void aPlaylistKeepsItsOrder()
    {
        const QList<MediaPlaylist> playlists{{QUuid::createUuid(), "Announcements", {m_b, m_a}, {}},
                                             {QUuid::createUuid(), "Christmas", {}, {}}};
        QVERIFY(saveSavedList(*m_library, savedMediaPlaylists(), load(), playlists).ok());
        QCOMPARE(load().items, playlists);
        QVERIFY(load().warnings.isEmpty());
    }

    // The stored format, which exports also use. Fields from a newer version are kept.
    void theStoredFormat()
    {
        const QString json = QStringLiteral(
            R"([{"color":"#112233","id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10","media":["%1","%2"],"name":"Loops"}])")
                                 .arg(m_b.toString(QUuid::WithoutBraces), m_a.toString(QUuid::WithoutBraces));
        const SavedList<MediaPlaylist> list = savedListFromJson(savedMediaPlaylists(), json);
        QVERIFY2(list.warnings.isEmpty(), qPrintable(list.warnings.join('\n')));
        QCOMPARE(list.items.size(), 1);
        QCOMPARE(list.items[0].name, QStringLiteral("Loops"));
        QCOMPARE(list.items[0].media, (QList<QUuid>{m_b, m_a}));
        QCOMPARE(savedListToJson(savedMediaPlaylists(), list.items), json);
    }

    void aPlaylistWithoutAnIdOrANameIsSkippedAndKept()
    {
        const QString json = R"([{"name":"No id"}, {"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10","name":"  "}, 7,
                                 {"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11","name":" Loops "}])";
        const SavedList<MediaPlaylist> list = savedListFromJson(savedMediaPlaylists(), json);
        QCOMPARE(list.items.size(), 1);
        QCOMPARE(list.items[0].name, QStringLiteral("Loops"));
        QCOMPARE(list.skipped.size(), 3);
        QCOMPARE(list.warnings.size(), 3);
    }

    // A newer version may store files in another form (#574 could add a length). This version doesn't show
    // them, but writes them back, so an edit here never loses them.
    void filesThisVersionCantReadAreKept()
    {
        const QString json = QStringLiteral(
            R"([{"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10","media":[{"id":"x","seconds":5},"%1",7,"%2"],"name":"Loops"},)"
            R"({"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11","media":{"files":[]},"name":"Newer"}])")
                                 .arg(m_b.toString(QUuid::WithoutBraces), m_a.toString(QUuid::WithoutBraces));
        SavedList<MediaPlaylist> list = savedListFromJson(savedMediaPlaylists(), json);
        QCOMPARE(list.items.size(), 1);
        QCOMPARE(list.items[0].media, (QList<QUuid>{m_b, m_a}));
        QCOMPARE(list.warnings.size(), 2);
        list.items[0].name = "Renamed";
        const QJsonArray saved = QJsonDocument::fromJson(
            savedListToJson(savedMediaPlaylists(), list.items, list.skipped).toUtf8()).array();
        const QJsonArray stored = QJsonDocument::fromJson(json.toUtf8()).array();
        const QJsonArray files = stored[0]["media"].toArray();
        // The files that can be read keep their order. The others follow them.
        QCOMPARE(saved[0]["media"].toArray(), (QJsonArray{files[1], files[3], files[0], files[2]}));
        QCOMPARE(saved[1], stored[1]);
    }

    void badFilesInAPlaylistAreLeftOut_data()
    {
        QTest::addColumn<QString>("media");
        QTest::addColumn<QList<QUuid>>("read");
        QTest::addColumn<int>("warnings");
        const QString a = '"' + m_a.toString(QUuid::WithoutBraces) + '"';
        const QString b = '"' + m_b.toString(QUuid::WithoutBraces) + '"';
        QTest::newRow("unreadable") << "[" + a + R"(, "x", 7, null, )" + b + "]" << QList<QUuid>{m_a, m_b} << 1;
        QTest::newRow("repeated") << "[" + a + ", " + b + ", " + a + "]" << QList<QUuid>{m_a, m_b} << 1;
        QTest::newRow("empty") << "[]" << QList<QUuid>{} << 0;
    }
    void badFilesInAPlaylistAreLeftOut()
    {
        QFETCH(QString, media);
        const SavedList<MediaPlaylist> list = savedListFromJson(savedMediaPlaylists(),
            R"([{"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10","name":"Loops","media":)" + media + "}]");
        QCOMPARE(list.items.size(), 1);
        QTEST(list.items[0].media, "read");
        QTEST(int(list.warnings.size()), "warnings");
    }

    void aFileIsInAPlaylistOnce()
    {
        MediaPlaylist playlist;
        QCOMPARE(playlist.add({m_b, QUuid(), m_b}), 1);
        QCOMPARE(playlist.add({m_b, m_a}), 1);
        QCOMPARE(playlist.add({m_a}), 0);
        QCOMPARE(playlist.media, (QList<QUuid>{m_b, m_a}));
    }

    void aFileMovesToAPlaceOrTheNearestEnd()
    {
        const QUuid c{"0c000000-0000-4000-8000-000000000003"};
        MediaPlaylist playlist{{}, {}, {m_a, m_b, c}, {}};
        QVERIFY(playlist.move(m_a, 1));
        QCOMPARE(playlist.media, (QList<QUuid>{m_b, m_a, c}));
        QVERIFY(playlist.move(m_b, 9));
        QCOMPARE(playlist.media, (QList<QUuid>{m_a, c, m_b}));
        QVERIFY(playlist.move(c, -1));
        QCOMPARE(playlist.media, (QList<QUuid>{c, m_a, m_b}));
        QVERIFY(!playlist.move(QUuid::createUuid(), 0));
        QCOMPARE(playlist.media, (QList<QUuid>{c, m_a, m_b}));
    }

    // When reading the library's files fails, the result doesn't show which files are gone.
    void onlyFilesTheLibraryHasAreKept()
    {
        MediaPlaylist playlist{{}, {}, {m_b, m_a}, {}};
        QCOMPARE(playlist.keepOnly(std::nullopt), 0);
        QCOMPARE(playlist.media, (QList<QUuid>{m_b, m_a}));
        QCOMPARE(playlist.keepOnly(QSet<QUuid>{m_a, QUuid::createUuid()}), 1);
        QCOMPARE(playlist.media, QList<QUuid>{m_a});
        QCOMPARE(playlist.keepOnly(QSet<QUuid>{}), 1);
        QVERIFY(playlist.media.isEmpty());
    }

private:
    SavedList<MediaPlaylist> load() const { return loadSavedList(*m_library, savedMediaPlaylists()); }

    const QUuid m_a{"0a000000-0000-4000-8000-000000000001"};
    const QUuid m_b{"0b000000-0000-4000-8000-000000000002"};
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
};

QTEST_MAIN(MediaPlaylistTest)
#include "tst_mediaplaylist.moc"
