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

// Looking in the operator's search folders for a library file that went missing (#421).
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
        QCOMPARE(found.value("Sunrise.mp4"), QStringList{dir.filePath("Backgrounds/Easter/SUNRISE.MP4")});
        QCOMPARE(found.size(), 1);
    }

    // macOS may give a name decomposed (e + combining accent) where the library kept it composed.
    void aNameMatchesWhicheverWayItsAccentsAreWritten()
    {
        QTemporaryDir dir;
        const QString decomposed = QStringLiteral("Création.png");
        const QString composed = QStringLiteral("Création.png");
        QVERIFY(writeFile(dir.filePath(decomposed), "a"));

        const auto found = filesNamed({dir.path()}, {composed});
        QCOMPARE(found.value(composed).size(), 1);
    }

    // Every match is kept, in a fixed order, for the content check to choose from; a folder
    // given twice, or inside another given folder, doesn't list a file twice.
    void everyFileWithTheNameIsListedOnce()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("b/Cross.png"), "b"));
        QVERIFY(writeFile(dir.filePath("a/Cross.png"), "a"));

        const auto found = filesNamed({dir.path(), dir.filePath("a"), dir.path()}, {"Cross.png"});
        QCOMPARE(found.value("Cross.png"), (QStringList{dir.filePath("a/Cross.png"), dir.filePath("b/Cross.png")}));
    }

    // A link could lead anywhere, even back up into the folder being walked; hidden folders
    // are the system's and apps' own.
    void linksAndHiddenFoldersAreNotSearched()
    {
        QTemporaryDir dir;
        QTemporaryDir elsewhere;
        QVERIFY(writeFile(elsewhere.filePath("Cross.png"), "x"));
        QVERIFY(writeFile(dir.filePath(".cache/Cross.png"), "x"));
        QVERIFY(QFile::link(elsewhere.path(), dir.filePath("linked")));
        QVERIFY(QFile::link(elsewhere.filePath("Cross.png"), dir.filePath("Cross.png")));

        const auto found = filesNamed({dir.path()}, {"Cross.png"});
        QVERIFY2(found.isEmpty(), qPrintable(found.value("Cross.png").join(", ")));
    }

    void aMissingFolderIsPassedOver()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "x"));
        const auto found = filesNamed({dir.filePath("gone"), dir.path()}, {"Cross.png"});
        QCOMPARE(found.value("Cross.png").size(), 1);
    }

    void aStoppedWalkFindsNothing()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("Cross.png"), "x"));
        const std::atomic_bool stop = true;
        QVERIFY(filesNamed({dir.path()}, {"Cross.png"}, &stop).isEmpty());
    }

    // Only the file that is what was imported may take the library's place for it: the library
    // keeps a file under its content's hash.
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
        QVERIFY(writeFile(dir.filePath("Big/Cross.png"), QByteArray(2048, 'x')));

        const FoundCopy found = copyFirstMatching({dir.filePath("Big/Cross.png"), dir.filePath("Cross.png")},
                                                  sha256("the cross"), media.path(), 1024);
        QVERIFY(!found.ok());
        QVERIFY(found.partial.isEmpty());
        QVERIFY(partials(media.path()).isEmpty());
        QCOMPARE(found.skipped.size(), 2);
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
};

QTEST_GUILESS_MAIN(MediaSearchTest)
#include "tst_mediasearch.moc"
