#include "library/rotatinglog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

using namespace visualis;

namespace {

QString readText(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}

} // namespace

class RotatingLogTest : public QObject
{
    Q_OBJECT

private slots:
    void createsParentDirectoryAndWritesLines()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("nested/logs/visualis.log"));

        RotatingLog log(path);
        QVERIFY(log.writeLine(QStringLiteral("first line")));
        QVERIFY(log.writeLine(QStringLiteral("second\nline\r\nfolded")));

        QVERIFY(QFileInfo::exists(path));
        const QString content = readText(path);
        QCOMPARE(content, QStringLiteral("first line\nsecond line folded\n"));
    }

    void ensureExistsCreatesEmptyLogFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("deep/visualis.log"));

        RotatingLog log(path);
        QVERIFY(log.ensureExists());
        QVERIFY(QFileInfo::exists(path));
        QCOMPARE(QFileInfo(path).size(), 0);
    }

    void ensureExistsRecreatesFileRemovedWhileOpen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("visualis.log"));

        RotatingLog log(path);
        QVERIFY(log.writeLine(QStringLiteral("before removal")));
        QVERIFY(QFile::remove(path));
        QVERIFY(!QFileInfo::exists(path));

        QVERIFY(log.ensureExists());
        QVERIFY(QFileInfo::exists(path));
        QVERIFY(log.writeLine(QStringLiteral("after removal")));
        QCOMPARE(readText(path), QStringLiteral("after removal\n"));
    }

    void rotatesAtMaxBytesAndKeepsBoundedBackups()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("visualis.log"));

        // Each line "entry-00\n" is 9 bytes; maxBytes = 20 allows 2 lines (18 bytes) before rotating.
        RotatingLog log(path, 20, 2);
        for (int i = 0; i < 8; ++i)
            QVERIFY(log.writeLine(QStringLiteral("entry-%1").arg(i, 2, 10, QLatin1Char('0'))));

        QCOMPARE(readText(path), QStringLiteral("entry-06\nentry-07\n"));
        QCOMPARE(readText(RotatingLog::rotatedPath(path, 1)), QStringLiteral("entry-04\nentry-05\n"));
        QCOMPARE(readText(RotatingLog::rotatedPath(path, 2)), QStringLiteral("entry-02\nentry-03\n"));
        // Older generations beyond keepFiles = 2 are dropped.
        QVERIFY(!QFileInfo::exists(RotatingLog::rotatedPath(path, 3)));
    }

    void keepFilesZeroTruncatesWithoutBackups()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("visualis.log"));

        RotatingLog log(path, 12, 0);
        QVERIFY(log.writeLine(QStringLiteral("123456789")));
        QVERIFY(log.writeLine(QStringLiteral("abcdefghi")));

        QCOMPARE(readText(path), QStringLiteral("abcdefghi\n"));
        QVERIFY(!QFileInfo::exists(RotatingLog::rotatedPath(path, 1)));
    }

    void oversizedSingleLineWritesWithoutInfiniteRotation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("visualis.log"));

        RotatingLog log(path, 10, 2);
        QVERIFY(log.writeLine(QStringLiteral("a line much longer than ten bytes")));
        QCOMPARE(readText(path), QStringLiteral("a line much longer than ten bytes\n"));
        QVERIFY(!QFileInfo::exists(RotatingLog::rotatedPath(path, 1)));

        // Next write sees existing non-empty file > maxBytes and rotates the oversized line out.
        QVERIFY(log.writeLine(QStringLiteral("small")));
        QCOMPARE(readText(path), QStringLiteral("small\n"));
        QCOMPARE(readText(RotatingLog::rotatedPath(path, 1)), QStringLiteral("a line much longer than ten bytes\n"));
    }

    void appendsAcrossRestartsAndRotatesWhenExistingFileIsFull()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("visualis.log"));

        {
            RotatingLog first(path, 20, 2);
            QVERIFY(first.writeLine(QStringLiteral("run1-aa")));
            QVERIFY(first.writeLine(QStringLiteral("run1-bb")));
        }
        {
            RotatingLog second(path, 20, 2);
            QVERIFY(second.writeLine(QStringLiteral("run2-cc")));
        }

        QCOMPARE(readText(path), QStringLiteral("run2-cc\n"));
        QCOMPARE(readText(RotatingLog::rotatedPath(path, 1)), QStringLiteral("run1-aa\nrun1-bb\n"));
    }

    void failsSoftWhenPathIsUnwritable()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // A regular file where the parent directory would need to be makes creating the log fail.
        const QString blocker = dir.filePath(QStringLiteral("blocker"));
        QFile f(blocker);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();

        RotatingLog log(blocker + QStringLiteral("/visualis.log"));
        QVERIFY(!log.ensureExists());
        QVERIFY(!log.writeLine(QStringLiteral("dropped")));
    }

    void formatsEntriesWithUtcTimestampLevelAndCategory()
    {
        const QDateTime ts(QDate(2026, 12, 19), QTime(8, 5, 6, 78), QTimeZone::utc());
        QCOMPARE(RotatingLog::formatEntry(QtInfoMsg, QStringLiteral("visualis.commands"),
                                          QStringLiteral("next_slide"), ts),
                 QStringLiteral("2026-12-19T08:05:06.078Z INFO visualis.commands: next_slide"));
        QCOMPARE(RotatingLog::formatEntry(QtWarningMsg, QStringLiteral("default"),
                                          QStringLiteral("disk full"), ts),
                 QStringLiteral("2026-12-19T08:05:06.078Z WARN app: disk full"));
        QCOMPARE(RotatingLog::formatEntry(QtCriticalMsg, QString(),
                                          QStringLiteral("bad state"), ts),
                 QStringLiteral("2026-12-19T08:05:06.078Z CRIT app: bad state"));
    }

    void handlesConcurrentWritesAcrossThreads()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("concurrent.log"));

        RotatingLog log(path, 1024 * 1024, 2);
        constexpr int kThreads = 4;
        constexpr int kLinesPerThread = 50;
        QList<QThread *> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads << QThread::create([&log, t] {
                for (int i = 0; i < kLinesPerThread; ++i)
                    log.writeLine(QStringLiteral("t%1-%2").arg(t).arg(i));
            });
        }
        for (QThread *th : threads)
            th->start();
        for (QThread *th : threads) {
            QVERIFY(th->wait(5000));
            delete th;
        }

        const QStringList lines = readText(path).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), kThreads * kLinesPerThread);
    }
};

QTEST_GUILESS_MAIN(RotatingLogTest)
#include "tst_rotatinglog.moc"
