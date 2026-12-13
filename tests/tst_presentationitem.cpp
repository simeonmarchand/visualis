#include "deck/deckimport.h"
#include "deck/deckimporter.h"
#include "fakesoffice.h"
#include "library/library.h"
#include "library/templatelibrary.h"
#include "live/liveitem.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "operatorharness.h"
#include "otherprogram.h"
#include "output/stagelayout.h"
#include "presentation/decksource.h"
#include "template/template.h"
#include "syntheticdeck.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMimeData>
#include <QPageSize>
#include <QPainter>
#include <QQmlComponent>
#include <QPdfWriter>
#include <QSqlQuery>
#include <QtTest>

using namespace visualis;

// A deck converted to slide images becomes a presentation item in the service (#345). One
// step publishes the slides into media/ and saves them with the item. The item then shows
// and steps like a song.
class PresentationItemTest : public OperatorHarness
{
    Q_OBJECT

    QString libraryFolder() const { return m_dir.filePath(QString::number(m_libraries)); }
    QString mediaFolder() const { return m_songs->library()->mediaPath(); }

    // Slide images as DeckImport leaves them, as partial copies in media/.partial/.
    QList<DeckSlide> convertedSlides(const QStringList &names)
    {
        QList<DeckSlide> slides;
        for (const QString &name : names) {
            const PartialCopy c = writeToPartial(name.toUtf8(), mediaFolder(), kDeckSlideExtension);
            if (!c.ok())
                qFatal("couldn't write a partial slide");
            slides << DeckSlide{c.hash, c.path, QSize(1920, 1080)};
        }
        return slides;
    }

    // Passes `slides` to ServiceList::addPresentation, as DeckImporter does.
    // Where the deck goes, worked out when it's dropped at `at` (-1: after the selection).
    ServiceList::Placement placement(const QString &serviceId, int at)
    {
        const std::optional<ServiceList::Placement> p = m_services->placementFor(serviceId, at);
        if (!p)
            qFatal("no placement for %d", at);
        return *p;
    }

    ServiceStore::Result addPresentation(const QString &serviceId, const QString &title,
                                         const QList<DeckSlide> &slides, int at)
    {
        return addPresentation(serviceId, title, slides, placement(serviceId, at));
    }

    ServiceStore::Result addPresentation(const QString &serviceId, const QString &title,
                                         const QList<DeckSlide> &slides, const ServiceList::Placement &where)
    {
        Presentation p;
        p.title = title;
        QStringList partials;
        for (const DeckSlide &s : slides) {
            p.slides << PresentationSlide{s.contentHash, mediaFileFor(s.contentHash, kDeckSlideExtension), s.size};
            partials << s.partial;
        }
        return m_services->addPresentation(serviceId, p, partials, where);
    }

    QString published(const DeckSlide &s) const
    {
        return QDir(QFileInfo(mediaFolder()).canonicalFilePath()).filePath(mediaFileFor(s.contentHash, kDeckSlideExtension));
    }

    static QString imageOf(const QVariant &slideMap)
    {
        return slideMap.toMap().value("content").value<Content>().image;
    }

    // The importer, set to convert into small slides with the fake soffice, which is this test
    // binary.
    DeckImporter *importer()
    {
        auto *importer = m_engine->singletonInstance<DeckImporter *>("Visualis.Ui", "DeckImporter");
        Converters fake;
        fake.libreOffice = {Converter::Kind::LibreOffice, fakesoffice::self(), "7.6"};
        importer->setConverters(fake);
        importer->setOutputSize(QSize(320, 180));
        return importer;
    }

    // A synthetic PDF of `pages` pages, each a single color.
    QString writePdf(const QString &name, int pages)
    {
        const QString pdf = m_decks.filePath(name);
        QPdfWriter writer(pdf);
        writer.setResolution(72);
        writer.setPageMargins({});
        writer.setPageSize(QPageSize(QSizeF(960, 540), QPageSize::Point));
        QPainter painter(&writer);
        for (int i = 0; i < pages; ++i) {
            if (i > 0)
                writer.newPage();
            painter.fillRect(QRect(0, 0, 960, 540), QColor::fromHsv(i * 40 % 360, 200, 200));
        }
        painter.end();
        return pdf;
    }

    // A synthetic deck that the fake soffice turns into a PDF of `pages` pages.
    QUrl deck(int pages)
    {
        qputenv(fakesoffice::kPdf, QFile::encodeName(writePdf(QStringLiteral("deck%1.pdf").arg(pages), pages)));
        // An OpenDocument file, so the import skips the missing-fonts scan (#484), which takes
        // seconds.
        const QString path = m_decks.filePath("Sermon.odp");
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write("synthetic deck") < 0)
            qFatal("couldn't write the synthetic deck");
        return QUrl::fromLocalFile(path);
    }

    // A PDF exported from a presentation program. It imports with no converter (#344).
    QUrl pdf(int pages) { return QUrl::fromLocalFile(writePdf(QStringLiteral("Announcements.pdf"), pages)); }

    // Slides as real PNGs in one solid color each, as DeckImport leaves them.
    QList<DeckSlide> pngSlides(const QList<QColor> &colors, QSize size = {320, 180})
    {
        QList<DeckSlide> slides;
        for (const QColor &color : colors) {
            QImage image(size, QImage::Format_RGB32);
            image.fill(color);
            QByteArray png;
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            const PartialCopy c = writeToPartial(png, mediaFolder(), kDeckSlideExtension);
            if (!c.ok())
                qFatal("couldn't write a partial slide");
            slides << DeckSlide{c.hash, c.path, image.size()};
        }
        return slides;
    }

    QQuickWindow *audienceOutput()
    {
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputWindow");
        m_output.reset(component.createWithInitialProperties({{"role", "audience"}}));
        auto *w = qobject_cast<QQuickWindow *>(m_output.get());
        if (!w)
            qFatal("%s", qPrintable(component.errorString()));
        w->setGeometry(0, 0, 640, 360);
        w->show();
        if (!QTest::qWaitForWindowExposed(w))
            qFatal("output window not exposed");
        return w;
    }

    // The slide image the output's content layer shows, after the image has loaded and is on screen.
    static QUrl shownImage(QQuickWindow *w)
    {
        auto *layer = w->findChild<QObject *>("audienceLyrics");
        const char *name = layer->property("showingA").toBool() ? "lyricsAImage" : "lyricsBImage";
        auto *image = w->findChild<QQuickItem *>(name);
        if (!image || image->property("status").toInt() != 1 /* Image.Ready */ || image->opacity() == 0)
            return {};
        return image->property("source").toUrl();
    }

    // Drags `file` in from Finder and drops it on the middle of the service list. Returns
    // whether the list accepted the drag.
    bool dropOnTheServiceList(const QUrl &file)
    {
        QQuickWindow *window = loadOperatorWindow();
        QQuickItem *list = item(window, "serviceItems");
        const QPoint at = list->mapToScene(QPointF(list->width() / 2, list->height() / 2)).toPoint();
        QMimeData mime;
        mime.setUrls({file});
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &enter);
        if (!enter.isAccepted())
            return false;
        QDropEvent drop(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &drop);
        return true;
    }

    std::unique_ptr<QObject> m_output;

    QStringList partials() const { return QDir(mediaFolder() + "/.partial").entryList(QDir::Files); }

    QVariantMap row(int i) const { return m_services->items().value(i).toMap(); }

    // A deck file in m_decks that a presentation item can be imported from (#347).
    QString writeDeckFile(const QString &name)
    {
        const QString path = m_decks.filePath(name);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write("synthetic deck") < 0)
            qFatal("couldn't write the synthetic deck");
        return path;
    }

    // Saves the deck again as an editor does, with a modified time one minute later.
    static void saveAgain(const QString &deck)
    {
        QFile f(deck);
        if (!f.open(QIODevice::ReadWrite)
            || !f.setFileTime(QFileInfo(deck).lastModified().addSecs(60), QFileDevice::FileModificationTime))
            qFatal("couldn't change the deck's time");
    }

    // A presentation of `slides` converted from `deck` as it is now, the way DeckImporter makes it.
    static std::pair<Presentation, QStringList> converted(const QString &deck, const QList<DeckSlide> &slides)
    {
        Presentation p;
        p.title = QFileInfo(deck).completeBaseName();
        p.sourcePath = deck;
        p.sourceStamp = stampOf(deck);
        QStringList partials;
        for (const DeckSlide &s : slides) {
            p.slides << PresentationSlide{s.contentHash, mediaFileFor(s.contentHash, kDeckSlideExtension), s.size};
            partials << s.partial;
        }
        return {p, partials};
    }

    // Adds a presentation item converted from `deck` at the end of the service. Returns the item's id.
    QString addImportedDeck(const QString &serviceId, const QString &deck, const QList<DeckSlide> &slides)
    {
        ServiceList::Placement end;
        end.atEnd = true;
        const auto [p, partials] = converted(deck, slides);
        if (!m_services->addPresentation(serviceId, p, partials, end).ok)
            qFatal("couldn't add the deck");
        return row(int(m_services->items().size()) - 1).value("id").toString();
    }

    QTemporaryDir m_decks;

private slots:
    void initTestCase() { qputenv(fakesoffice::kMode, "convert"); }
    void cleanupTestCase() { qunsetenv(fakesoffice::kMode); }
    void init() { QVERIFY(initHarness()); }
    void cleanup()
    {
        m_output.reset();
        m_engine.reset();
    }

    // The output draws each presentation slide's image on the content layer. A cut to the next
    // slide shows it after its image loads, with no empty frame between the two slides.
    void theOutputShowsTheLiveSlidesImage()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QList<DeckSlide> slides = pngSlides({Qt::red, Qt::blue});
        QVERIFY(addPresentation(m_services->openId(), "Sermon", slides, -1).ok);
        QQuickWindow *w = audienceOutput();
        QVERIFY(m_services->goLive(0));
        QTRY_COMPARE(shownImage(w), QUrl::fromLocalFile(published(slides[0])));
        QVERIFY(m_live->next());
        QTRY_COMPARE(shownImage(w), QUrl::fromLocalFile(published(slides[1])));
        const QImage frame = w->grabWindow();
        QCOMPARE(QColor(frame.pixel(frame.width() / 2, frame.height() / 2)), QColor(Qt::blue));

        // Clearing the text clears the slide, because the slide is on the content layer.
        m_live->clearText();
        QTRY_COMPARE(shownImage(w), QUrl());
    }

    // A deck dropped on the service, or chosen from its + menu, is converted off the GUI
    // thread and becomes one presentation item named for the file.
    void aDeckIsConvertedAndAddedAsAPresentationItem()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QVERIFY(importer->importDeck(m_services->openId(), deck(3), -1));
        QVERIFY(importer->busy());
        QVERIFY(!importer->importDeck(m_services->openId(), deck(3), -1));   // one at a time
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(importer->deck()->status(), DeckImport::Finished);
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items()[0].toMap().value("title").toString(), QStringLiteral("Sermon"));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 3);
        QVERIFY(QFile::exists(QUrl(m_services->selectedSlides()[2].toMap().value("content").value<Content>().imageUrl()).toLocalFile()));
        QCOMPARE(partials(), QStringList());
        // The import's progress and the fonts it couldn't check or find, which the #348 UI shows.
        QCOMPARE(importer->property("deck").value<DeckImport *>(), importer->deck());
        QVERIFY(!importer->deck()->fontCheckError().isEmpty());
    }

    // A .pptx's speaker notes pass through the import and show in the stage display's notes
    // region while their slide is live (#346).
    void aDecksSpeakerNotesShowOnTheStage()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        Template stage;
        stage.name = "Notes stage";
        stage.kind = TemplateKind::Stage;
        RegionStyle style;
        style.frame = QRectF(0.05, 0.5, 0.9, 0.4);
        TextRegion notes{"notes", "Notes", style, {}};
        notes.source = RegionSource::Notes;
        stage.regions << notes;
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(stage).ok);
        auto *layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        layout->choose(stage.id.toString(QUuid::WithoutBraces));
        QVERIFY(layout->problem().isEmpty());

        using syntheticdeck::notesPage;
        qputenv(fakesoffice::kPdf, QFile::encodeName(writePdf("notes.pdf", 2)));
        const QString pptx = m_decks.filePath("Sermon.pptx");
        QVERIFY(syntheticdeck::write(pptx, syntheticdeck::deckWithNotes({{notesPage({"Tell the story"})}, {}})));
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QVERIFY(importer->importDeck(m_services->openId(), QUrl::fromLocalFile(pptx), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(importer->deck()->status(), DeckImport::Finished);

        QQmlComponent component(m_engine.get(), "Visualis.Ui", "OutputWindow");
        m_output.reset(component.createWithInitialProperties({{"role", "stage"}}));
        auto *w = qobject_cast<QQuickWindow *>(m_output.get());
        QVERIFY2(w, qPrintable(component.errorString()));
        w->setGeometry(0, 0, 640, 360);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w));
        const auto shownNotes = [w] {
            QQuickItem *text = findItem(w->contentItem(), QStringLiteral("stageText_notes"));
            return text ? text->property("text").toString() : QStringLiteral("<no notes region>");
        };

        QVERIFY(m_services->goLive(0));
        QTRY_COMPARE(shownNotes(), QStringLiteral("Tell the story"));
        QVERIFY(m_live->next());
        QTRY_COMPARE(shownNotes(), QString());
    }

    // The importer retries a busy library instead of blocking on it, and adds the slides once the
    // library is free.
    void aBusyLibraryIsTriedAgain()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        importer->setRetry(20, 10'000);
        auto other = std::make_unique<OtherProgram>(libraryFolder());
        QVERIFY(other->holdWriteLock());
        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QTRY_COMPARE_WITH_TIMEOUT(importer->deck()->status(), DeckImport::Finished, 60000);
        QTest::qWait(100);   // shows it doesn't give up early
        QVERIFY(importer->busy());
        QCOMPARE(m_services->items().size(), 0);
        other.reset();
        QTRY_VERIFY(!importer->busy());
        QCOMPARE(m_services->items().size(), 1);
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 2);
    }

    // If the library stays busy past the retry limit, the importer adds nothing and deletes the
    // slides' copies.
    void aLibraryBusyPastTheLimitDropsTheSlides()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        importer->setRetry(20, 200);
        OtherProgram other(libraryFolder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(partials(), QStringList());
        QVERIFY(m_services->report().contains("in use"));
    }

    // Opening another library while a deck or PDF is imported drops it, because its service is in
    // the other library. A PDF needs no converter (#344).
    void anotherLibraryDropsTheDeck_data()
    {
        QTest::addColumn<bool>("isPdf");
        QTest::newRow("deck") << false;
        QTest::newRow("pdf") << true;
    }

    void anotherLibraryDropsTheDeck()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QFETCH(bool, isPdf);
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        const QString firstMedia = mediaFolder();
        QVERIFY(importer->importDeck(m_services->openId(), isPdf ? pdf(2) : deck(2), -1));
        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(QDir(firstMedia + "/.partial").entryList(QDir::Files), QStringList());
        QCOMPARE(m_services->services().size(), 0);
    }

    // A PDF imports with no converter installed and doesn't wait for the converter search.
    void aPdfIsAddedAsAPresentationItemWithNoConverter()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        importer->setConverters(std::nullopt);
        QVERIFY(importer->importDeck(m_services->openId(), pdf(3), -1));
        QCOMPARE(importer->deck()->status(), DeckImport::Rendering);
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(importer->deck()->status(), DeckImport::Finished);
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items()[0].toMap().value("title").toString(), QStringLiteral("Announcements"));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 3);
        QCOMPARE(partials(), QStringList());
    }

    // Smoke test that a deck dropped on the service list reaches DeckImporter::importDeck.
    void aDeckDroppedOnTheServiceIsImported()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        importer();
        QVERIFY(dropOnTheServiceList(deck(2)));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->items().size(), 1, 60000);
        QCOMPARE(m_services->items()[0].toMap().value("kind").toString(), QStringLiteral("presentation"));
    }

    // Smoke test that the + menu's Presentation… item opens a file dialog, and that the deck
    // chosen there reaches DeckImporter::importDeck.
    void presentationInTheAddMenuImportsTheChosenDeck()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        importer();
        const QUrl file = deck(2);
        QQuickWindow *window = loadOperatorWindow();
        QObject *menu = window->findChild<QObject *>("addMenu");
        QVERIFY(menu && QMetaObject::invokeMethod(menu, "open"));
        QObject *menuItem = window->findChild<QObject *>("addPresentation");
        QVERIFY(menuItem);
        QVERIFY(menuItem->property("enabled").toBool());
        QMetaObject::invokeMethod(menuItem, "triggered");
        QObject *dialog = window->findChild<QObject *>("deckDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        // accept() reads the selection from the dialog's own file list, so the test selects the
        // file and emits the signal a real selection emits.
        QMetaObject::invokeMethod(dialog, "close");
        dialog->setProperty("selectedFile", file);
        QMetaObject::invokeMethod(dialog, "accepted");
        QTRY_COMPARE_WITH_TIMEOUT(m_services->items().size(), 1, 60000);
    }

    // On a cut to a slide whose image decodes slowly, the previous slide stays on screen until
    // the new one is ready. The output never shows an empty frame between them.
    void aCutWaitsForTheNextSlidesImage()
    {
        QVERIFY(m_services->createService("Sunday"));
        QList<DeckSlide> slides = pngSlides({Qt::red});
        slides << pngSlides({Qt::blue}, {6000, 4000});   // slow to decode
        QVERIFY(addPresentation(m_services->openId(), "Sermon", slides, -1).ok);
        QQuickWindow *w = audienceOutput();
        QVERIFY(m_services->goLive(0));
        const QUrl first = QUrl::fromLocalFile(published(slides[0]));
        const QUrl second = QUrl::fromLocalFile(published(slides[1]));
        QTRY_COMPARE(shownImage(w), first);
        QVERIFY(m_live->next());
        QElapsedTimer waited;
        waited.start();
        QUrl shown = first;
        while (shown != second && waited.elapsed() < 10'000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
            shown = shownImage(w);
            QVERIFY2(shown == first || shown == second, qPrintable(shown.toString()));
        }
        QCOMPARE(shown, second);
    }

    // The importer reports a deck it can't convert and adds nothing.
    void aFailedConversionIsReported()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        const QUrl file = deck(1);
        qputenv(fakesoffice::kMode, "fail");
        const bool started = importer->importDeck(m_services->openId(), file, -1);
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        qputenv(fakesoffice::kMode, "convert");
        QVERIFY(started);
        QCOMPARE(importer->deck()->status(), DeckImport::Failed);
        QCOMPARE(m_services->items().size(), 0);
        QVERIFY2(m_services->report().startsWith("The presentation \"Sermon\" wasn't added: "),
                 qPrintable(m_services->report()));
        // The full report says what to do (#348).
        QVERIFY2(importer->report().startsWith("The presentation \"Sermon\" wasn't added.\n\nLibreOffice couldn't convert"),
                 qPrintable(importer->report()));
        QVERIFY2(importer->report().endsWith("which needs no converter."), qPrintable(importer->report()));

        // The report goes with its line, so another report line clears it.
        QSignalSpy cleared(importer, &DeckImporter::reportChanged);
        QVERIFY(!m_services->addScripture(m_services->openId(), "not a reference"));
        QCOMPARE(importer->report(), QString());
        QCOMPARE(cleared.size(), 1);
    }

    // A deck that's added with warnings says so on the report line, and its report lists them
    // (#348). An OpenDocument deck's fonts and notes aren't read.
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
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" was added, with warnings: see Details."));
        QVERIFY2(importer->report().startsWith("The presentation \"Sermon\" was added, with warnings.\n\n"
                                               "Couldn't check the deck's fonts: "),
                 qPrintable(importer->report()));
        QVERIFY2(importer->report().contains("Couldn't read the deck's notes: "), qPrintable(importer->report()));

        // A PDF has no fonts or notes to check, so it's added with nothing to report.
        QVERIFY(importer->importDeck(m_services->openId(), pdf(1), -1));
        QCOMPARE(importer->report(), QString());   // cleared as the import starts
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 2);
        QCOMPARE(importer->report(), QString());
    }

    // The operator can cancel a deck while LibreOffice converts it (#348). Nothing is added,
    // nothing is left in media/.partial/, and the report line says it was cancelled.
    void cancellingWhileLibreOfficeRunsAddsNothing()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        const QUrl file = deck(2);
        qputenv(fakesoffice::kMode, "hang");
        const bool started = importer->importDeck(m_services->openId(), file, -1);
        QTest::qWait(200);   // LibreOffice starts off the GUI thread
        importer->cancel();
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        qputenv(fakesoffice::kMode, "convert");
        QVERIFY(started);
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(partials(), QStringList());
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" wasn't added: the import was cancelled."));
        QCOMPARE(importer->report(), QString());
    }

    // While a deck converts, the importer says which stage it's at, and while it draws, which
    // slide (#348).
    void theProgressSaysWhatTheImportIsDoing()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QCOMPARE(importer->progress(), QString());
        qputenv(fakesoffice::kMode, "hang");
        QVERIFY(importer->importDeck(m_services->openId(), deck(2), -1));
        QCOMPARE(importer->progress(), QStringLiteral("Converting \"Sermon\" with LibreOffice…"));
        QSignalSpy changed(importer, &DeckImporter::progressChanged);
        importer->cancel();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(importer->progress(), QStringLiteral("Cancelling…"));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        qputenv(fakesoffice::kMode, "convert");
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

    // A smoke test. While a deck converts, the service pane shows its progress, and its Cancel
    // button reaches DeckImporter::cancel (#348).
    void theCancelButtonCancelsTheDeck()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(!item(window, "deckProgress")->isVisible());
        qputenv(fakesoffice::kMode, "hang");
        const bool started = importer->importDeck(m_services->openId(), deck(1), -1);
        QTRY_VERIFY(item(window, "deckProgress")->isVisible());
        QCOMPARE(item(window, "deckProgressText")->property("text").toString(), importer->progress());
        click(window, "cancelDeckImport");
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        qputenv(fakesoffice::kMode, "convert");
        QVERIFY(started);
        QVERIFY(m_services->report().endsWith("the import was cancelled."));
        QTRY_VERIFY(!item(window, "deckProgress")->isVisible());
    }

    // A smoke test. A deck that wasn't added shows Details… beside the report line, which opens
    // the deck's full report (#348).
    void detailsOpensTheDeckReport()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(!item(window, "deckReportDetails")->isVisible());
        qputenv(fakesoffice::kMode, "fail");
        const bool started = importer->importDeck(m_services->openId(), deck(1), -1);
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        qputenv(fakesoffice::kMode, "convert");
        QVERIFY(started);
        QTRY_VERIFY(item(window, "deckReportDetails")->isVisible());
        click(window, "deckReportDetails");
        QObject *dialog = window->findChild<QObject *>("deckReportDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("report").toString(), importer->report());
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
        qputenv(fakesoffice::kMode, "hang");
        const bool started = importer->reimportDeck(sunday, itemId);
        QTest::qWait(200);   // LibreOffice starts off the GUI thread
        importer->cancel();
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 30000);
        qputenv(fakesoffice::kMode, "convert");
        QVERIFY(started);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon\" wasn't re-imported: the import was cancelled."));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 2);
        QCOMPARE(partials(), QStringList());
    }

    // A drop below the last item records that index. If the list gets shorter while the deck
    // converts, the item still goes in, at the end.
    void aDropPastTheEndAfterTheListShrinksStillAdds()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addHeader(m_services->openId(), "Welcome"));
        QVERIFY(m_services->addHeader(m_services->openId(), "Leftover"));
        const ServiceList::Placement atTheEnd = placement(m_services->openId(), int(m_services->items().size()));
        const QString leftover = m_services->items()[1].toMap().value("id").toString();
        QVERIFY(m_services->removeItem(m_services->openId(), leftover));
        const ServiceStore::Result r = addPresentation(m_services->openId(), "Sermon", convertedSlides({"one"}), atTheEnd);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(m_services->items().size(), 2);
        QCOMPARE(m_services->items()[1].toMap().value("kind").toString(), QStringLiteral("presentation"));
    }

    // A deck goes after the item it was dropped below, even when items above it were removed
    // while it converted. A drop at the top stays at the top.
    void aDropKeepsItsPlaceWhenTheListChanges()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        for (const char *title : {"Welcome", "Song A", "Song B", "Announcements"})
            QVERIFY(m_services->addHeader(sunday, title));
        const ServiceList::Placement belowSongB = placement(sunday, 3);
        const ServiceList::Placement atTheTop = placement(sunday, 0);
        QVERIFY(m_services->removeItem(sunday, m_services->items()[0].toMap().value("id").toString()));
        QVERIFY(addPresentation(sunday, "Sermon", convertedSlides({"one"}), belowSongB).ok);
        QStringList titles;
        for (const QVariant &item : m_services->items())
            titles << item.toMap().value("title").toString();
        QCOMPARE(titles, (QStringList{"Song A", "Song B", "Sermon", "Announcements"}));
        QVERIFY(addPresentation(sunday, "Notices", convertedSlides({"two"}), atTheTop).ok);
        QCOMPARE(m_services->items()[0].toMap().value("title").toString(), QStringLiteral("Notices"));

        // The item it followed was removed too: it goes at the end.
        const ServiceList::Placement belowSongA = placement(sunday, 2);   // Notices, Song A | Song B
        QVERIFY(m_services->removeItem(sunday, m_services->items()[1].toMap().value("id").toString()));
        QVERIFY(addPresentation(sunday, "Offering", convertedSlides({"three"}), belowSongA).ok);
        QCOMPARE(m_services->items().last().toMap().value("title").toString(), QStringLiteral("Offering"));
    }

    // From the + menu, "after the selection" means the item selected when the deck was chosen,
    // and the deck arriving later doesn't take the selection: Return still takes live what the
    // operator selected.
    void aDeckArrivingLaterLeavesTheSelectionAlone()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        for (const char *title : {"Song A", "Song B", "Closing"})
            QVERIFY(m_services->addHeader(sunday, title));
        m_services->select(0);
        const ServiceList::Placement afterSongA = placement(sunday, -1);
        m_services->select(2);
        QVERIFY(addPresentation(sunday, "Sermon", convertedSlides({"one"}), afterSongA).ok);
        QCOMPARE(m_services->items()[1].toMap().value("title").toString(), QStringLiteral("Sermon"));
        QCOMPARE(m_services->selectedIndex(), 3);
        QCOMPARE(m_services->selectedTitle(), QStringLiteral("Closing"));
    }

    // A save that fails after some slides were published rolls back: no item, no presentation,
    // and nothing keeps the published file from the next sweep.
    void aSaveThatFailsMidPublishLeavesNothingBehind()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QList<DeckSlide> slides = convertedSlides({"one", "two"});
        Presentation p;
        p.title = "Sermon";
        p.slides = {PresentationSlide{slides[0].contentHash, mediaFileFor(slides[0].contentHash, "png"), {}},
                    PresentationSlide{"not-a-hash", "no/such/place.png", {}}};
        const ServiceStore::Result r = m_services->addPresentation(m_services->openId(), p, {slides[0].partial, slides[1].partial},
                                                                   ServiceList::Placement{});
        QVERIFY(!r.ok);
        QVERIFY(!r.busy);
        QVERIFY(!r.error.isEmpty());
        QCOMPARE(m_services->items().size(), 0);
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("SELECT count(*) FROM presentation") && q.next());
        QCOMPARE(q.value(0).toInt(), 0);
        // Published, then rolled back: the file stays for the next sweep to remove.
        QVERIFY(QFile::exists(published(slides[0])));
        QVERIFY(!MediaStore(*m_songs->library()).contentHashes()->contains(slides[0].contentHash));
    }

    // A service deleted while its deck converts gets nothing, and the operator is told.
    void aDeckForADeletedServiceIsntAdded()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->createService("Wednesday"));
        QVERIFY(m_services->removeService(sunday));
        const ServiceStore::Result r = addPresentation(sunday, "Sermon", convertedSlides({"one"}), -1);
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("gone"), qPrintable(r.error));
    }

    // Show's tiles say "Blank" over a slide with nothing on it. A presentation slide has its
    // image, so its tile has no caption.
    void aPresentationTileHasNoBlankCaption()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Blank", ""));
        QVERIFY(addPresentation(m_services->openId(), "Sermon", pngSlides({Qt::red}), -1).ok);
        QQuickWindow *window = loadOperatorWindow();
        QQuickItem *blank = serviceTile(window, 0, 0);
        QTRY_VERIFY(findItem(blank, "blankCaption") && findItem(blank, "blankCaption")->isVisible());
        QQuickItem *slide = serviceTile(window, 1, 0);
        QTRY_VERIFY(findItem(slide, "blankCaption") && !findItem(slide, "blankCaption")->isVisible());
    }

    // Decks and PDFs (#344), from the file dialog and from a drop.
    void onlyPresentationsCanBeImported()
    {
        DeckImporter *importer = this->importer();
        QVERIFY(importer->canImport(QUrl::fromLocalFile("/decks/Sermon.pptx")));
        QVERIFY(importer->canImport(QUrl::fromLocalFile("/decks/Sermon.KEY")));
        QVERIFY(importer->canImport(QUrl::fromLocalFile("/decks/Announcements.pdf")));
        QVERIFY(!importer->canImport(QUrl("https://example.com/Announcements.pdf")));
        QVERIFY2(importer->nameFilters().join(' ').contains("*.pdf"), qPrintable(importer->nameFilters().join(' ')));
        QVERIFY(!importer->canImport(QUrl::fromLocalFile("/decks/Sermon.mp4")));
        QVERIFY(!importer->canImport(QUrl("https://example.com/Sermon.pptx")));
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(!importer->importDeck(m_services->openId(), QUrl::fromLocalFile("/decks/Sermon.mp4"), -1));
        QVERIFY(!importer->busy());
    }

    void aConvertedDeckIsPublishedAndAddedAsOneItem()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QList<DeckSlide> slides = convertedSlides({"slide one", "slide two"});

        const ServiceStore::Result r =
            addPresentation(m_services->openId(), "Sermon", slides, -1);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items()[0].toMap().value("kind").toString(), QStringLiteral("presentation"));
        QCOMPARE(m_services->items()[0].toMap().value("title").toString(), QStringLiteral("Sermon"));
        for (const DeckSlide &s : slides) {
            QVERIFY(!QFile::exists(s.partial));
            QVERIFY(QFile::exists(published(s)));
        }

        // When selected, the item shows one tile per slide, each with its image.
        QCOMPARE(m_services->selectedIndex(), -1);   // it doesn't take the selection
        m_services->select(0);
        const QVariantList tiles = m_services->selectedSlides();
        QCOMPARE(tiles.size(), 2);
        QCOMPARE(imageOf(tiles[0]), published(slides[0]));
        QCOMPARE(imageOf(tiles[1]), published(slides[1]));

        // It steps like a song, with each slide's image on the content layer.
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->content().image, published(slides[0]));
        QVERIFY(m_live->next());
        QCOMPARE(m_live->content().image, published(slides[1]));

        // The next library change sweeps files no row uses. The slides' files have rows, so they
        // stay.
        QVERIFY(m_songs->openLibrary(libraryFolder()));
        QVERIFY(m_services->openService(m_services->services()[0].toMap().value("id").toString()));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 2);
        for (const DeckSlide &s : slides)
            QVERIFY(QFile::exists(published(s)));
    }

    // While another program holds the library, addPresentation publishes and saves nothing, so
    // the caller can retry with the same partial copies.
    void aBusyLibraryPublishesNothing()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QList<DeckSlide> slides = convertedSlides({"slide one"});
        {
            OtherProgram other(libraryFolder());
            QVERIFY(other.holdWriteLock());
            const ServiceStore::Result r = addPresentation(m_services->openId(), "Sermon", slides, -1);
            QVERIFY(!r.ok);
            QVERIFY(r.busy);
            QVERIFY(QFile::exists(slides[0].partial));
            QVERIFY(!QFile::exists(published(slides[0])));
            QCOMPARE(m_services->items().size(), 0);
        }
        QVERIFY(addPresentation(m_services->openId(), "Sermon", slides, -1).ok);
        QCOMPARE(m_services->items().size(), 1);
        QVERIFY(QFile::exists(published(slides[0])));
    }

    // A deck that finishes converting after the operator opens another service still goes into
    // the service it was dropped on, in the place it was dropped.
    void aDeckGoesIntoItsServiceEvenWhenAnotherIsOpen()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Welcome"));
        QVERIFY(m_services->addHeader(sunday, "Notices"));
        m_services->select(0);
        const ServiceList::Placement afterWelcome = placement(sunday, -1);
        QVERIFY(m_services->createService("Wednesday"));
        const QList<DeckSlide> slides = convertedSlides({"slide one"});
        QVERIFY(addPresentation(sunday, "Sermon", slides, afterWelcome).ok);
        QCOMPARE(m_services->items().size(), 0);   // Wednesday's
        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_services->items().size(), 3);
        QCOMPARE(m_services->items()[1].toMap().value("kind").toString(), QStringLiteral("presentation"));
    }

    // A deck that lands in a folded section unfolds it, as every add does (#304), so it doesn't
    // arrive unseen. It still leaves the selection alone.
    void aDeckInAFoldedSectionUnfoldsIt()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Sermon"));
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        const QString header = m_services->items()[0].toMap().value("id").toString();
        m_services->setCollapsed(header, true);
        m_services->select(0);
        QCOMPARE(m_services->collapsed(), QStringList{header});
        QVERIFY(addPresentation(sunday, "Sermon slides", convertedSlides({"one"}), placement(sunday, 2)).ok);
        QCOMPARE(m_services->items()[2].toMap().value("kind").toString(), QStringLiteral("presentation"));
        QCOMPARE(m_services->collapsed(), QStringList());
        QCOMPARE(m_services->selectedIndex(), 0);
    }

    // A deck saved again after it was imported marks its item in the service, so the operator
    // sees which deck changed before the service (#347).
    void aChangedDeckIsMarkedOnItsItem()
    {
        m_services->setDeckCheckInterval(20);
        QVERIFY(m_services->createService("Sunday"));
        const QString deck = writeDeckFile("Sermon.pptx");
        addImportedDeck(m_services->openId(), deck, convertedSlides({"one"}));
        QVERIFY(row(0).value("canReimport").toBool());
        QTest::qWait(100);   // shows an unchanged deck isn't marked
        QCOMPARE(row(0).value("deckWarning").toString(), QString());

        saveAgain(deck);
        QTRY_VERIFY(row(0).value("deckWarning").toString().contains("changed"));
    }

    // A presentation that names no deck file can't be imported again.
    void aPresentationWithNoDeckFileCantBeReimported()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(addPresentation(m_services->openId(), "Sermon", convertedSlides({"one"}), -1).ok);
        QVERIFY(!row(0).value("canReimport").toBool());
        QVERIFY(!importer()->reimportDeck(m_services->openId(), row(0).value("id").toString()));
        QVERIFY2(m_services->report().contains("wasn't re-imported"), qPrintable(m_services->report()));
    }

    // Re-importing replaces the item's slides and keeps its place in the service, its title and
    // its settings. The marker goes away because the new slides come from the deck as it is now.
    void reimportingReplacesTheSlidesAndKeepsTheItem()
    {
        m_services->setDeckCheckInterval(20);
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        const QString deck = writeDeckFile("Sermon.pptx");
        const QString itemId = addImportedDeck(sunday, deck, pngSlides({Qt::red, Qt::blue}));
        m_services->select(1);
        QVERIFY(m_services->addText(sunday, "Closing", "Go in peace"));   // after the selected deck
        QCOMPARE(row(1).value("id").toString(), itemId);   // between the two text items
        QVERIFY(m_services->setItemTemplate(sunday, itemId, builtInTitleTemplateId().toString(QUuid::WithoutBraces)));
        const QVariantList before = m_services->items();

        saveAgain(deck);
        QTRY_VERIFY(row(1).value("deckWarning").toString() != "");
        const QList<DeckSlide> slides = pngSlides({Qt::green, Qt::yellow, Qt::white});
        const auto [fresh, partials] = converted(deck, slides);
        const QUuid presentation = m_services->deckSource(sunday, itemId).value().presentation;
        const ServiceStore::Result r = m_services->replacePresentation(presentation, "Sermon", fresh, partials);
        QVERIFY2(r.ok, qPrintable(r.error));

        QTRY_COMPARE(m_services->items(), before);
        m_services->select(1);
        QCOMPARE(m_services->selectedSlides().size(), 3);
        QCOMPARE(imageOf(m_services->selectedSlides()[0]), published(slides[0]));
        QCOMPARE(this->partials(), QStringList());
    }

    // The importer converts the item's deck again from its file and replaces the slides.
    void aChangedDeckIsReimportedFromItsFile()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        m_services->setDeckCheckInterval(20);
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        DeckImporter *importer = this->importer();
        const QUrl file = deck(2);
        QVERIFY(importer->importDeck(sunday, file, -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        const QString itemId = row(0).value("id").toString();

        deck(3);   // the pastor adds a slide
        saveAgain(file.toLocalFile());
        QTRY_VERIFY(row(0).value("deckWarning").toString() != "");
        QVERIFY(importer->reimportDeck(sunday, itemId));
        QVERIFY(importer->busy());
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(row(0).value("id").toString(), itemId);
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 3);
        QTRY_COMPARE(row(0).value("deckWarning").toString(), QString());
        // An OpenDocument deck's fonts and notes aren't read, so it has warnings (#348).
        QCOMPARE(m_services->report(), QStringLiteral("\"Sermon\" was re-imported from its deck, with warnings: see Details."));
        QVERIFY2(importer->report().startsWith("The presentation \"Sermon\" was re-imported, with warnings."),
                 qPrintable(importer->report()));
    }

    // A conversion that fails leaves the item's slides as they were and reports why.
    void aFailedReimportIsReported()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        const QString itemId = addImportedDeck(sunday, deck(1).toLocalFile(), convertedSlides({"one", "two"}));
        DeckImporter *importer = this->importer();
        qputenv(fakesoffice::kMode, "fail");
        const bool started = importer->reimportDeck(sunday, itemId);
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        qputenv(fakesoffice::kMode, "convert");
        QVERIFY(started);
        QVERIFY2(m_services->report().startsWith("The presentation \"Sermon\" wasn't re-imported: "),
                 qPrintable(m_services->report()));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 2);
    }

    // A smoke test. A changed deck's item shows the warning marker, and the item menu's Re-import
    // deck action reaches DeckImporter::reimportDeck. The conversion fails, so this test also runs
    // where PDF pages aren't drawn.
    void reimportDeckInTheItemMenuReimportsTheDeck()
    {
        m_services->setDeckCheckInterval(20);
        QVERIFY(m_services->createService("Sunday"));
        const QString deck = this->deck(1).toLocalFile();
        addImportedDeck(m_services->openId(), deck, convertedSlides({"one"}));
        importer();
        QQuickWindow *window = loadOperatorWindow();
        // The list rebuilds its rows on each change, so the test looks up the marker each time.
        QVERIFY(!item(window, "itemWarning0")->isVisible());
        saveAgain(deck);
        QTRY_VERIFY(item(window, "itemWarning0")->isVisible());

        m_services->pick(0);
        QObject *menu = window->findChild<QObject *>("itemMenu");
        QVERIFY(menu && QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QObject *menuItem = window->findChild<QObject *>("reimportDeck");
        QVERIFY(menuItem);
        QTRY_VERIFY(menuItem->property("enabled").toBool());
        qputenv(fakesoffice::kMode, "fail");
        QMetaObject::invokeMethod(menuItem, "triggered");
        QTRY_VERIFY_WITH_TIMEOUT(m_services->report().contains("wasn't re-imported"), 60000);
        qputenv(fakesoffice::kMode, "convert");
    }
};

FAKESOFFICE_TEST_MAIN(PresentationItemTest, QTEST_MAIN_SETUP())
#include "tst_presentationitem.moc"
