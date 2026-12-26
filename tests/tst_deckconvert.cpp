#include "deck/deckconvert.h"
#include "deck/slidemacro.h"
#include "deck/zipreader.h"
#include "fakesoffice.h"
#include "syntheticdeck.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <chrono>
#include <thread>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

using namespace visualis;

namespace {

using fakesoffice::self;

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

const ImageOptions kImageOptions{QSize(1920, 1080), 3};

} // namespace

// How a retry test protects its source deck.
enum class Lock { None, ReadOnly, Locked };
Q_DECLARE_METATYPE(Lock)
Q_DECLARE_METATYPE(visualis::DeckFailure)

// Tests the first step of turning a deck into slides (#343): LibreOffice draws them.
class DeckConvertTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_deck;
    QString m_work;
    QString m_log;

    void fake(const QByteArray &mode)
    {
        qputenv(fakesoffice::kMode, mode);
    }

    QStringList logged() const
    {
        QFile file(m_log);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
    }

    // Bytes that don't compress, like video.
    static QByteArray noise(qsizetype size)
    {
        QByteArray bytes;
        bytes.reserve(size);
        for (quint32 x = 1; bytes.size() < size;) {
            x = x * 1103515245 + 12345;
            bytes += char(x >> 16);
        }
        return bytes;
    }

    // Finder's "Locked" (UF_IMMUTABLE). Always unlocked off macOS.
    static bool setLocked(const QString &path, bool locked)
    {
#ifdef Q_OS_DARWIN
        struct stat info {};
        const QByteArray name = QFile::encodeName(path);
        if (::stat(name.constData(), &info) != 0)
            return false;
        return ::chflags(name.constData(), locked ? info.st_flags | UF_IMMUTABLE : info.st_flags & ~UF_IMMUTABLE) == 0;
#else
        Q_UNUSED(path)
        return !locked;
#endif
    }

    static bool isLocked(const QString &path)
    {
#ifdef Q_OS_DARWIN
        struct stat info {};
        return ::stat(QFile::encodeName(path).constData(), &info) == 0 && (info.st_flags & UF_IMMUTABLE);
#else
        Q_UNUSED(path)
        return false;
#endif
    }

    // The deck the last fake LibreOffice run was told to draw.
    QString drawnDeck() const
    {
        return fakesoffice::inputFile(logged().first(logged().size() - 1));   // the last line is FONTCONFIG_FILE
    }

    // The --convert-to format, or "macro", of each fake LibreOffice run, once kRuns is set.
    QStringList runs() const
    {
        QFile file(m_dir.filePath("runs.log"));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
    }

    // Makes the fake soffice draw `slides` slides. Each file holds its slide's number.
    void fakeSlides(int slides)
    {
        const QString folder = m_dir.filePath("images");
        QVERIFY(QDir().mkpath(folder));
        for (int i = 1; i <= slides; ++i)
            writeFile(folder + QString("/slide%1.png").arg(i), QByteArray::number(i));
        qputenv(fakesoffice::kImages, QFile::encodeName(folder));
    }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QDir(m_dir.path()).removeRecursively();
        QDir().mkpath(m_dir.filePath("source"));
        QDir().mkpath(m_dir.filePath("work"));
        m_deck = m_dir.filePath("source/My Sermon (final).pptx");
        writeFile(m_deck, "PK synthetic deck");
        m_work = m_dir.filePath("work");
        m_log = m_dir.filePath("soffice.log");
        qputenv(fakesoffice::kLog, QFile::encodeName(m_log));
        fake("convert");
        fakeSlides(1);
    }

    void cleanup()
    {
        // Unlock everything a locked row left, including a copier's temp files, so init can
        // remove it and no locked folder stays in the temp folder.
        for (QDirIterator it(m_dir.path(), QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories); it.hasNext();)
            setLocked(it.next(), false);
        qunsetenv(fakesoffice::kPptx);
        qunsetenv(fakesoffice::kRuns);
        qunsetenv(fakesoffice::kImages);
    }

    void cleanupTestCase()
    {
        qunsetenv(fakesoffice::kMode);
    }

    void deckFilesAreRecognisedByExtension_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("deck");
        QTest::newRow("pptx") << "Sermon.pptx" << true;
        QTest::newRow("upper case") << "SERMON.PPTX" << true;
        QTest::newRow("ppt") << "old.ppt" << true;
        QTest::newRow("pptm") << "macros.pptm" << true;
        QTest::newRow("ppsx") << "show.ppsx" << true;
        QTest::newRow("pps") << "show.pps" << true;
        QTest::newRow("keynote") << "talk.key" << true;
        QTest::newRow("odp") << "talk.odp" << true;
        QTest::newRow("pdf") << "talk.pdf" << false;
        QTest::newRow("docx") << "notes.docx" << false;
        QTest::newRow("no extension") << "pptx" << false;
    }

    void deckFilesAreRecognisedByExtension()
    {
        QFETCH(QString, name);
        QFETCH(bool, deck);
        QCOMPARE(isDeckFile(name), deck);
    }

    // A PDF needs no converter (#344).
    void pdfFilesAreRecognisedByExtension()
    {
        QVERIFY(isPdfFile("Sermon.pdf"));
        QVERIFY(isPdfFile("/slides/SERMON.PDF"));
        QVERIFY(!isPdfFile("Sermon.pptx"));
        QVERIFY(!isPdfFile("pdf"));
        QVERIFY(!isPdfFile("Sermon.pdf.key"));
    }

    // A presentation item is made from a deck or a PDF.
    void presentationFilesAreDecksAndPdfs()
    {
        QVERIFY(isPresentationFile("Sermon.pptx"));
        QVERIFY(isPresentationFile("talk.KEY"));
        QVERIFY(isPresentationFile("Announcements.pdf"));
        QVERIFY(!isPresentationFile("notes.docx"));
        QVERIFY(!isPresentationFile("Sermon.mp4"));
        QVERIFY(presentationExtensions().contains("pdf"));
        QVERIFY(presentationExtensions().contains("odp"));
    }

    // A folder is a folder of slide images (#515) unless it's named like a deck or PDF. Keynote
    // can save a deck as a package, which is a folder named like Sermon.key.
    void theKindOfAPresentationSourceComesFromItsNameAndWhetherItsAFolder()
    {
        QCOMPARE(deckKindOf("/decks/Sermon.pptx", false), DeckKind::Deck);
        QCOMPARE(deckKindOf("/decks/Sermon.KEY", false), DeckKind::Deck);
        QCOMPARE(deckKindOf("/decks/Announcements.pdf", false), DeckKind::Pdf);
        QCOMPARE(deckKindOf("/decks/Sermon slides", true), DeckKind::SlideImages);
        QCOMPARE(deckKindOf("/decks/Easter 2027.final", true), DeckKind::SlideImages);
        QCOMPARE(deckKindOf("/decks/Sermon.key", true), DeckKind::None);
        QCOMPARE(deckKindOf("/decks/Easter.pdf", true), DeckKind::None);
        QCOMPARE(deckKindOf("/decks/Sermon.mp4", false), DeckKind::None);
        QCOMPARE(deckKindOf("/decks/Sermon slides", false), DeckKind::None);
    }

    // #484 asks for PowerPoint decks; Keynote and OpenDocument decks aren't checked.
    void onlyPowerPointDecksHaveTheirFontsChecked()
    {
        for (const QString &deck : {"a.pptx", "a.PPTM", "a.ppsx", "a.ppt", "a.pps"})
            QVERIFY2(fontsAreChecked(deck), qPrintable(deck));
        for (const QString &deck : {"a.key", "a.odp", "a.pdf"})
            QVERIFY2(!fontsAreChecked(deck), qPrintable(deck));
    }

    // Spike P4, Findings 1 and 2. Headless LibreOffice on macOS finds only its own fonts unless
    // fontconfig says where the Mac's fonts are. A missing font should fall back to a plain sans.
    void theFontsConfigListsTheMacsFontFoldersAndLibreOfficesOwn()
    {
        const QString config = QString::fromUtf8(
            libreOfficeFontsConfig("/Applications/LibreOffice.app/Contents/MacOS/soffice", "/Users/a&b/Caches/fontconfig"));
        QVERIFY(config.contains("<dir>/System/Library/Fonts</dir>"));
        QVERIFY(config.contains("<dir>/Library/Fonts</dir>"));
        QVERIFY(config.contains("<dir>" + QDir::homePath() + "/Library/Fonts</dir>"));
        QVERIFY(config.contains("<dir>/Applications/LibreOffice.app/Contents/Resources/fonts</dir>"));
        QVERIFY(config.contains("<string>Helvetica Neue</string>"));
        QVERIFY(config.contains("<cachedir>/Users/a&amp;b/Caches/fontconfig</cachedir>"));
    }

    // The installed-fonts scan reads the same folders, so the missing-fonts warning checks
    // against the fonts LibreOffice uses (#484).
    void theFontsConfigListsTheFontFolders()
    {
        const QString soffice = "/Applications/LibreOffice.app/Contents/MacOS/soffice";
        const QStringList folders = libreOfficeFontFolders(soffice);
        QCOMPARE(folders, (QStringList{"/System/Library/Fonts", "/Library/Fonts", QDir::homePath() + "/Library/Fonts",
                                       "/Applications/LibreOffice.app/Contents/Resources/fonts"}));
        const QString config = QString::fromUtf8(libreOfficeFontsConfig(soffice, "/cache"));
        for (const QString &folder : folders)
            QVERIFY2(config.contains("<dir>" + folder + "</dir>"), qPrintable(folder));
    }

    // Spike P4, Finding 5, matching fonts-with-deck-fonts.conf from the spike. LibreOffice asks
    // fontconfig for "Open Sans Semibold", and the rule maps that to Open Sans's SemiBold face.
    // Fontconfig ranks the style name above weight and slant. So LibreOffice gets the face the
    // check found, even where CoreText's weight is wrong, as when it puts Open Sans ExtraBold at black.
    void theFontsConfigMapsAFamilyAndStyleNameToItsFace()
    {
        const QString config = QString::fromUtf8(libreOfficeFontsConfig(
            "/Applications/LibreOffice.app/Contents/MacOS/soffice", "/cache",
            {{"Open Sans Semibold", {"Open Sans", "SemiBold", 600, false}},
             {"Bodoni & Co Bold Italic", {"Bodoni & Co", "Bold Italic", 700, true}}}));
        QVERIFY2(config.contains(R"(<match target="pattern"><test name="family"><string>Open Sans Semibold</string></test>)"
                                 R"(<edit name="family" mode="assign" binding="strong"><string>Open Sans</string></edit>)"
                                 R"(<edit name="style" mode="assign" binding="strong"><string>SemiBold</string></edit>)"
                                 R"(<edit name="weight" mode="assign" binding="strong"><const>semibold</const></edit></match>)"),
                 qPrintable(config));
        QVERIFY2(config.contains(R"(<test name="family"><string>Bodoni &amp; Co Bold Italic</string></test>)"
                                 R"(<edit name="family" mode="assign" binding="strong"><string>Bodoni &amp; Co</string></edit>)"
                                 R"(<edit name="style" mode="assign" binding="strong"><string>Bold Italic</string></edit>)"
                                 R"(<edit name="weight" mode="assign" binding="strong"><const>bold</const></edit>)"
                                 R"(<edit name="slant" mode="assign" binding="strong"><const>italic</const></edit></match>)"),
                 qPrintable(config));
        // Before the fallback, which only applies when nothing else matched.
        QVERIFY(config.indexOf("Open Sans Semibold") < config.indexOf("Helvetica Neue"));
    }

    // Homebrew puts a link to soffice on PATH, which the converter search may find (#342).
    void theFontsConfigFollowsALinkToLibreOffice()
    {
        const QString bundle = m_dir.filePath("LibreOffice.app");
        QVERIFY(QDir().mkpath(bundle + "/Contents/MacOS"));
        writeFile(bundle + "/Contents/MacOS/soffice", "");
        QVERIFY(QDir().mkpath(m_dir.filePath("bin")));
        QVERIFY(QFile::link(bundle + "/Contents/MacOS/soffice", m_dir.filePath("bin/soffice")));
        const QString config = QString::fromUtf8(libreOfficeFontsConfig(m_dir.filePath("bin/soffice"), "/cache"));
        const QString fonts = QFileInfo(bundle).canonicalFilePath() + "/Contents/Resources/fonts";
        QVERIFY2(config.contains("<dir>" + fonts + "</dir>"), qPrintable(config));
    }

    void theSlidesAreDrawnInTheWorkFolder()
    {
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.images.size(), 1);
        QVERIFY(drawn.images[0].startsWith(m_work + '/'));
        QVERIFY(QFile::exists(drawn.images[0]));

        const QStringList args = logged();
        QVERIFY(args.contains("--headless"));
        // LibreOffice reads a copy. It never leaves a lock file beside the pastor's deck, and
        // it can't read a half-written deck when the pastor saves again mid-conversion.
        QCOMPARE(drawnDeck(), QFileInfo(m_work + "/deck.pptx").canonicalFilePath());
        QCOMPARE(QDir(m_dir.filePath("source")).entryList(QDir::Files | QDir::Hidden), QStringList{"My Sermon (final).pptx"});
    }

    // Each conversion uses its own profile, so it never collides with a LibreOffice the operator
    // has open or with a profile that a killed conversion left locked (#342 review).
    void libreOfficeRunsWithItsOwnProfileInTheWorkFolder()
    {
        QVERIFY(convertToImages(self(), m_deck, m_work, {}, kImageOptions).ok());
        const QStringList profile = logged().filter("-env:UserInstallation=");
        QCOMPARE(profile.size(), 1);
        const QUrl url(profile.first().section('=', 1));
        QVERIFY2(url.isLocalFile() && url.toLocalFile().startsWith(m_work + '/'), qPrintable(profile.first()));
    }

    void onMacOSLibreOfficeIsPointedAtTheFontsConfig()
    {
#ifndef Q_OS_MACOS
        QSKIP("fontconfig finds the system's fonts by itself on Linux, and isn't used on Windows");
#else
        QVERIFY(convertToImages(self(), m_deck, m_work, {.fontCacheFolder = m_dir.filePath("cache")}, kImageOptions).ok());
        const QString config = logged().constLast().section('=', 1);
        QVERIFY2(config.startsWith(m_work + '/'), qPrintable(config));
        QFile file(config);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), libreOfficeFontsConfig(self(), m_dir.filePath("cache")));
#endif
    }

    void aFileThatIsntADeckIsRefusedWithoutRunningLibreOffice()
    {
        const QString notes = m_dir.filePath("source/notes.txt");
        writeFile(notes, "text");
        const ImageConversion drawn = convertToImages(self(), notes, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::NotADeck);
        QVERIFY2(drawn.error.contains("notes.txt"), qPrintable(drawn.error));
        QVERIFY(!QFile::exists(m_log));
    }

    void aDeckThatCantBeReadIsReported()
    {
        const ImageConversion drawn = convertToImages(self(), m_dir.filePath("source/gone.pptx"), m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::Unreadable);
        QVERIFY2(drawn.error.contains("gone.pptx"), qPrintable(drawn.error));
        QVERIFY(!QFile::exists(m_log));
    }

    // Reading a FIFO would block until something writes to it, and the read couldn't be cancelled (#115).
    void aDeckThatIsntARegularFileIsRefused()
    {
#ifdef Q_OS_WIN
        QSKIP("no FIFOs on Windows");
#else
        const QString fifo = m_dir.filePath("source/pipe.pptx");
        QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        const ImageConversion drawn = convertToImages(self(), fifo, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::Unreadable);
        QVERIFY2(drawn.error.contains("pipe.pptx"), qPrintable(drawn.error));
        QVERIFY(!QFile::exists(m_log));
#endif
    }

    // LibreOffice exits with 0 when it can't load the file, so the macro's report is the only sign.
    void aDeckLibreOfficeCantOpenIsReportedAsUnreadable()
    {
        qunsetenv(fakesoffice::kImages);   // so the fake reports that it couldn't open the deck
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::Unreadable);
        QVERIFY2(drawn.error.contains("My Sermon (final).pptx"), qPrintable(drawn.error));
    }

    void anErrorFromLibreOfficeIsReported()
    {
        fake("fail");
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::ConverterFailed);
        QVERIFY2(drawn.error.contains("could not be loaded"), qPrintable(drawn.error));
    }

    void aCrashIsReported()
    {
        fake("crash");
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::ConverterFailed);
        QVERIFY2(drawn.error.contains("crashed"), qPrintable(drawn.error));
    }

    void aConverterThatWontStartIsReported()
    {
        const ImageConversion drawn = convertToImages("/nonexistent/soffice", m_deck, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::ConverterFailed);
    }

    void aHungConverterIsStoppedAfterTheTimeout()
    {
        fake("hang");
        QElapsedTimer t;
        t.start();
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {.timeoutMs = 500}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::TimedOut);
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
    }

    // The work copy is the deck byte for byte, across the steps it's copied in.
    void aLargeDeckIsCopiedWhole()
    {
        QVERIFY(syntheticdeck::write(m_deck, {{"ppt/media/video.mp4", noise(3 * 1024 * 1024)}}, false));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QFile deck(m_deck);
        QFile copy(m_work + "/deck.pptx");
        QVERIFY(deck.open(QIODevice::ReadOnly) && copy.open(QIODevice::ReadOnly));
        QVERIFY(copy.readAll() == deck.readAll());
    }

    // A deck with video can take seconds to copy, so a cancel stops the copy too.
    void cancellingStopsTheCopy()
    {
        QVERIFY(syntheticdeck::write(m_deck, {{"ppt/media/video.mp4", noise(3 * 1024 * 1024)}}, false));
        const std::atomic_bool cancel = true;
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions, &cancel);
        QCOMPARE(drawn.failure, DeckFailure::Cancelled);
        QVERIFY(QFileInfo(m_work + "/deck.pptx").size() < QFileInfo(m_deck).size());
    }

    void cancellingStopsTheConversion()
    {
        fake("hang");
        std::atomic_bool cancel = false;
        std::thread canceller([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            cancel = true;
        });
        QElapsedTimer t;
        t.start();
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions, &cancel);
        canceller.join();
        QCOMPARE(drawn.failure, DeckFailure::Cancelled);
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
    }

    // #484: the operator learns which fonts LibreOffice replaced before the service.
    void theFontsADeckUsesThatArentInstalledAreReported()
    {
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::oneSlide({"Arial", "Open Sans Semibold", "No Such Font"})));
        const ConvertOptions options{.fontCacheFolder = m_dir.filePath("cache"),
                                 .installedFonts = {{"Arial", "Regular", 400, false}, {"Open Sans", "SemiBold", 600, false}}};
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, options, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        // The synthetic theme's fonts aren't installed either, but no slide names them.
        QCOMPARE(drawn.fonts.missing, QStringList{"No Such Font"});
        QVERIFY2(drawn.fonts.error.isEmpty(), qPrintable(drawn.fonts.error));
#ifdef Q_OS_MACOS
        // LibreOffice draws "Open Sans Semibold" with the face the check found.
        QFile config(logged().constLast().section('=', 1));
        QVERIFY(config.open(QIODevice::ReadOnly));
        QCOMPARE(config.readAll(), libreOfficeFontsConfig(self(), m_dir.filePath("cache"), checkFonts({"Open Sans Semibold"}, options.installedFonts).rules));
#endif
    }

    // Spike P4, Finding 6: LibreOffice converts an old .ppt to .pptx, whose fonts the check can read.
    void anOldPptsFontsAreReadFromThePptxLibreOfficeMakes()
    {
        const QString ppt = m_dir.filePath("source/Old Sermon.ppt");
        writeFile(ppt, "binary PowerPoint");
        const QString pptx = m_dir.filePath("converted.pptx");
        QVERIFY(syntheticdeck::write(pptx, syntheticdeck::oneSlide({"League Gothic"})));
        qputenv(fakesoffice::kPptx, QFile::encodeName(pptx));
        const ImageConversion drawn = convertToImages(self(), ppt, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.fonts.missing, QStringList{"League Gothic"});
        // LibreOffice still draws the slides from the .ppt itself, as in the spike.
        QCOMPARE(drawnDeck(), QFileInfo(m_work + "/deck.ppt").canonicalFilePath());
    }

    // #518: only LibreOffice 26.8.3 was tested drawing embedded fonts (spike #516), so 26.8 is
    // the first version trusted to draw them. An unknown version isn't trusted.
    void libreOffice268AndLaterDrawEmbeddedFonts_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("draws");
        QTest::newRow("26.8.3.1") << "26.8.3.1" << true;
        QTest::newRow("26.8") << "26.8" << true;
        QTest::newRow("26.10") << "26.10.0.1" << true;
        QTest::newRow("27.2") << "27.2.1.2" << true;
        QTest::newRow("26.2") << "26.2.4.2" << false;
        QTest::newRow("25.8") << "25.8.4.2" << false;
        QTest::newRow("7.6") << "7.6.4.1" << false;
        QTest::newRow("no minor") << "26" << false;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("not a version") << "unknown" << false;
    }

    void libreOffice268AndLaterDrawEmbeddedFonts()
    {
        QFETCH(QString, version);
        QFETCH(bool, draws);
        QCOMPARE(drawsEmbeddedFonts(version), draws);
    }

    void aFontTheDeckEmbedsIsntReportedMissing_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<QStringList>("missing");
        QTest::newRow("LibreOffice 26.8") << "26.8.3.1" << QStringList{"No Such Font"};
        QTest::newRow("an older LibreOffice") << "25.8.4.2" << QStringList{"Lobster", "No Such Font"};
        QTest::newRow("an unknown version") << "" << QStringList{"Lobster", "No Such Font"};
    }

    void aFontTheDeckEmbedsIsntReportedMissing()
    {
        QFETCH(QString, version);
        QFETCH(QStringList, missing);
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({"Lobster", "No Such Font"}),
                                                                              {{"Lobster", {{"regular", syntheticdeck::eot("Lobster", "Lobster")}}}})));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {.libreOfficeVersion = version}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.fonts.missing, missing);
    }

    // LibreOffice draws the slides of a .ppt from the .ppt, not from the .pptx it makes of it, so
    // the .pptx's embedded fonts say nothing about what the slides show.
    void anOldPptsEmbeddedFontsStillCountAsMissing()
    {
        const QString ppt = m_dir.filePath("source/Old Sermon.ppt");
        writeFile(ppt, "binary PowerPoint");
        const QString pptx = m_dir.filePath("converted.pptx");
        QVERIFY(syntheticdeck::write(pptx, syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({"Lobster"}),
                                                                            {{"Lobster", {{"regular", syntheticdeck::eot("Lobster", "Lobster")}}}})));
        qputenv(fakesoffice::kPptx, QFile::encodeName(pptx));
        const ImageConversion drawn = convertToImages(self(), ppt, m_work, {.libreOfficeVersion = "26.8.3.1"}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.fonts.missing, QStringList{"Lobster"});
    }

    // #518: a broken embedded font makes LibreOffice abort (spike #516), which would lose the
    // deck. The import converts it once more without the embedded fonts, and says so.
    void aDeckWhoseEmbeddedFontsCrashLibreOfficeIsConvertedWithoutThem_data()
    {
        QTest::addColumn<QByteArray>("mode");
        QTest::addColumn<QString>("flag");
        QTest::addColumn<QString>("version");
        QTest::addColumn<Lock>("lock");
        const QString flag = "embedTrueTypeFonts=\"1\"";
        QTest::newRow("crash") << QByteArray("crash-on-embedded-fonts") << flag << "26.8.3.1" << Lock::None;
        QTest::newRow("exit code") << QByteArray("fail-on-embedded-fonts") << flag << "26.8.3.1" << Lock::None;
        QTest::newRow("single quotes and true") << QByteArray("crash-on-embedded-fonts") << "embedTrueTypeFonts = 'true'"
                                                << "26.8.3.1" << Lock::None;
        // Only 26.8.3 was tested (spike #516). An older version may decode the fonts too, so it
        // gets the retry, and the warning doesn't claim the fonts caused the failure.
        QTest::newRow("an older LibreOffice") << QByteArray("crash-on-embedded-fonts") << flag << "7.6.4.1" << Lock::None;
        // A copy that kept a read-only deck's mode couldn't be rewritten for the retry.
        QTest::newRow("a read-only deck") << QByteArray("crash-on-embedded-fonts") << flag << "26.8.3.1" << Lock::ReadOnly;
#ifdef Q_OS_DARWIN
        // Finder's "Locked" sets UF_IMMUTABLE. A copy that kept it couldn't be finished.
        QTest::newRow("a locked deck") << QByteArray("crash-on-embedded-fonts") << flag << "26.8.3.1" << Lock::Locked;
#endif
    }

    void aDeckWhoseEmbeddedFontsCrashLibreOfficeIsConvertedWithoutThem()
    {
        QFETCH(QByteArray, mode);
        QFETCH(QString, flag);
        QFETCH(QString, version);
        QFETCH(Lock, lock);
        fake(mode);
        // Lobster is a good EOT and Pacifico a broken one. Without the embedded fonts neither is
        // drawn, so the check after the retry reports both.
        const auto parts = syntheticdeck::withEmbeddedFonts(
            syntheticdeck::oneSlide({"Lobster", "Pacifico"}),
            {{"Lobster", {{"regular", syntheticdeck::eot("Lobster", "Lobster")}}},
             {"Pacifico", {{"regular", syntheticdeck::eot("Pacifico", "Pacifico", syntheticdeck::kEotMtx)}}}},
            "saveSubsetFonts=\"1\" " + flag);
        QVERIFY(syntheticdeck::write(m_deck, parts, false));
        if (lock == Lock::ReadOnly)
            QVERIFY(QFile::setPermissions(m_deck, QFileDevice::ReadOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));
        if (lock == Lock::Locked)
            QVERIFY(setLocked(m_deck, true));
        const QFileDevice::Permissions permissions = QFile::permissions(m_deck);
        qputenv(fakesoffice::kRuns, QFile::encodeName(m_dir.filePath("runs.log")));
        QFile original(m_deck);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray deckBytes = original.readAll();

        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {.libreOfficeVersion = version}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.images.size(), 1);
        QCOMPARE(drawn.fonts.warning, QString("LibreOffice couldn't convert the deck with its embedded fonts, so Visualis "
                                            "converted it without them."));
        QCOMPARE(drawn.fonts.missing, (QStringList{"Lobster", "Pacifico"}));
        QCOMPARE(runs(), (QStringList{"macro", "macro"}));
        QVERIFY(original.seek(0));
        QCOMPARE(original.readAll(), deckBytes);   // the user's file is never changed
        QCOMPARE(QFile::permissions(m_deck), permissions);
        QCOMPARE(isLocked(m_deck), lock == Lock::Locked);
        // The copy keeps the list and its other settings. LibreOffice ignores the list without the
        // flag.
        const QByteArray presentation = ZipReader(m_work + "/deck.pptx").read("ppt/presentation.xml", 100000);
        QVERIFY2(!presentation.contains("embedTrueTypeFonts"), presentation.constData());
        QVERIFY2(presentation.contains("saveSubsetFonts=\"1\"") && presentation.contains("<p:embeddedFontLst>"),
                 presentation.constData());
    }

    // The retry is for a crash on embedded fonts. Without embedded fonts, or when the retry crashes
    // too, the crash is reported as before.
    void aCrashIsReportedWhenTheEmbeddedFontsArentWhyItCrashed_data()
    {
        QTest::addColumn<QString>("flag");
        QTest::addColumn<int>("macroRuns");
        QTest::newRow("no embedTrueTypeFonts") << "" << 1;
        QTest::newRow("the retry crashes too") << "embedTrueTypeFonts=\"1\"" << 2;
    }

    void aCrashIsReportedWhenTheEmbeddedFontsArentWhyItCrashed()
    {
        QFETCH(QString, flag);
        QFETCH(int, macroRuns);
        fake("crash");
        qputenv(fakesoffice::kRuns, QFile::encodeName(m_dir.filePath("runs.log")));
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({"Lobster"}),
                                                                              {{"Lobster", {{"regular", syntheticdeck::eot("Lobster", "Lobster")}}}}, flag)));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::ConverterFailed);
        QVERIFY2(drawn.error.contains("crashed"), qPrintable(drawn.error));
        QCOMPARE(runs(), QStringList(macroRuns, "macro"));
    }

    // --- convertToImages (#618) ---

    // "slide10" must not come before "slide2".
    void theSlidesAreDrawnInOrder()
    {
        fakeSlides(11);
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, {QSize(1920, 1080), 20});
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.images.size(), 11);
        for (int i = 0; i < drawn.images.size(); ++i) {
            QFile file(drawn.images[i]);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), QByteArray::number(i + 1));
        }
        const QStringList args = logged();
        QVERIFY2(args.contains("--headless"), qPrintable(args.join(' ')));
        // The profile has the macro, and is marked as set up so LibreOffice keeps it.
        QFile macro(m_work + "/profile/user/basic/Standard/Visualis.xba");
        QVERIFY(macro.open(QIODevice::ReadOnly));
        QVERIFY(macro.readAll().contains("Sub DrawSlides("));
        QFile settings(m_work + "/profile/user/registrymodifications.xcu");
        QVERIFY(settings.open(QIODevice::ReadOnly));
        QVERIFY(settings.readAll().contains("ooSetupInstCompleted"));
    }

    void aDeckThatCantBeDrawnIsReported_data()
    {
        QTest::addColumn<QByteArray>("mode");
        QTest::addColumn<int>("slides");
        QTest::addColumn<DeckFailure>("failure");
        QTest::newRow("not opened") << QByteArray("convert") << 0 << DeckFailure::Unreadable;
        QTest::newRow("too many slides") << QByteArray("convert") << 4 << DeckFailure::TooManyPages;
        QTest::newRow("the macro never ran") << QByteArray("no-output") << 1 << DeckFailure::ConverterFailed;
        QTest::newRow("an exit code") << QByteArray("fail") << 1 << DeckFailure::ConverterFailed;
        QTest::newRow("a crash") << QByteArray("crash") << 1 << DeckFailure::ConverterFailed;
    }

    void aDeckThatCantBeDrawnIsReported()
    {
        QFETCH(QByteArray, mode);
        QFETCH(int, slides);
        QFETCH(DeckFailure, failure);
        fake(mode);
        if (slides > 0)
            fakeSlides(slides);
        else
            qunsetenv(fakesoffice::kImages);
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, {QSize(1920, 1080), 3});
        QCOMPARE(drawn.failure, failure);
        QVERIFY(!drawn.error.isEmpty());
        QVERIFY(drawn.images.isEmpty());
    }

    // LibreOffice exits with 0 when a macro fails, so only the macro's own report tells.
    void theMacrosReportIsRead()
    {
        const QString report = m_work + "/result.txt";
        writeFile(report, "failed Disk full\n");
        QCOMPARE(readSlideMacroResult(m_work).outcome, SlideMacroResult::Outcome::Failed);
        QCOMPARE(readSlideMacroResult(m_work).error, QString("Disk full"));
        writeFile(report, "drawn 2\n");
        writeFile(m_work + "/slide1.png", "1");
        QCOMPARE(readSlideMacroResult(m_work).outcome, SlideMacroResult::Outcome::Failed);   // slide 2 is missing
        writeFile(m_work + "/slide2.png", "2");
        QCOMPARE(readSlideMacroResult(m_work).outcome, SlideMacroResult::Outcome::Drawn);
        QCOMPARE(readSlideMacroResult(m_work).slides, 2);
    }

    void aBrokenEmbeddedFontIsRetriedWhenDrawingToo()
    {
        fake("crash-on-embedded-fonts");
        fakeSlides(1);
        qputenv(fakesoffice::kRuns, QFile::encodeName(m_dir.filePath("runs.log")));
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({"Lobster"}),
                                                                              {{"Lobster", {{"regular", syntheticdeck::eot("Lobster", "Lobster")}}}}), false));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, {QSize(1920, 1080), 3});
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(runs(), (QStringList{"macro", "macro"}));
        QVERIFY(!drawn.fonts.warning.isEmpty());
        QCOMPARE(drawn.fonts.missing, QStringList{"Lobster"});
    }

    // The stage display shows each slide's notes (#346). They're read from the same .pptx as the fonts.
    void theNotesOfAPptxAreRead()
    {
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes({{syntheticdeck::notesPage({"Welcome"})},
                                                                            {}})));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.notes.error, QString());
        QCOMPARE(drawn.notes.notes, (QStringList{"Welcome", ""}));
    }

    // Slides whose notes were cut, or couldn't be read, are named as PowerPoint numbers them, since
    // that's where the notes get fixed.
    void aSlideWhoseNotesWereCutIsNamed()
    {
        QVERIFY(syntheticdeck::write(m_deck, syntheticdeck::deckWithNotes(
                                                 {{syntheticdeck::notesPage({QString(2500, QLatin1Char('m'))})}})));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.notes.warning, QStringLiteral("PowerPoint slide 1 has notes over 2000 characters. The stage display "
                                                   "shows the first 2000."));
    }

    void slidesWhoseNotesWereCutOrCouldntBeReadAreNamed()
    {
        using syntheticdeck::notesPage;
        const QString longNotes(2500, QLatin1Char('m'));
        QMap<QString, QByteArray> parts = syntheticdeck::deckWithNotes(
            {{notesPage({longNotes})}, {notesPage({"Hidden"}), true}, {notesPage({longNotes})}, {notesPage({"Bad"})},
             {notesPage({"Bad too"})}});
        parts["ppt/notesSlides/notesSlide2.xml"].truncate(40);   // the 4th slide's, numbered in reverse
        parts["ppt/notesSlides/notesSlide1.xml"].truncate(40);   // the 5th
        QVERIFY(syntheticdeck::write(m_deck, parts));
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.notes.warning, QStringLiteral("PowerPoint slides 1 and 3 have notes over 2000 characters. The stage "
                                                   "display shows the first 2000 of each. The notes of PowerPoint slides "
                                                   "4 and 5 couldn't be read, so they have none."));
    }

    void anOldPptsNotesAreReadFromThePptxLibreOfficeMakes()
    {
        const QString ppt = m_dir.filePath("source/Old Sermon.ppt");
        writeFile(ppt, "binary PowerPoint");
        const QString pptx = m_dir.filePath("converted.pptx");
        QVERIFY(syntheticdeck::write(pptx, syntheticdeck::deckWithNotes({{syntheticdeck::notesPage({"From the ppt"})}})));
        qputenv(fakesoffice::kPptx, QFile::encodeName(pptx));
        const ImageConversion drawn = convertToImages(self(), ppt, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.notes.notes, QStringList{"From the ppt"});
    }

    // The slides matter more than the warning. A failed font check reports the failure and the
    // import continues.
    void aDeckWhoseFontsCantBeReadIsStillConverted()
    {
        const ImageConversion drawn = convertToImages(self(), m_deck, m_work, {}, kImageOptions);   // init's deck isn't a real zip
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.images.size(), 1);
        QVERIFY(drawn.fonts.missing.isEmpty());
        QVERIFY(!drawn.fonts.error.isEmpty());
    }

    // The two runs share one timeout, so a failing deck never takes twice the timeout.
    void bothRunsOfAnOldPptShareOneTimeout()
    {
        fake("hang");
        const QString ppt = m_dir.filePath("source/Old Sermon.ppt");
        writeFile(ppt, "binary PowerPoint");
        QElapsedTimer t;
        t.start();
        const ImageConversion drawn = convertToImages(self(), ppt, m_work, {.timeoutMs = 2000}, kImageOptions);
        QCOMPARE(drawn.failure, DeckFailure::TimedOut);
        // With a separate timeout per run, this would take 4 seconds.
        QVERIFY2(t.elapsed() < 3500, QByteArray::number(t.elapsed()));
        // The operator is told the whole conversion's limit, not what was left of it for the slides.
        QVERIFY2(drawn.error.contains("took more than 2 seconds"), qPrintable(drawn.error));
    }

    // The font check only warns. If LibreOffice hangs on the .pptx, the import still produces the slides.
    void aHangMakingThePptxIsAFontCheckErrorAndTheSlidesAreStillDrawn()
    {
        fake("hang-pptx");
        const QString ppt = m_dir.filePath("source/Old Sermon.ppt");
        writeFile(ppt, "binary PowerPoint");
        const ImageConversion drawn = convertToImages(self(), ppt, m_work, {.timeoutMs = 8000}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QCOMPARE(drawn.images.size(), 1);
        QVERIFY2(drawn.fonts.error.contains("took more than 4 seconds"), qPrintable(drawn.fonts.error));
    }

    void cancellingWhileMakingThePptxStopsTheConversion()
    {
        fake("hang");
        const QString ppt = m_dir.filePath("source/Old Sermon.ppt");
        writeFile(ppt, "binary PowerPoint");
        std::atomic_bool cancel = false;
        std::atomic_bool started = false;
        // Cancels once the fake has started the .pptx run, however long a loaded machine takes
        // to start it.
        std::thread canceller([&] {
            for (QDeadlineTimer deadline(60000); !deadline.hasExpired() && !logged().contains("pptx");)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            started = logged().contains("pptx");
            cancel = true;
        });
        const ImageConversion drawn = convertToImages(self(), ppt, m_work, {}, kImageOptions, &cancel);
        canceller.join();
        QVERIFY(started);
        QCOMPARE(drawn.failure, DeckFailure::Cancelled);
    }

    // #484 covers PowerPoint decks. A Keynote deck converts without a font check, and the result
    // says the check was skipped.
    void aKeynoteDecksFontsArentChecked()
    {
        const QString key = m_dir.filePath("source/Sermon.key");
        writeFile(key, "Keynote");
        const ImageConversion drawn = convertToImages(self(), key, m_work, {}, kImageOptions);
        QVERIFY2(drawn.ok(), qPrintable(drawn.error));
        QVERIFY(!QDir(m_work + "/pptx").exists());
        QVERIFY(drawn.fonts.missing.isEmpty());
        QCOMPARE(drawn.fonts.error, QString("Couldn't check the deck's fonts: Visualis reads the fonts and notes of PowerPoint decks only."));
        // Its notes aren't read either.
        QVERIFY(drawn.notes.notes.isEmpty());
        QVERIFY(!drawn.notes.error.isEmpty());
    }
};

FAKESOFFICE_TEST_MAIN(DeckConvertTest, QTEST_QAPP_SETUP(QCoreApplication))
#include "tst_deckconvert.moc"
