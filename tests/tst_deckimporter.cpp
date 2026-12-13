#include "deck/deckimport.h"
#include "deck/deckimporter.h"
#include "deckharness.h"
#include "fakesoffice.h"
#include "otherprogram.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

// What the operator sees while a deck imports, and what they can do (#348): the importer's
// progress, cancelling at each stage, and the report line and details when it's done.
class DeckImporterTest : public DeckHarness
{
    Q_OBJECT

    QString sofficeLog() const { return m_decks.filePath("soffice.log"); }

    // The fake soffice hangs, and writes its log as it starts, so a test can wait until
    // LibreOffice is running.
    void hangSoffice()
    {
        QFile::remove(sofficeLog());
        qputenv(fakesoffice::kMode, "hang");
        qputenv(fakesoffice::kLog, QFile::encodeName(sofficeLog()));
    }

private slots:
    void initTestCase() { qputenv(fakesoffice::kMode, "convert"); }
    void cleanupTestCase() { qunsetenv(fakesoffice::kMode); }
    void init() { QVERIFY(initHarness()); }
    void cleanup()
    {
        qputenv(fakesoffice::kMode, "convert");
        qunsetenv(fakesoffice::kLog);
        m_engine.reset();
    }

    // While a deck converts, the importer says which stage it's at, and while it draws, which
    // slide.
    void theProgressSaysWhatTheImportIsDoing()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QCOMPARE(importer->progress(), QString());
        hangSoffice();
        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QCOMPARE(importer->progress(), QStringLiteral("Converting \"Sermon\" with LibreOffice…"));
        QSignalSpy changed(importer, &DeckImporter::progressChanged);
        importer->cancel();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(importer->progress(), QStringLiteral("Cancelling…"));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        QCOMPARE(importer->progress(), QString());
#ifdef Q_OS_MACOS   // PDF pages are drawn on macOS only (pdfpages.h)
        QStringList shown;
        connect(importer, &DeckImporter::progressChanged, this, [&] { shown << importer->progress(); });
        QVERIFY(importer->importDeck(m_services->openId(), pdf(3), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        importer->disconnect(this);
        QVERIFY2(shown.contains(QStringLiteral("Drawing \"Announcements\": slide 1 of 3…")), qPrintable(shown.join('|')));
        QVERIFY2(shown.contains(QStringLiteral("Drawing \"Announcements\": slide 3 of 3…")), qPrintable(shown.join('|')));
#endif
    }

    // The operator can cancel a deck while LibreOffice converts it. Nothing is added, nothing is
    // left in media/.partial/, and the report line says it was cancelled.
    void cancellingWhileLibreOfficeRunsAddsNothing()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        hangSoffice();
        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(sofficeLog()), 30000);
        importer->cancel();
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(partials(), QStringList());
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" wasn't added: the import was cancelled."));
        QCOMPARE(m_services->reportDetails(), QString());
    }

    // Cancelling while the slides are drawn removes the ones written, even when the drawing
    // finishes before it sees the cancel.
    void cancellingWhileDrawingRemovesTheSlides()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        connect(importer->deck(), &DeckImport::progressChanged, importer, [importer] {
            if (importer->deck()->slidesDone() == 1)
                importer->cancel();
        });
        QVERIFY(importer->importDeck(m_services->openId(), pdf(6), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        importer->deck()->disconnect(importer);
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(partials(), QStringList());
        QVERIFY2(m_services->report().endsWith("the import was cancelled."), qPrintable(m_services->report()));
    }

    // Cancelling while the importer waits for a busy library publishes nothing, and nothing is
    // added once the library is free.
    void cancellingWhileTheLibraryIsBusyAddsNothing()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        importer->setRetry(20, 10'000);
        auto other = std::make_unique<OtherProgram>(libraryFolder());
        QVERIFY(other->holdWriteLock());
        QVERIFY(importer->importDeck(m_services->openId(), pdf(2), -1));
        QTRY_COMPARE_WITH_TIMEOUT(importer->deck()->status(), DeckImport::Finished, 60000);
        QTRY_COMPARE(importer->progress(), QStringLiteral("Waiting for the library: another program is using it…"));
        importer->cancel();
        QVERIFY(!importer->busy());
        other.reset();
        QTest::qWait(100);   // shows no retry adds it later
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(partials(), QStringList());
        QCOMPARE(QDir(mediaFolder()).entryList({"*.png"}, QDir::Files), QStringList());
    }

    // A cancelled re-import leaves the item's slides as they were.
    void cancellingAReimportKeepsTheSlides()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        const QString itemId = addImportedDeck(sunday, deck(1).toLocalFile(), convertedSlides({"one", "two"}));
        DeckImporter *importer = this->importer();
        hangSoffice();
        QVERIFY(importer->reimportDeck(sunday, itemId));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(sofficeLog()), 30000);
        importer->cancel();
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" wasn't re-imported: the import was cancelled."));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 2);
        QCOMPARE(partials(), QStringList());
    }

    // A deck that's added with warnings says so on the report line, and the details list them.
    // An OpenDocument deck's fonts and notes aren't read.
    void aDeckAddedWithWarningsSaysSo()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" was added, with warnings."));
        QVERIFY2(m_services->reportDetails().startsWith(m_services->report() + "\n\nCouldn't check the deck's fonts: "),
                 qPrintable(m_services->reportDetails()));
        QVERIFY2(m_services->reportDetails().contains("Couldn't read the deck's notes: "),
                 qPrintable(m_services->reportDetails()));

        // A PDF has no fonts or notes to check, so it's added with nothing more to say.
        QVERIFY(importer->importDeck(m_services->openId(), pdf(1), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 2);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Announcements\" was added."));
        QCOMPARE(m_services->reportDetails(), QString());
    }

    // A smoke test. While a deck converts, the service pane shows its progress, and its Cancel
    // button reaches DeckImporter::cancel.
    void theCancelButtonCancelsTheDeck()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(!item(window, "deckProgress")->isVisible());
        hangSoffice();
        QVERIFY(importer->importDeck(m_services->openId(), deck(1), -1));
        QTRY_VERIFY(item(window, "deckProgress")->isVisible());
        QCOMPARE(item(window, "deckProgressText")->property("text").toString(), importer->progress());
        click(window, "cancelDeckImport");
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        QVERIFY(m_services->report().endsWith("the import was cancelled."));
        QTRY_VERIFY(!item(window, "deckProgress")->isVisible());
    }

    // A smoke test. A deck that wasn't added shows Details… beside the report line, which opens
    // the line's details.
    void detailsOpensTheReportDetails()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(!item(window, "serviceReportDetails")->isVisible());
        qputenv(fakesoffice::kMode, "fail");
        QVERIFY(importer->importDeck(m_services->openId(), deck(1), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QTRY_VERIFY(item(window, "serviceReportDetails")->isVisible());
        click(window, "serviceReportDetails");
        QObject *dialog = window->findChild<QObject *>("serviceReportDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("report").toString(), m_services->reportDetails());
    }
};

FAKESOFFICE_TEST_MAIN(DeckImporterTest, QTEST_MAIN_SETUP())
#include "tst_deckimporter.moc"
