#include "scripture/apibibletext.h"

#include "library/libraryfiles.h"

#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <thread>

using namespace visualis;

namespace {

const QString kBible = QStringLiteral("0123456789abcdef-01");
const QDateTime kNow(QDate(2027, 1, 10), QTime(9, 0), QTimeZone::UTC);

FetchedChapter chapter(const QString &book, int number, const QStringList &texts, const QDateTime &at = kNow)
{
    FetchedChapter out{at, false, {}};
    for (qsizetype i = 0; i < texts.size(); ++i) {
        const int n = int(i) + 1;
        out.verses << Verse{book, number, n, n, i == 0, texts[i], QStringLiteral("<wj>%1</wj>").arg(texts[i]), texts[i].isEmpty()};
    }
    return out;
}

VerseRange range(const QString &book, int c1, std::optional<int> v1, int c2, std::optional<int> v2)
{
    return {book, c1, v1, c2, v2};
}

} // namespace

// #208: the chapters fetched from API.Bible, in memory and in their file. All the text is made up. tst_bibles tests
// the rules for ranges, on the same cases as the bundled Bibles.
class ApiBibleTextTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_path;

    static QStringList chaptersOf(const QList<VerseRange> &ranges)
    {
        QStringList out;
        for (const auto &[book, c] : chaptersIn(ranges))
            out << QStringLiteral("%1 %2").arg(book).arg(c);
        return out;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_path = m_dir->filePath("api-bibles.sqlite");
    }

    void textIsDueAfter14DaysAndExpiredAfter30()
    {
        QCOMPARE(textAge(kNow, kNow), TextAge::Fresh);
        QCOMPARE(textAge(kNow.addDays(-14).addSecs(60), kNow), TextAge::Fresh);
        QCOMPARE(textAge(kNow.addDays(-14), kNow), TextAge::Due);
        QCOMPARE(textAge(kNow.addDays(-30).addSecs(60), kNow), TextAge::Due);
        QCOMPARE(textAge(kNow.addDays(-30), kNow), TextAge::Expired);
        // The Mac's clock was wrong when the chapter was fetched, so its age is unknown.
        QCOMPARE(textAge(kNow.addDays(2), kNow), TextAge::Due);
        QCOMPARE(textAge(QDateTime(), kNow), TextAge::Expired);
    }

    void namesTheChaptersOfAReading()
    {
        QCOMPARE(chaptersOf({range("JHN", 3, 16, 3, 17)}), QStringList{"JHN 3"});
        QCOMPARE(chaptersOf({range("JHN", 3, 16, 5, 2), range("JHN", 4, 1, 4, 2), range("PSA", 23, {}, 23, {})}),
                 (QStringList{"JHN 3", "JHN 4", "JHN 5", "PSA 23"}));
        QCOMPARE(chaptersOf({range("JUD", 1, {}, 40, {}), range("XXX", 1, 1, 1, 1)}), QStringList{"JUD 1"});
    }

    void saysWhyAChapterCantBeShown()
    {
        FetchedChapters chapters{{{kBible, "JHN", 3}, chapter("JHN", 3, {"One.", "Two."})},
                                 {{kBible, "JHN", 4}, chapter("JHN", 4, {"Old."}, kNow.addDays(-31))}};
        const ApiText text{"RVX", kBible};
        QVERIFY(fetchedVerses(chapters, text, {range("JHN", 3, 2, 3, 2)}, kNow).ok());

        const PassageResult missing = fetchedVerses(chapters, text, {range("JHN", 3, 1, 3, 1), range("ROM", 8, 1, 8, 2)}, kNow);
        QCOMPARE(missing.error, "Romans 8 in RVX hasn't been fetched from API.Bible yet.");
        QVERIFY(missing.passage.verses.isEmpty());

        const PassageResult expired = fetchedVerses(chapters, text, {range("JHN", 3, 1, 4, 1)}, kNow);
        QCOMPARE(expired.error, "John 4 in RVX is over 30 days old, so it has to be fetched again.");
        QVERIFY(expired.passage.verses.isEmpty());

        // A chapter from another Bible is never used.
        QVERIFY(!fetchedVerses(chapters, {"RVX", "other-01"}, {range("JHN", 3, 2, 3, 2)}, kNow).ok());
    }

    void keepsChaptersInTheFile()
    {
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::Ok);   // no file yet
        QCOMPARE(writeApiBibles(m_path, {}, kNow), "");
        QVERIFY(!QFileInfo::exists(m_path));
        const FetchedChapters first{{{kBible, "ACT", 8}, chapter("ACT", 8, {"One \u201cquoted\u201d.", "", "Three."})},
                                    {{kBible, "ACT", 29}, {kNow, true, {}}}};
        QCOMPARE(writeApiBibles(m_path, first, kNow), "");
        const FetchedChapters newer{{{kBible, "ACT", 8}, chapter("ACT", 8, {"One, changed."}, kNow.addDays(15))}};
        QCOMPARE(readApiBibles(m_path).chapters, first);
        QCOMPARE(writeApiBibles(m_path, newer, kNow.addDays(15)), "");
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::Ok);
        QCOMPARE(readApiBibles(m_path).chapters, newer);   // the whole contents
    }

    // Required by section 12 of API.Bible's terms and by Decision 14.
    void onlyThisUserMayReadTheFile()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows has no such permissions");
#endif
        const QFile::Permissions others = QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther;
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 3}, chapter("JHN", 3, {"One."})}}, kNow), "");
        QVERIFY(!(QFile::permissions(m_path) & others));
        // A file that lost its permissions, for example because it was copied, gets them back.
        QVERIFY(QFile::setPermissions(m_path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther));
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 3}, chapter("JHN", 3, {"One."})}}, kNow), "");
        QVERIFY(!(QFile::permissions(m_path) & others));
    }

    void deletesTextThatIsLeftOut()
    {
        const std::pair other{ChapterId{"other-01", "JHN", 3}, chapter("JHN", 3, {"Other words."})};
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 3}, chapter("JHN", 3, {"Zebedee words."})}, other}, kNow), "");
        QCOMPARE(writeApiBibles(m_path, {other}, kNow), "");
        QCOMPARE(readApiBibles(m_path).chapters, FetchedChapters{other});
        // The text is gone from the file's bytes as well as from its tables.
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(bytes.contains("Other words"));
        QVERIFY(!bytes.contains("Zebedee"));
    }

    // The record of when a chapter was fetched stays for a while, so a reading can say that its text is too old.
    void deletesTextThatIsTooOldToShow()
    {
        const FetchedChapters chapters{{{kBible, "JHN", 3}, chapter("JHN", 3, {"Zebedee words."})},
                                       {{kBible, "JHN", 4}, chapter("JHN", 4, {"Newer."}, kNow.addDays(20))}};
        FetchedChapters old = chapters;
        QVERIFY(!deleteOldText(old, kNow.addDays(29)));
        QCOMPARE(old, chapters);
        QVERIFY(deleteOldText(old, kNow.addDays(30)));
        QVERIFY(old.value({kBible, "JHN", 3}).verses.isEmpty());
        QCOMPARE(old.value({kBible, "JHN", 3}).fetchedAt, kNow);
        QCOMPARE(old.value({kBible, "JHN", 4}).verses.size(), 1);
        QVERIFY(!deleteOldText(old, kNow.addDays(30)));
        deleteOldText(old, kNow.addDays(120));
        QVERIFY(old.isEmpty());

        QCOMPARE(writeApiBibles(m_path, chapters, kNow), "");
        QCOMPARE(writeApiBibles(m_path, chapters, kNow.addDays(30)), "");
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("Zebedee"));
    }

    void replacesADamagedFile()
    {
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(8192, 'x'));
        file.close();
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::Damaged);
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 3}, chapter("JHN", 3, {"One."})}}, kNow), "");
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::Ok);
        QCOMPARE(readApiBibles(m_path).chapters.size(), 1);
    }

    // The version is on the first page, so it can still be read.
    void replacesAFileThatIsDamagedFurtherOn()
    {
        FetchedChapters chapters;
        for (int c = 1; c <= 50; ++c)
            chapters.insert({kBible, "PSA", c}, chapter("PSA", c, QStringList(40, "Words of a verse.")));
        QCOMPARE(writeApiBibles(m_path, chapters, kNow), "");
        QFile file(m_path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.size() > 3 * 4096);
        file.seek(4096);
        file.write(QByteArray(file.size() - 4096, 'x'));
        file.close();
        const FetchedChapters one{{{kBible, "JHN", 3}, chapter("JHN", 3, {"One."})}};
        QCOMPARE(writeApiBibles(m_path, one, kNow), "");
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::Ok);
        QCOMPARE(readApiBibles(m_path).chapters, one);
    }

    // The power can fail during a save. SQLite then finds the journal beside the file, and has to undo the save.
    void readsAFileWhoseSaveWasCutOff()
    {
        FetchedChapters chapters;
        for (int c = 1; c <= 50; ++c)
            chapters.insert({kBible, "PSA", c}, chapter("PSA", c, QStringList(40, "Words of a verse.")));
        QCOMPARE(writeApiBibles(m_path, chapters, kNow), "");
        const auto bytesOf = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const QByteArray saved = bytesOf(m_path);
        const QString crashed = m_dir->filePath("crashed.sqlite");
        QCOMPARE(withConnection(m_path, {}, [&](QSqlDatabase &db) {
            QSqlQuery q(db);
            // With these, SQLite writes to the file before the commit. macOS turns cache_spill off.
            for (const char *sql : {"PRAGMA cache_spill = 1", "PRAGMA cache_size = 5", "BEGIN IMMEDIATE", "UPDATE chapter SET verses = zeroblob(9000)"})
                if (!q.exec(QString::fromLatin1(sql)))
                    return q.lastError().text();
            return QFile::copy(m_path, crashed) && QFile::copy(m_path + "-journal", crashed + "-journal")
                ? QString() : QStringLiteral("not copied");
        }), "");
        QVERIFY(bytesOf(crashed) != saved);   // it was cut off halfway
        QVERIFY(bytesOf(crashed + "-journal").size() > 512);
        const ApiBiblesFile read = readApiBibles(crashed);
        QCOMPARE(read.state, ApiBiblesFile::State::Ok);
        QCOMPARE(read.chapters, chapters);
    }

    void leavesANewerVisualissFileAlone()
    {
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 3}, chapter("JHN", 3, {"One."})}}, kNow), "");
        QCOMPARE(withConnection(m_path, {}, [](QSqlDatabase &db) {
            return QSqlQuery(db).exec("PRAGMA user_version = 99") ? QString() : QStringLiteral("no");
        }), "");
        QCOMPARE(readApiBibles(m_path).state, ApiBiblesFile::State::TooNew);
        QVERIFY(!writeApiBibles(m_path, {}, kNow).isEmpty());
        QCOMPARE(withConnection(m_path, {}, [](QSqlDatabase &db) {
            QSqlQuery q(db);
            return q.exec("SELECT count(*) FROM chapter") && q.next() ? q.value(0).toString() : QStringLiteral("no");
        }), "1");
    }

    // Another library window or another program can read the file while it's being written.
    void canBeReadWhileItsWritten()
    {
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 1}, chapter("JHN", 1, {"One."})}}, kNow), "");
        QStringList errors;
        std::atomic_bool done = false;
        std::thread writer([&] {
            FetchedChapters all;
            for (int i = 0; i < 300; ++i) {
                all.insert({kBible, "JHN", i % 21 + 1}, chapter("JHN", i % 21 + 1, QStringList(40, "Words.")));
                if (const QString error = writeApiBibles(m_path, all, kNow); !error.isEmpty())
                    errors << error;
            }
            done = true;
        });
        int reads = 0, unread = 0;
        while (!done) {
            ++reads;
            const ApiBiblesFile read = readApiBibles(m_path);
            unread += read.state != ApiBiblesFile::State::Ok || read.chapters.isEmpty();
        }
        writer.join();
        QCOMPARE(errors, QStringList());
        QCOMPARE(unread, 0);
        QVERIFY(reads > 10);
        QCOMPARE(readApiBibles(m_path).chapters.size(), 21);
    }

    void aLockedFileIsntDamaged()
    {
        QCOMPARE(writeApiBibles(m_path, {{{kBible, "JHN", 3}, chapter("JHN", 3, {"One."})}}, kNow), "");
        QCOMPARE(withConnection(m_path, {}, [this](QSqlDatabase &db) {
            if (!QSqlQuery(db).exec("BEGIN EXCLUSIVE"))
                return QStringLiteral("couldn't lock it");
            if (readApiBibles(m_path).state != ApiBiblesFile::State::Unreadable)
                return QStringLiteral("it was read");
            return writeApiBibles(m_path, {}, kNow).isEmpty() ? QStringLiteral("it was changed") : QString();
        }), "");
        QCOMPARE(readApiBibles(m_path).chapters.size(), 1);
    }
};

QTEST_GUILESS_MAIN(ApiBibleTextTest)
#include "tst_apibibletext.moc"
