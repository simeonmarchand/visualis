#include "deck/deckconvert.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

using namespace visualis;

namespace {

// The test binary stands in for soffice when this variable names what it should do. soffice's
// arguments are the code under test, so the mode can't go there.
constexpr char kFakeMode[] = "VISUALIS_FAKE_SOFFICE";
// Where the fake writes its arguments, one per line, then FONTCONFIG_FILE's value.
constexpr char kFakeLog[] = "VISUALIS_FAKE_SOFFICE_LOG";

QString self()
{
    return QCoreApplication::applicationFilePath();
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

} // namespace

// Tests the first step of turning a deck into slides (#343): LibreOffice converts it to PDF.
class DeckConvertTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_deck;
    QString m_work;
    QString m_log;

    void fake(const QByteArray &mode)
    {
        qputenv(kFakeMode, mode);
    }

    QStringList logged() const
    {
        QFile file(m_log);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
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
        qputenv(kFakeLog, QFile::encodeName(m_log));
        fake("convert");
    }

    void cleanupTestCase()
    {
        qunsetenv(kFakeMode);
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

    // Spike P4 Findings 1 and 2: headless LibreOffice on macOS sees only its own fonts unless
    // fontconfig is told where the Mac's are, and a missing font should fall back to a plain sans.
    void theFontsConfigListsTheMacsFontFoldersAndLibreOfficesOwn()
    {
        const QString config = QString::fromUtf8(
            libreOfficeFontsConfig("/Applications/LibreOffice.app/Contents/MacOS/soffice", "/Users/a&b/Caches/fontconfig"));
        QVERIFY(config.contains("<dir>/System/Library/Fonts</dir>"));
        QVERIFY(config.contains("<dir>/Library/Fonts</dir>"));
        QVERIFY(config.contains("<dir>~/Library/Fonts</dir>"));
        QVERIFY(config.contains("<dir>/Applications/LibreOffice.app/Contents/Resources/fonts</dir>"));
        QVERIFY(config.contains("<string>Helvetica Neue</string>"));
        QVERIFY(config.contains("<cachedir>/Users/a&amp;b/Caches/fontconfig</cachedir>"));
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

    void theDeckIsConvertedToPdfInTheWorkFolder()
    {
        const PdfConversion pdf = convertToPdf(self(), m_deck, m_work, {});
        QVERIFY2(pdf.ok(), qPrintable(pdf.error));
        QVERIFY(pdf.pdf.startsWith(m_work + '/'));
        QVERIFY(QFile::exists(pdf.pdf));

        const QStringList args = logged();
        QVERIFY(args.contains("--headless"));
        const qsizetype to = args.indexOf("--convert-to");
        QVERIFY(to >= 0);
        QCOMPARE(args.value(to + 1), QString("pdf"));
        // LibreOffice reads a copy, so it never leaves a lock file beside the pastor's deck
        // and a deck saved again mid-conversion can't be read half-written.
        const QString input = args.value(args.size() - 2);   // the last line is FONTCONFIG_FILE
        QVERIFY2(input.startsWith(m_work + '/') && input.endsWith(".pptx"), qPrintable(input));
        QCOMPARE(QDir(m_dir.filePath("source")).entryList(QDir::Files | QDir::Hidden), QStringList{"My Sermon (final).pptx"});
    }

    // So a conversion never collides with a LibreOffice the operator has open, or with a
    // profile a killed conversion left locked (#342 review).
    void libreOfficeRunsWithItsOwnProfileInTheWorkFolder()
    {
        QVERIFY(convertToPdf(self(), m_deck, m_work, {}).ok());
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
        QVERIFY(convertToPdf(self(), m_deck, m_work, {.fontCacheFolder = m_dir.filePath("cache")}).ok());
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
        const PdfConversion pdf = convertToPdf(self(), notes, m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::NotADeck);
        QVERIFY2(pdf.error.contains("notes.txt"), qPrintable(pdf.error));
        QVERIFY(!QFile::exists(m_log));
    }

    void aDeckThatCantBeReadIsReported()
    {
        const PdfConversion pdf = convertToPdf(self(), m_dir.filePath("source/gone.pptx"), m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::Unreadable);
        QVERIFY2(pdf.error.contains("gone.pptx"), qPrintable(pdf.error));
        QVERIFY(!QFile::exists(m_log));
    }

    // Reading a FIFO would block until something writes to it, and couldn't be cancelled (#115).
    void aDeckThatIsntARegularFileIsRefused()
    {
#ifdef Q_OS_WIN
        QSKIP("no FIFOs on Windows");
#else
        const QString fifo = m_dir.filePath("source/pipe.pptx");
        QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        const PdfConversion pdf = convertToPdf(self(), fifo, m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::Unreadable);
        QVERIFY2(pdf.error.contains("pipe.pptx"), qPrintable(pdf.error));
        QVERIFY(!QFile::exists(m_log));
#endif
    }

    // LibreOffice exits with 0 when it can't load the file, so the missing PDF is the only sign.
    void aDeckLibreOfficeCantOpenIsReportedAsUnreadable()
    {
        fake("no-output");
        const PdfConversion pdf = convertToPdf(self(), m_deck, m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::Unreadable);
        QVERIFY2(pdf.error.contains("My Sermon (final).pptx"), qPrintable(pdf.error));
    }

    void anErrorFromLibreOfficeIsReported()
    {
        fake("fail");
        const PdfConversion pdf = convertToPdf(self(), m_deck, m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::ConverterFailed);
        QVERIFY2(pdf.error.contains("could not be loaded"), qPrintable(pdf.error));
    }

    void aCrashIsReported()
    {
        fake("crash");
        const PdfConversion pdf = convertToPdf(self(), m_deck, m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::ConverterFailed);
        QVERIFY2(pdf.error.contains("crashed"), qPrintable(pdf.error));
    }

    void aConverterThatWontStartIsReported()
    {
        const PdfConversion pdf = convertToPdf("/nonexistent/soffice", m_deck, m_work, {});
        QCOMPARE(pdf.failure, DeckFailure::ConverterFailed);
    }

    void aHungConverterIsStoppedAfterTheTimeout()
    {
        fake("hang");
        QElapsedTimer t;
        t.start();
        const PdfConversion pdf = convertToPdf(self(), m_deck, m_work, {.timeoutMs = 500});
        QCOMPARE(pdf.failure, DeckFailure::TimedOut);
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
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
        const PdfConversion pdf = convertToPdf(self(), m_deck, m_work, {.cancel = &cancel});
        canceller.join();
        QCOMPARE(pdf.failure, DeckFailure::Cancelled);
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
    }
};

// Child process mode: a fake soffice. It logs its arguments, then does what kFakeMode says.
static int fakeSoffice(int argc, char **argv)
{
    QStringList args;
    for (int i = 1; i < argc; ++i)
        args << QString::fromLocal8Bit(argv[i]);
    {
        QFile log(qEnvironmentVariable(kFakeLog));
        if (!log.open(QIODevice::WriteOnly))
            return 2;
        log.write((args.join('\n') + "\nFONTCONFIG_FILE=" + qEnvironmentVariable("FONTCONFIG_FILE") + '\n').toUtf8());
    }
    const QByteArray mode = qgetenv(kFakeMode);
    if (mode == "convert") {
        const QString input = args.constLast();
        const QString outdir = args.value(args.indexOf("--outdir") + 1);
        QFile pdf(outdir + '/' + QFileInfo(input).completeBaseName() + ".pdf");
        if (!QDir().mkpath(outdir) || !pdf.open(QIODevice::WriteOnly))
            return 2;
        pdf.write("%PDF-1.4 fake\n");
        return 0;
    }
    if (mode == "no-output") {
        std::fputs("Error: source file could not be loaded\n", stdout);
        return 0;
    }
    if (mode == "fail") {
        std::fputs("Error: source file could not be loaded\n", stderr);
        return 1;
    }
    if (mode == "crash") {
#ifdef Q_OS_UNIX
        std::raise(SIGKILL);   // not abort(), which makes macOS write a crash report
#endif
        std::abort();
    }
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}

QTEST_MAIN_WRAPPER(DeckConvertTest, QTEST_QAPP_SETUP(QCoreApplication)
                   if (qEnvironmentVariableIsSet(kFakeMode)) return fakeSoffice(argc, argv);)
#include "tst_deckconvert.moc"
