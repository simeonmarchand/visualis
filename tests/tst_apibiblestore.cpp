#include "scripture/apibiblestore.h"

#include "library/libraryfiles.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

const ChapterId kMine{QStringLiteral("mine-01"), QStringLiteral("JHN"), 3};
const ChapterId kOther{QStringLiteral("other-01"), QStringLiteral("JHN"), 3};

FetchedChapter chapter(const QString &text, int daysAgo = 0)
{
    // The time is in whole seconds, because the file stores whole seconds.
    const QDateTime at = QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch(), QTimeZone::UTC).addDays(-daysAgo);
    return {at, false, {Verse{"JHN", 3, 1, 1, true, text, text}}};
}

// Acts as another program that locks the file until this object is destroyed.
class Lock
{
public:
    explicit Lock(const QString &path) : m_name("lock-" + path)
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", m_name);
        db.setDatabaseName(path);
        m_held = db.open() && QSqlQuery(db).exec("BEGIN EXCLUSIVE");
    }
    ~Lock()
    {
        QSqlDatabase::database(m_name, false).close();
        QSqlDatabase::removeDatabase(m_name);
    }
    bool held() const { return m_held; }

private:
    QString m_name;
    bool m_held = false;
};

} // namespace

// #208: what happens to the API.Bible text in memory and in its file when a save fails, the library changes or the app
// quits. All the text is made up. tst_apibibletext tests the file itself.
class ApiBibleStoreTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_path;

    FetchedChapters inFile() const { return readApiBibles(m_path).chapters; }
    std::unique_ptr<ApiBibleStore> opened() const
    {
        auto store = std::make_unique<ApiBibleStore>();
        store->setRetryMs(20);
        QSignalSpy read(store.get(), &ApiBibleStore::opened);
        store->open(m_path);
        if (!read.wait())
            qFatal("not opened");
        return store;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_path = m_dir->filePath("api-bibles.sqlite");
        QCOMPARE(writeApiBibles(m_path, {{kMine, chapter("Mine.")}, {kOther, chapter("Other.")}},
                                QDateTime::currentDateTimeUtc()), "");
    }

    void savesWhatIsKeptAndRemoved()
    {
        const auto store = opened();
        QCOMPARE(store->chapters().size(), 2);
        const ChapterId third{"third-01", "JHN", 3};
        store->keep(third, chapter("Third."));
        store->remove("other-01");   // while the save before runs
        QTRY_COMPARE(inFile(), store->chapters());
        QCOMPARE(inFile().keys().size(), 2);
        QVERIFY(inFile().contains(third));
        store->removeAll();
        QTRY_VERIFY(inFile().isEmpty());
    }

    // The next two tests cover text that the terms require the app to delete, so the removal must not be lost.
    void aRemovalReachesTheFileAfterASwitch()
    {
        const auto store = opened();
        store->remove("mine-01");
        store->open(m_dir->filePath("another.sqlite"));
        QVERIFY(store->chapters().isEmpty());
        QTRY_COMPARE(inFile().keys(), QList<ChapterId>{kOther});
        QTRY_VERIFY(store->isOpen());
        QVERIFY(!QFileInfo::exists(m_dir->filePath("another.sqlite")));
    }

    void aRemovalReachesTheFileAtQuitAfterAFailedSave()
    {
        auto store = opened();
        store->setRetryMs(60'000);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be saved"));
        {
            const Lock lock(m_path);
            QVERIFY(lock.held());
            store->remove("mine-01");
            QTest::qWait(1500);   // longer than a save waits for a lock
        }
        QCOMPARE(inFile().size(), 2);
        store.reset();
        QCOMPARE(inFile().keys(), QList<ChapterId>{kOther});
    }

    void aRemovalWhileTheFileIsReadStillCounts_data()
    {
        QTest::addColumn<bool>("quit");
        QTest::newRow("then it opens") << false;
        QTest::newRow("then the app quits") << true;
    }
    void aRemovalWhileTheFileIsReadStillCounts()
    {
        QFETCH(const bool, quit);
        auto store = std::make_unique<ApiBibleStore>();
        store->open(m_path);
        QVERIFY(!store->isOpen());
        store->remove("mine-01");
        if (quit)
            store.reset();
        else
            QTRY_COMPARE(store->chapters().keys(), QList<ChapterId>{kOther});
        QTRY_COMPARE(inFile().keys(), QList<ChapterId>{kOther});
    }

    // Another program can have the file at launch. Its text still comes back, and nothing replaces it meanwhile.
    void textFromAFileThatWasLockedAtLaunchComesBack()
    {
        ApiBibleStore store;
        store.setRetryMs(20);
        QSignalSpy opened(&store, &ApiBibleStore::opened);
        const ChapterId third{"third-01", "JHN", 3};
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        {
            const Lock lock(m_path);
            QVERIFY(lock.held());
            store.open(m_path);
            QVERIFY(opened.wait(15'000));   // it gives up waiting, so that readings can be fetched
            QVERIFY(store.chapters().isEmpty());
            store.keep(third, chapter("Third."));
            store.keep(kOther, chapter("Other, newer."));
            store.remove("mine-01");
        }
        QTRY_COMPARE(opened.size(), 2);
        QCOMPARE(store.chapters().size(), 2);
        QCOMPARE(store.chapters().value(kOther).verses.first().text, "Other, newer.");
        QTRY_COMPARE(inFile(), store.chapters());
    }

    void closingWhileTheFileWasNeverReadKeepsItsText_data()
    {
        QTest::addColumn<bool>("removed");
        QTest::newRow("nothing was removed") << false;
        QTest::newRow("a Bible was removed") << true;
    }
    void closingWhileTheFileWasNeverReadKeepsItsText()
    {
        QFETCH(const bool, removed);
        auto store = std::make_unique<ApiBibleStore>();
        store->setRetryMs(60'000);
        QSignalSpy opened(store.get(), &ApiBibleStore::opened);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        {
            const Lock lock(m_path);
            QVERIFY(lock.held());
            store->open(m_path);
            QVERIFY(opened.wait(15'000));
        }
        const ChapterId third{"third-01", "JHN", 3};
        store->keep(third, chapter("Third."));
        if (removed)
            store->remove("mine-01");
        store.reset();
        QCOMPARE(inFile().size(), removed ? 2 : 3);
        QVERIFY(inFile().contains(third) && inFile().contains(kOther));
        QCOMPARE(inFile().contains(kMine), !removed);
    }

    // The other program lets go between the last read and a write. Writing without reading again would lose kOther.
    void closingReadsTheFileAgainBeforeItReplacesIt()
    {
        auto store = std::make_unique<ApiBibleStore>();
        store->setRetryMs(60'000);
        QSignalSpy opened(store.get(), &ApiBibleStore::opened);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        auto lock = std::make_unique<Lock>(m_path);
        QVERIFY(lock->held());
        store->open(m_path);
        QVERIFY(opened.wait(15'000));
        store->remove("mine-01");
        store->close();
        QTest::qWait(1500);   // the first read gives up after a second
        lock.reset();
        store.reset();
        QCOMPARE(inFile().size(), 1);
        QVERIFY(inFile().contains(kOther));
    }

    // Nobody can say what a damaged file still holds, so a removal replaces it.
    void aRemovalReplacesADamagedFile()
    {
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(8192, 'x'));
        file.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        const auto store = opened();
        store->removeAll();
        QTRY_COMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::Ok);
    }

    void deletesOldTextWhenItOpens()
    {
        QCOMPARE(writeApiBibles(m_path, {{kMine, chapter("Old.", 29)}}, QDateTime::currentDateTimeUtc().addDays(-5)), "");
        QCOMPARE(withConnection(m_path, {}, [](QSqlDatabase &db) {
            return QSqlQuery(db).exec("UPDATE chapter SET fetched_at = fetched_at - 200000") ? QString() : QStringLiteral("no");
        }), "");
        QVERIFY(!inFile().value(kMine).verses.isEmpty());
        const auto store = opened();
        QVERIFY(store->chapters().contains(kMine));   // the record that it was here
        QVERIFY(store->chapters().value(kMine).verses.isEmpty());
        QTRY_VERIFY(inFile().value(kMine).verses.isEmpty());
    }

    void leavesANewerVisualissFileAlone()
    {
        QCOMPARE(withConnection(m_path, {}, [](QSqlDatabase &db) {
            return QSqlQuery(db).exec("PRAGMA user_version = 99") ? QString() : QStringLiteral("no");
        }), "");
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        auto store = opened();
        store->keep(kMine, chapter("New."));
        QCOMPARE(store->chapters().size(), 1);   // readings still get it
        store.reset();
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::TooNew);
    }
};

QTEST_GUILESS_MAIN(ApiBibleStoreTest)
#include "tst_apibiblestore.moc"
