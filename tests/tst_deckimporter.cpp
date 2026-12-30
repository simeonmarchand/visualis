#include "deck/deckimport.h"
#include "deck/deckimporter.h"
#include "deckharness.h"
#include "fakesoffice.h"
#include "otherprogram.h"
#include "syntheticdeck.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

// Tests what the operator sees and does while a deck imports (#348). They cover the importer's
// progress, cancelling at each stage, and the report line and details after the import.
class DeckImporterTest : public DeckHarness
{
    Q_OBJECT

    QString sofficeLog() const { return m_decks.filePath("soffice.log"); }

    // The fake soffice hangs. It writes its log when it starts, so a test can wait until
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

    // While a deck converts, the importer's progress shows the current stage. While the importer
    // draws slides, the progress shows the current slide.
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

    // The operator can cancel a deck while LibreOffice converts it. The importer adds nothing and
    // leaves nothing in media/.partial/. The report line shows that the import was cancelled.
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

    // Cancelling while the importer draws slides removes the slides already written. This holds
    // even when the drawing finishes before the importer sees the cancel.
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

    // Cancelling while the importer waits for a busy library publishes nothing. The importer
    // adds nothing once the library is free.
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

    // When a deck is added with warnings, the report line mentions them and the details list them.
    // A Keynote or OpenDocument deck, whose fonts and notes Visualis doesn't read, has none.
    void aDeckAddedWithWarningsSaysSo()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        // The deck has notes for 3 slides, but LibreOffice makes 2.
        using syntheticdeck::notesPage;
        convertDecksTo(2);
        const QString pptx = m_decks.filePath("Sermon.pptx");
        QVERIFY(syntheticdeck::write(pptx, syntheticdeck::deckWithNotes({{notesPage({"One"})}, {}, {}})));
        QVERIFY(importer->importDeck(m_services->openId(), QUrl::fromLocalFile(pptx), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" was added, with warnings."));
        QCOMPARE(m_services->reportDetails(),
                 m_services->report() + "\n\nThe deck shows 3 slides but LibreOffice made 2, so its notes were left out.");

        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 2);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" was added."));
        QCOMPARE(m_services->reportDetails(), QString());

        // A PDF has no fonts or notes to check, so it's added with no warnings.
        QVERIFY(importer->importDeck(m_services->openId(), pdf(1), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 3);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Announcements\" was added."));
        QCOMPARE(m_services->reportDetails(), QString());
    }

    // Each new report line replaces the details, so Details… never opens another line's report.
    void aNewReportLineClearsTheDetails()
    {
        const auto failedDeck = [this] {
            m_services->reportPresentationNotSaved(ServiceList::PresentationSave::Add, "Sermon",
                                                   "LibreOffice stopped.", "Try again.");
            QVERIFY(!m_services->reportDetails().isEmpty());
        };
        failedDeck();
        m_services->reportPresentationSaved(ServiceList::PresentationSave::Add, "Sermon", {});
        QCOMPARE(m_services->reportDetails(), QString());
    }

    // #635. An import that ends reports how it went, and what the operator typed still shows.
    void anImportThatEndsKeepsTheTypedReference()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        qputenv(fakesoffice::kMode, "fail");
        QVERIFY(importer->importDeck(m_services->openId(), deck(1), -1));
        m_services->reportUnsavedReference(m_services->openId(), "", "Romans 8:28", "John 3:16");
        const QString typed = m_services->unsavedReferences();
        QVERIFY2(typed.contains("\"John 3:16\""), qPrintable(typed));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QVERIFY2(m_services->report().contains("wasn't added"), qPrintable(m_services->report()));
        QCOMPARE(m_services->unsavedReferences(), typed);
    }

    // Smoke test. While a deck converts, the service pane shows the progress, and the pane's
    // Cancel button calls DeckImporter::cancel.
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

    // Smoke test. When a deck isn't added, a Details… button appears beside the report line and
    // opens the line's details.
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
        QVERIFY(waitForReportLine(window, "serviceReport"));
        click(window, "serviceReportDetails");
        QObject *dialog = window->findChild<QObject *>("serviceReportDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("report").toString(), m_services->reportDetails());

        // The × closes the line and its details (#619).
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        click(window, "serviceReportClose");
        QCOMPARE(m_services->report(), QString());
        QCOMPARE(m_services->reportDetails(), QString());
        QTRY_VERIFY(!item(window, "serviceReport")->isVisible());
    }
};

FAKESOFFICE_TEST_MAIN(DeckImporterTest, QTEST_MAIN_SETUP())
#include "tst_deckimporter.moc"
