#include "media/mediafiles.h"
#include "media/mediasearch.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QStringList partials(const QString &mediaFolder)
{
    return QDir(QDir(mediaFolder).filePath(".partial")).entryList(QDir::Files | QDir::Hidden);
}

} // namespace

// Tests for searching the operator's search folders for missing library files (#421).
class MediaSearchTest : public QObject
{
    Q_OBJECT

private slots:
    void aFileIsFoundInASubfolderWhateverItsCase()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Backgrounds/Easter/SUNRISE.MP4"), "a"));
        QVERIFY(writeFile(dir.filePath("Backgrounds/Other.mp4"), "b"));

        const auto found = filesNamed({dir.path()}, {"Sunrise.mp4"});
        QCOMPARE(found.value(fileNameKey("Sunrise.mp4")), QStringList{dir.filePath("Backgrounds/Easter/SUNRISE.MP4")});
        QCOMPARE(found.size(), 1);
    }

    // macOS may return a name in decomposed form, as e plus a combining accent, where the
    // library stored it composed.
    void aNameMatchesWhicheverWayItsAccentsAreWritten()
    {
        QTemporaryDir dir;
        const QString decomposed = QStringLiteral("Création.png");
        const QString composed = QStringLiteral("Création.png");
        QVERIFY(writeFile(dir.filePath(decomposed), "a"));

        const auto found = filesNamed({dir.path()}, {composed});
        QCOMPARE(found.value(fileNameKey(composed)).size(), 1);
    }

    // Two library files whose names differ only in case match the same candidates. Each one
    // takes the candidate with its own content.
    void namesThatDifferOnlyInCaseShareTheirFiles()
    {
        QTemporaryDir a;
        QTemporaryDir b;
        QVERIFY(writeFile(a.filePath("Intro.mp4"), "a"));
        QVERIFY(writeFile(b.filePath("intro.mp4"), "b"));

        const auto found = filesNamed({a.path(), b.path()}, {"Intro.mp4", "intro.mp4"});
        QStringList both{a.filePath("Intro.mp4"), b.filePath("intro.mp4")};
        both.sort();
        QCOMPARE(found.value(fileNameKey("Intro.mp4")), both);
        QCOMPARE(found.value(fileNameKey("intro.mp4")), both);
    }

    // The search keeps every match in a fixed order for the content check to choose from. A
    // folder given twice, or nested inside another given folder, doesn't list a file twice.
    void everyFileWithTheNameIsListedOnce()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("b/Cross.png"), "b"));
        QVERIFY(writeFile(dir.filePath("a/Cross.png"), "a"));

        const auto found = filesNamed({dir.path(), dir.filePath("a"), dir.path()}, {"Cross.png"});
        QCOMPARE(found.value(fileNameKey("Cross.png")), (QStringList{dir.filePath("a/Cross.png"), dir.filePath("b/Cross.png")}));
    }

    // The search skips links because a link can point anywhere, even back up into the folder
    // being walked. It skips hidden folders because they belong to the system and to apps.
    void linksAndHiddenFoldersAreNotSearched()
    {
        QTemporaryDir dir;
        QTemporaryDir elsewhere;
        QVERIFY(writeFile(elsewhere.filePath("Cross.png"), "x"));
        QVERIFY(writeFile(dir.filePath(".cache/Cross.png"), "x"));
        QVERIFY(QFile::link(elsewhere.path(), dir.filePath("linked")));
        QVERIFY(QFile::link(elsewhere.filePath("Cross.png"), dir.filePath("Cross.png")));

        const auto found = filesNamed({dir.path()}, {"Cross.png"});
        QVERIFY2(found.isEmpty(), qPrintable(found.value(fileNameKey("Cross.png")).join(", ")));
    }

    void aMissingFolderIsPassedOver()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "x"));
        const auto found = filesNamed({dir.filePath("gone"), dir.path()}, {"Cross.png"});
        QCOMPARE(found.value(fileNameKey("Cross.png")).size(), 1);
    }

    // An unmounted share, or a folder that was deleted or can't be read, is named in the report
    // rather than taken as having no such file.
    void unreachableFoldersAreListed()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("file.txt"), "x"));
        QCOMPARE(unreachableFolders({dir.filePath("gone"), dir.path(), dir.filePath("file.txt")}),
                 (QStringList{dir.filePath("gone"), dir.filePath("file.txt")}));
    }

    void aStoppedWalkFindsNothing()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "x"));
        const std::atomic_bool stop = true;
        QVERIFY(filesNamed({dir.path()}, {"Cross.png"}, &stop).isEmpty());
    }

    // Only a file identical to the imported one may replace the library's copy, because the
    // library stores each file under its content's hash.
    void onlyAFileWithTheImportedContentIsCopied()
    {
        QTemporaryDir dir;
        QTemporaryDir media;
        QVERIFY(writeFile(dir.filePath("a/Cross.png"), "another picture"));
        QVERIFY(writeFile(dir.filePath("b/Cross.png"), "the cross"));

        const FoundCopy found = copyFirstMatching({dir.filePath("a/Cross.png"), dir.filePath("b/Cross.png")},
                                                  sha256("the cross"), media.path(), 1024);
        QVERIFY(found.ok());
        QCOMPARE(found.source, dir.filePath("b/Cross.png"));
        QFile copy(found.partial);
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray("the cross"));
        QCOMPARE(partials(media.path()).size(), 1);   // the other's copy is gone
        QCOMPARE(found.skipped.size(), 1);
        QVERIFY2(found.skipped[0].contains("a/Cross.png") && found.skipped[0].contains("not the file that was imported"),
                 qPrintable(found.skipped[0]));
    }

    void noMatchLeavesNoCopyAndSaysWhy()
    {
        QTemporaryDir dir;
        QTemporaryDir media;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "another picture"));

        const FoundCopy found = copyFirstMatching({dir.filePath("Cross.png")}, sha256("the cross"), media.path(), 1024);
        QVERIFY(!found.ok());
        QVERIFY(!found.failed());
        QVERIFY(partials(media.path()).isEmpty());
        QCOMPARE(found.skipped.size(), 1);
    }

    // A file that may be the one but couldn't be copied (too large, unreadable, a full disk) is
    // a failure with its reason, not a miss: it may work once that's fixed.
    void aFileThatCantBeCopiedIsAFailureNotAMiss()
    {
        QTemporaryDir dir;
        QTemporaryDir media;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "another picture"));
        QVERIFY(writeFile(dir.filePath("Big/Cross.png"), QByteArray(2048, 'x')));

        const FoundCopy found = copyFirstMatching({dir.filePath("Big/Cross.png"), dir.filePath("Cross.png")},
                                                  sha256("the cross"), media.path(), 1024);
        QVERIFY(!found.ok());
        QVERIFY(found.failed());
        QCOMPARE(found.source, dir.filePath("Big/Cross.png"));
        QVERIFY2(found.error.contains("too large"), qPrintable(found.error));
        QCOMPARE(found.skipped, QStringList{dir.filePath("Cross.png") + ": not the file that was imported"});
        QVERIFY(partials(media.path()).isEmpty());
    }

    void aFileThatCouldntBeCopiedIsPassedOverWhenAnotherMatches()
    {
        QTemporaryDir dir;
        QTemporaryDir media;
        QVERIFY(writeFile(dir.filePath("Big/Cross.png"), QByteArray(2048, 'x')));
        QVERIFY(writeFile(dir.filePath("Cross.png"), "the cross"));

        const FoundCopy found = copyFirstMatching({dir.filePath("Big/Cross.png"), dir.filePath("Cross.png")},
                                                  sha256("the cross"), media.path(), 1024);
        QVERIFY(found.ok());
        QVERIFY(found.error.isEmpty());
        QCOMPARE(found.skipped.size(), 1);
        QVERIFY2(found.skipped[0].contains("too large"), qPrintable(found.skipped[0]));
    }

    void aStoppedCopyLeavesNothing()
    {
        QTemporaryDir dir;
        QTemporaryDir media;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "the cross"));
        const std::atomic_bool stop = true;
        const FoundCopy found = copyFirstMatching({dir.filePath("Cross.png")}, sha256("the cross"), media.path(), 1024, &stop);
        QVERIFY(found.cancelled);
        QVERIFY(!found.ok());
        QVERIFY(partials(media.path()).isEmpty());
    }

    void theReportSaysWhatBecameOfEachFile_data()
    {
        using R = SearchOutcome::Result;
        QTest::addColumn<QList<SearchOutcome>>("outcomes");
        QTest::addColumn<QStringList>("unreachable");
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("details");
        const SearchOutcome cross{"Cross.png", R::Restored, "/Media/Cross.png", {}, {}};
        const SearchOutcome dawn{"Dawn.mp4", R::Restored, "/Media/Dawn.mp4", {}, {}};
        const SearchOutcome sunrise{"Sunrise.png", R::NotFound, {}, {}, {"/Old/Sunrise.png: not the file that was imported"}};
        const SearchOutcome lake{"Lake.mp4", R::NotFound, {}, {}, {}};
        const SearchOutcome hymn{"Hymn.png", R::Failed, "/Media/Hymn.png", "the disk is full", {}};

        QTest::newRow("nothing missing") << QList<SearchOutcome>{} << QStringList{} << "No media is missing." << "";
        QTest::newRow("one restored") << QList{cross} << QStringList{} << "Restored 1 missing file from the search folders."
                                      << "Cross.png: restored from /Media/Cross.png";
        QTest::newRow("some of each")
            << QList{cross, sunrise, dawn} << QStringList{}
            << "Restored 2 missing files from the search folders; 1 missing file wasn't in them."
            << "Cross.png: restored from /Media/Cross.png\nSunrise.png: not found\n"
               "    /Old/Sunrise.png: not the file that was imported\nDawn.mp4: restored from /Media/Dawn.mp4";
        QTest::newRow("none found") << QList{sunrise, lake} << QStringList{} << "2 missing files weren't in the search folders."
                                    << "Sunrise.png: not found\n    /Old/Sunrise.png: not the file that was imported\n"
                                       "Lake.mp4: not found";
        QTest::newRow("not put back") << QList{hymn} << QStringList{} << "1 missing file couldn't be put back."
                                      << "Hymn.png: found at /Media/Hymn.png, but it couldn't be put back: the disk is full";
        QTest::newRow("restored and not put back")
            << QList{cross, hymn} << QStringList{}
            << "Restored 1 missing file from the search folders; 1 missing file couldn't be put back."
            << "Cross.png: restored from /Media/Cross.png\n"
               "Hymn.png: found at /Media/Hymn.png, but it couldn't be put back: the disk is full";
        QTest::newRow("a folder unreachable")
            << QList{lake} << QStringList{"/Volumes/Media", "/Volumes/Old"}
            << "1 missing file wasn't in the search folders; 2 search folders weren't reachable."
            << "/Volumes/Media: not reachable\n/Volumes/Old: not reachable\nLake.mp4: not found";
    }
    void theReportSaysWhatBecameOfEachFile()
    {
        QFETCH(QList<SearchOutcome>, outcomes);
        QFETCH(QStringList, unreachable);
        QFETCH(QString, line);
        QFETCH(QString, details);
        const SearchReport report = reportFor(outcomes, unreachable);
        QCOMPARE(report.line, line);
        QCOMPARE(report.details, details);
    }
};

QTEST_GUILESS_MAIN(MediaSearchTest)
#include "tst_mediasearch.moc"
