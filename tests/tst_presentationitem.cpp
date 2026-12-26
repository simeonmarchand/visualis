#include "deck/deckimport.h"
#include "deck/deckimporter.h"
#include "deck/deckreport.h"
#include "library/deckwatch.h"
#include "deckharness.h"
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
#include "testbuild.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMimeData>
#include <QPageSize>
#include <QPainter>
#include <QQmlComponent>
#include <QPdfWriter>
#include <QSemaphore>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QtTest>

using namespace visualis;

// A deck converted to slide images becomes a presentation item in the service (#345). One
// step publishes the slides into media/ and saves them with the item. The item then shows
// and steps like a song.
class PresentationItemTest : public DeckHarness
{
    Q_OBJECT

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

    // The image of the layer that the next slide loads into.
    static QQuickItem *incomingImage(QQuickWindow *w)
    {
        auto *layer = w->findChild<QObject *>("audienceLyrics");
        const char *name = layer->property("showingA").toBool() ? "lyricsBImage" : "lyricsAImage";
        return w->findChild<QQuickItem *>(name);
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

private slots:
    void initTestCase()
    {
        allowForLowPriorityThreads();
        qputenv(fakesoffice::kMode, "convert");
    }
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
        convertDecksTo(2);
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

    // A folder of slide images becomes one presentation item named for the folder, with no
    // converter (#515). The report lists the skipped files and says the slides have no speaker notes.
    void aFolderOfSlideImagesIsAddedAsAPresentationItem()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        importer->setConverters(std::nullopt);
        const QUrl folder = imageFolder("Easter 2027.final", 3);
        QFile other(folder.toLocalFile() + "/notes.txt");
        QVERIFY(other.open(QIODevice::WriteOnly) && other.write("not a slide") > 0);
        other.close();
        QVERIFY(importer->canImport(folder));
        // Finder adds a trailing slash to a folder's URL.
        QVERIFY(importer->importDeck(m_services->openId(), QUrl::fromLocalFile(folder.toLocalFile() + "/"), -1));
        QCOMPARE(importer->deck()->status(), DeckImport::Rendering);
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(row(0).value("title").toString(), QStringLiteral("Easter 2027.final"));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 3);
        QCOMPARE(partials(), QStringList());
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Easter 2027.final\" was added, with warnings."));
        QCOMPARE(m_services->reportDetails(), m_services->report() + "\n\n" + imageFolderWarnings({"notes.txt"}));
    }

    // Keynote can save a deck as a package, which is a folder named Sermon.key that holds preview
    // images. The importer doesn't treat the package as a folder of slide images, so the previews
    // never become slides.
    void aKeynotePackageIsntTakenAsSlideImages()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        const QUrl package = imageFolder("Sermon.key", 2);
        // Finder adds a trailing slash to a folder's URL.
        const QUrl dragged = QUrl::fromLocalFile(package.toLocalFile() + "/");
        for (const QUrl &url : {package, dragged}) {
            QVERIFY2(!importer->canImport(url), qPrintable(url.toString()));
            QVERIFY2(!importer->importDeck(m_services->openId(), url, -1), qPrintable(url.toString()));
            QVERIFY(!importer->busy());
        }
    }

    // Any other macOS package, such as an app or a Pages document with preview images, is a
    // file to the operator, so its images never become slides either.
    void aMacPackageIsntTakenAsSlideImages()
    {
#ifndef Q_OS_MACOS
        QSKIP("packages are a macOS idea");
#endif
        DeckImporter *importer = this->importer();
        const QUrl package = imageFolder("Thing.app", 1);
        QVERIFY(!importer->canImport(package));
        QVERIFY(!importer->canImport(QUrl::fromLocalFile(package.toLocalFile() + "/")));
    }

    // The importer refuses a folder with no slide images, and the message says it has none.
    void aFolderWithNoSlideImagesIsRefused()
    {
        QVERIFY(m_services->createService("Sunday"));
        DeckImporter *importer = this->importer();
        const QUrl folder = imageFolder("Empty", 0);
        QVERIFY(importer->importDeck(m_services->openId(), folder, -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(m_services->items().size(), 0);
        QCOMPARE(m_services->report(),
                 QStringLiteral("The presentation \"Empty\" wasn't added: \"Empty\" has no PNG or JPEG slide images."));
    }

    // #354: a look that hangs, as on a network volume that stopped answering, makes the watch
    // stalled after two intervals, so the pre-service check stops vouching for its old states. The
    // look finishing ends the stall and records when.
    void aHungDeckLookStallsTheWatchUntilItFinishes()
    {
        DeckWatch watch;
        watch.setInterval(20);
        // Shared, as a look's thread can outlive this test.
        struct Gate {
            QSemaphore hung;
            std::atomic<int> looks = 0;
        };
        const auto gate = std::make_shared<Gate>();
        watch.setLook([gate](const DeckSource &) {
            if (gate->looks++ > 0)
                gate->hung.acquire();   // every look after the first hangs until the test lets it go
            return DeckState::Unchanged;
        });
        QSignalSpy changed(&watch, &DeckWatch::changed);
        const QUuid item = QUuid::createUuid();
        watch.watch({DeckSource{item, QUuid::createUuid(), "Sermon", "/Volumes/Church/Sermon.pptx", {}}});
        QTRY_COMPARE(watch.state(item), DeckState::Unchanged);
        const QDateTime firstLook = watch.lastLooked();
        QVERIFY(firstLook.isValid());

        QTRY_VERIFY(watch.stalled());
        QVERIFY(changed.count() >= 2);   // the first state, then the stall
        QCOMPARE(watch.lastLooked(), firstLook);
        QCOMPARE(watch.state(item), DeckState::Unchanged);   // the old answer, kept

        gate->hung.release(1000);   // every look from now on finishes
        QTRY_VERIFY(!watch.stalled());
        QVERIFY(watch.lastLooked() >= firstLook);
    }

    // Re-import (#347) reads the same folder again. A slide added to the folder shows as a change,
    // and the item gets the new slides.
    void aFolderOfSlideImagesIsReimportedFromTheSameFolder()
    {
        m_services->setDeckCheckInterval(20);
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        DeckImporter *importer = this->importer();
        QVERIFY(importer->importDeck(sunday, imageFolder("Sermon", 2), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        const QString itemId = row(0).value("id").toString();
        QCOMPARE(row(0).value("canReimport").toBool(), true);

        imageFolder("Sermon", 3);   // the pastor exports again with one more slide
        QTRY_VERIFY(row(0).value("deckWarning").toString() != "");
        QVERIFY(importer->reimportDeck(sunday, itemId));
        QTRY_VERIFY_WITH_TIMEOUT(!importer->busy(), 60000);
        QCOMPARE(row(0).value("id").toString(), itemId);
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 3);
        QTRY_COMPARE(row(0).value("deckWarning").toString(), QString());
        QCOMPARE(m_services->report(), QStringLiteral("\"Sermon\" was re-imported from its deck, with warnings."));
    }

    // Smoke test that a folder of slide images dropped on the service list reaches
    // DeckImporter::importDeck (#515).
    void aFolderDroppedOnTheServiceIsImported()
    {
        QVERIFY(m_services->createService("Sunday"));
        importer();
        QVERIFY(dropOnTheServiceList(imageFolder("Sermon", 2)));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->items().size(), 1, 60000);
        QCOMPARE(row(0).value("kind").toString(), QStringLiteral("presentation"));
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

    // Smoke test that the + menu's Presentation through PDF… item reaches
    // DeckImporter::importDeckThroughPdf (#618). The item's name tells the two routes apart.
    void presentationThroughPdfInTheAddMenuImportsTheChosenDeck()
    {
#ifndef Q_OS_MACOS
        QSKIP("PDF pages are drawn on macOS only (pdfpages.h)");
#endif
        QVERIFY(m_services->createService("Sunday"));
        importer();
        const QUrl file = deck(2);
        const QString runs = m_decks.filePath("runs.log");
        qputenv(fakesoffice::kRuns, QFile::encodeName(runs));
        const auto stopLogging = qScopeGuard([] { qunsetenv(fakesoffice::kRuns); });
        QQuickWindow *window = loadOperatorWindow();
        QObject *menu = window->findChild<QObject *>("addMenu");
        QVERIFY(menu && QMetaObject::invokeMethod(menu, "open"));
        QObject *menuItem = window->findChild<QObject *>("addPresentationThroughPdf");
        QVERIFY(menuItem);
        QVERIFY(menuItem->property("enabled").toBool());
        QMetaObject::invokeMethod(menuItem, "triggered");
        QObject *dialog = window->findChild<QObject *>("pdfRouteDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QMetaObject::invokeMethod(dialog, "close");
        dialog->setProperty("selectedFile", file);
        QMetaObject::invokeMethod(dialog, "accepted");
        QTRY_COMPARE_WITH_TIMEOUT(m_services->items().size(), 1, 60000);
        QCOMPARE(m_services->report(), QStringLiteral("The presentation \"Sermon (PDF)\" was added."));
        QFile log(runs);
        QVERIFY(log.open(QIODevice::ReadOnly));
        QCOMPARE(log.readAll(), QByteArray("pdf\n"));
    }

    // Smoke test that the + menu's Folder of slide images… item opens a folder dialog, and that
    // the folder chosen there reaches DeckImporter::importDeck (#515).
    void slideImagesInTheAddMenuImportsTheChosenFolder()
    {
        QVERIFY(m_services->createService("Sunday"));
        importer();
        const QUrl folder = imageFolder("Sermon", 2);
        QQuickWindow *window = loadOperatorWindow();
        QObject *menu = window->findChild<QObject *>("addMenu");
        QVERIFY(menu && QMetaObject::invokeMethod(menu, "open"));
        QObject *menuItem = window->findChild<QObject *>("addSlideImages");
        QVERIFY(menuItem);
        QVERIFY(menuItem->property("enabled").toBool());
        QMetaObject::invokeMethod(menuItem, "triggered");
        QObject *dialog = window->findChild<QObject *>("slideImagesDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", folder));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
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
        QQuickItem *incoming = incomingImage(w);
        QVERIFY(incoming);
        QVERIFY(m_live->next());
        // The cut started while the image was still decoding, so the frames below test the wait
        // for the decode.
        QCOMPARE(incoming->property("status").toInt(), 2 /* Image.Loading */);
        // Under ASan on a loaded Mac, the decode took over 10 seconds (#500).
        QElapsedTimer waited;
        waited.start();
        QUrl shown = first;
        while (shown != second && waited.elapsed() < 60'000) {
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
        // The details start with the report line, followed by the advice (#348).
        QCOMPARE(m_services->reportDetails(), m_services->report() + "\n\n" + deckAdvice(DeckFailure::ConverterFailed));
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
        const ServiceStore::Result r = m_services->replacePresentation(presentation, fresh, partials);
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
        QCOMPARE(m_services->report(), QStringLiteral("\"Sermon\" was re-imported from its deck."));
        QCOMPARE(m_services->reportDetails(), QString());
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
