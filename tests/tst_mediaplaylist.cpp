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

    // The stored format, which exports share. Fields from a newer version are kept.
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

    void badFilesInAPlaylistAreLeftOut_data()
    {
        QTest::addColumn<QString>("media");
        QTest::addColumn<QList<QUuid>>("read");
        QTest::addColumn<int>("warnings");
        const QString a = '"' + m_a.toString(QUuid::WithoutBraces) + '"';
        const QString b = '"' + m_b.toString(QUuid::WithoutBraces) + '"';
        QTest::newRow("unreadable") << "[" + a + R"(, "x", 7, null, )" + b + "]" << QList<QUuid>{m_a, m_b} << 1;
        QTest::newRow("repeated") << "[" + a + ", " + b + ", " + a + "]" << QList<QUuid>{m_a, m_b} << 1;
        QTest::newRow("not a list") << a << QList<QUuid>{} << 1;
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

private:
    SavedList<MediaPlaylist> load() const { return loadSavedList(*m_library, savedMediaPlaylists()); }

    const QUuid m_a{"0a000000-0000-4000-8000-000000000001"};
    const QUuid m_b{"0b000000-0000-4000-8000-000000000002"};
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
};

QTEST_MAIN(MediaPlaylistTest)
#include "tst_mediaplaylist.moc"
