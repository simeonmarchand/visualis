#include "library/library.h"
#include "library/servicelist.h"
#include "library/sheetprinter.h"
#include "library/songeditor.h"
#include "library/songlibrary.h"
#include "otherprogram.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QDir>
#include <QFileInfo>
#include <QFontInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QRegularExpression>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#include "testbuild.h"

#ifdef Q_OS_MACOS
#import <PDFKit/PDFKit.h>
#endif

using namespace visualis;

// Prints the open library's services and songs as the Print dialog does (#432), without opening the PDF.
// tst_printsheet tests what is printed, and tst_sheetpdf tests how it is laid out.

namespace {

// Returns a PDF's text, page by page.
QStringList pdfPages(const QString &path)
{
    QStringList pages;
#ifdef Q_OS_MACOS
    PDFDocument *pdf = [[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:path.toNSString()]];
    for (NSUInteger i = 0; i < pdf.pageCount; ++i)
        pages << QString::fromNSString([pdf pageAtIndex:i].string);
#else
    Q_UNUSED(path);
#endif
    return pages;
}

QString plain(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

} // namespace

class PrinterTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        allowForLowPriorityThreads();
        // The offscreen platform's default font, "Sans Serif", isn't on the Mac. Qt lists every font's
        // aliases the first time it looks for a font that isn't there, which took 18 s on a loaded Mac, so
        // do that before any timed wait (#615). The app's own default font exists, so its first print
        // doesn't pay for this.
        QFontInfo(QGuiApplication::font()).family();
    }
    void init()
    {
        // initTestCase() has already looked the font up.
        QTest::failOnWarning(QRegularExpression("Populating font family aliases"));
        QVERIFY(m_dir.isValid());
        const QString n = QString::number(++m_n);
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(m_songs->openLibrary(m_dir.filePath(n)));
        m_printer = std::make_unique<SheetPrinter>(m_songs, m_services);
        m_printer->setFolder(m_dir.filePath(n + "-prints"));
        m_opened.clear();
        m_printer->setOpener([this](const QString &path) {
            m_opened << path;
            return true;
        });
    }
    void cleanup()
    {
        m_printer.reset();
        m_engine.reset();
    }

    void aSongsPdfHasItsWordsAndCredits()
    {
        const Song song = addSong("Joy");
        QVERIFY(printSong(plain(song.id)));
        QVERIFY(m_printer->running());
        QTRY_VERIFY(!m_printer->running());

        QCOMPARE(m_printer->report(), QString());
        QCOMPARE(m_opened, QStringList{QDir(m_printer->folder()).filePath("Joy.pdf")});
        QVERIFY(QFileInfo(m_opened[0]).size() > 0);
#ifdef Q_OS_MACOS
        const QStringList pages = pdfPages(m_opened[0]);
        QCOMPARE(pages.size(), 1);
        for (const char *part : {"Joy", "Verse 1", "Joy to the world", "Isaac Watts", "1 of 1"})
            QVERIFY2(pages[0].contains(part), qPrintable(pages[0]));
#endif
    }

    // A service prints as it is in the library now, whether or not it is open.
    void aServicePrintsWithAndWithoutItsWords()
    {
        const Song song = addSong("Joy");
        const Service sunday = addService("Sunday", {song});
        addService("Christmas", {});
        QVERIFY(m_services->openId() != plain(sunday.id));

        QVERIFY(printService(plain(sunday.id), false));
        QTRY_COMPARE(m_opened.size(), 1);
        QVERIFY(printService(plain(sunday.id), true));
        QTRY_COMPARE(m_opened.size(), 2);
        QCOMPARE(QFileInfo(m_opened[0]).fileName(), "Sunday.pdf");
        QCOMPARE(QFileInfo(m_opened[1]).fileName(), "Sunday (2).pdf");   // Preview may have the first one open
#ifdef Q_OS_MACOS
        const QStringList order = pdfPages(m_opened[0]), words = pdfPages(m_opened[1]);
        QCOMPARE(order.size(), 1);
        QVERIFY2(order[0].contains("Joy") && !order[0].contains("Joy to the world"), qPrintable(order[0]));
        QCOMPARE(words.size(), 2);
        QVERIFY2(words[1].contains("Joy to the world") && words[1].contains("Isaac Watts"), qPrintable(words[1]));
#endif
    }

    void aTitleBecomesASafeFileName()
    {
        const Song song = addSong("AC/DC: \"Joy\"");
        QVERIFY(printSong(plain(song.id)));
        QTRY_COMPARE(m_opened.size(), 1);
        QCOMPARE(QFileInfo(m_opened[0]).fileName(), "AC-DC- -Joy-.pdf");
    }

    void whatsGoneFromTheLibraryIsReported()
    {
        const Song song = addSong("Joy");
        QVERIFY(SongStore(*m_songs->library()).remove(song.id).ok);
        QVERIFY(!printSong(plain(song.id)));
        QCOMPARE(m_printer->report(), "The song isn't in the library any more.");
        QVERIFY(!printService(plain(QUuid::createUuid()), true));
        QCOMPARE(m_printer->report(), "The service isn't in the library any more.");
        m_songs->closeLibrary();
        QVERIFY(!printSong(plain(song.id)));
        QCOMPARE(m_printer->report(), "The library isn't open.");
        QVERIFY(!m_printer->running());
        m_printer->reset();
        QCOMPARE(m_printer->report(), QString());
    }

    void aFolderThatCantBeWrittenIsReported()
    {
        QFile inTheWay(m_printer->folder());
        QVERIFY(inTheWay.open(QIODevice::WriteOnly));
        QVERIFY(printSong(plain(addSong("Joy").id)));
        QTRY_VERIFY(!m_printer->running());
        QVERIFY2(m_printer->report().startsWith("The PDF couldn't be made: "), qPrintable(m_printer->report()));
        QVERIFY(m_opened.isEmpty());
    }

    void aPdfThatNothingOpensIsReported()
    {
        m_printer->setOpener([](const QString &) { return false; });
        QVERIFY(printSong(plain(addSong("Joy").id)));
        QTRY_VERIFY(!m_printer->running());
        QCOMPARE(m_printer->report(), QStringLiteral("No app opened the PDF. It's at %1")
                                           .arg(QDir::toNativeSeparators(m_printer->folder() + "/Joy.pdf")));
        QCOMPARE(m_printer->status(), SheetPrinter::Status::Failed);
    }

    void aSecondPrintWaitsForTheFirst()
    {
        const QString song = plain(addSong("Joy").id);
        QSemaphore go;
        m_printer->setBeforePrint([&](const std::atomic_bool &) { go.acquire(); });
        QVERIFY(printSong(song));
        QVERIFY(!printSong(song));
        QVERIFY(!printService(song, true));
        QCOMPARE(m_printer->report(), QString());
        go.release();
        QTRY_COMPARE(m_opened.size(), 1);
        QTRY_VERIFY(!m_printer->running());
    }

    void aLibraryThatClosesMeanwhileDoesntStopThePrint()
    {
        QSemaphore go;
        m_printer->setBeforePrint([&](const std::atomic_bool &) { go.acquire(); });
        QVERIFY(printSong(plain(addSong("Joy").id)));
        m_songs->closeLibrary();
        go.release();
        QTRY_COMPARE(m_opened.size(), 1);
        QCOMPARE(m_printer->report(), QString());
    }

    // When the operator cancels the dialog or Visualis quits, no PDF opens and no file is left.
    void aStoppedPrintLeavesNothing_data()
    {
        QTest::addColumn<bool>("quit");
        QTest::newRow("cancel") << false;
        QTest::newRow("quit") << true;
    }
    void aStoppedPrintLeavesNothing()
    {
        QFETCH(const bool, quit);
        const QString folder = m_printer->folder();
        m_printer->setBeforePrint([](const std::atomic_bool &stop) {
            QDeadlineTimer deadline(10'000);
            while (!stop && !deadline.hasExpired())
                QThread::msleep(5);
        });
        QVERIFY(printSong(plain(addSong("Joy").id)));
        if (quit) {
            m_printer.reset();
        } else {
            m_printer->reset();
            QTRY_VERIFY(!m_printer->running());
            QCOMPARE(m_printer->report(), QString());
        }
        QCOMPARE(QDir(folder).entryList(QDir::Files | QDir::Hidden), QStringList());
        QVERIFY(m_opened.isEmpty());
    }

    // The editor keeps an edit that a busy library didn't save, so the PDF doesn't have that edit.
    void unsavedTypingIsNamed()
    {
        const Song song = addSong("Joy"), other = addSong("Peace");
        const Service with = addService("With", {song}), without = addService("Without", {other});
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        const std::unique_ptr<QObject> made(component.create());
        QVERIFY2(made, qPrintable(component.errorString()));
        auto *editor = qobject_cast<SongEditor *>(made.get());
        editor->setSongId(plain(song.id));
        OtherProgram program(m_songs->folder());
        QVERIFY(program.holdWriteLock());
        editor->setTitle("New title");

        const QString note = "Some things aren't in the PDF:\nSong \"New title\": the latest changes aren't saved yet";
        const auto reportAfter = [&](bool started) {
            if (!started || !QTest::qWaitFor([&] { return !m_printer->running(); }))
                return QStringLiteral("no print");
            return m_printer->report();
        };
        QCOMPARE(reportAfter(printSong(plain(song.id))), note);
        QCOMPARE(m_printer->status(), SheetPrinter::Status::Done);
        QCOMPARE(reportAfter(printSong(plain(other.id))), QString());
        QCOMPARE(reportAfter(printService(plain(with.id), false)), note);
        QCOMPARE(reportAfter(printService(plain(without.id), false)), QString());
        QCOMPARE(m_opened.size(), 4);

        // The PDF still exists when no app opens it, so the report says what the PDF is missing.
        m_printer->setOpener([](const QString &) { return false; });
        const QString report = reportAfter(printSong(plain(song.id)));
        QVERIFY2(report.startsWith("No app opened the PDF.") && report.endsWith(note), qPrintable(report));
    }

    // A deleted song's words can't be printed. The report tells the operator, and the page doesn't say so.
    void missingWordsAreNamed()
    {
        const Song song = addSong("Joy");
        const Service sunday = addService("Sunday", {song});
        QVERIFY(SongStore(*m_songs->library()).remove(song.id).ok);
        QVERIFY(printService(plain(sunday.id), true));
        QTRY_VERIFY(!m_printer->running());
        QCOMPARE(m_printer->status(), SheetPrinter::Status::Done);
        QCOMPARE(m_printer->report(), "Some things aren't in the PDF:\n\"Joy\": it isn't in the library");
        QVERIFY(printService(plain(sunday.id), false));
        QTRY_VERIFY(!m_printer->running());
        QCOMPARE(m_printer->report(), QString());
    }

    void pdfsOlderThanADayAreDeleted()
    {
        QDir folder(m_printer->folder());
        QVERIFY(folder.mkpath("."));
        for (const auto &[name, hours] : {std::pair("Old.pdf", 25), std::pair("New.pdf", 23)}) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-3600 * hours), QFileDevice::FileModificationTime));
        }
        QVERIFY(printSong(plain(addSong("Joy").id)));
        QTRY_VERIFY(!m_printer->running());
        QCOMPARE(folder.entryList(QDir::Files | QDir::Hidden), (QStringList{"Joy.pdf", "New.pdf"}));
    }

private:
    bool printSong(const QString &id) { return m_printer->print(SheetPrinter::Kind::Song, id, false); }
    bool printService(const QString &id, bool withWords)
    {
        return m_printer->print(SheetPrinter::Kind::Service, id, withWords);
    }
    Song addSong(const QString &title)
    {
        Song song;
        song.title = title;
        song.credits.authors = QStringLiteral("Isaac Watts");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("Joy to the world")}}};
        SongStore(*m_songs->library()).saveAlone(song, Library::Transaction::Lock::Wait);
        return song;
    }
    Service addService(const QString &title, const QList<Song> &songs)
    {
        m_services->createService(title);
        for (const Song &song : songs)
            m_services->addSong(plain(song.id));
        return *ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()));
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    ServiceList *m_services = nullptr;
    std::unique_ptr<SheetPrinter> m_printer;
    QStringList m_opened;
};

QTEST_MAIN(PrinterTest)
#include "tst_printer.moc"
