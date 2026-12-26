#include "background/backgroundplayer.h"
#include "library/library.h"
#include "library/medialibrary.h"
#include "library/slideexporter.h"
#include "library/songeditor.h"
#include "media/mediafiles.h"
#include "outputharness.h"
#include "output/outputcontroller.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QCryptographicHash>
#include <QFont>
#include <QFontInfo>

#include "otherprogram.h"
#include "testbuild.h"

using namespace visualis;
using namespace std::chrono_literals;

// Tests the export of slides as pictures (#606): the drawing, the files and how an export ends.
// tst_slidepictures tests which slides it exports and their names.
class SlideExporterTest : public QObject, OutputHarness
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        allowForLowPriorityThreads();
        QVERIFY(m_dir.isValid());
    }
    void init()
    {
        QVERIFY(startEngine());
        const QString folder = m_dir.filePath(QString::number(++m_n));
        m_out = folder + "-pictures";
        QVERIFY(QDir().mkpath(m_out));
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(folder));
        m_exporter = m_engine->singletonInstance<SlideExporter *>("Visualis.Ui", "SlideExporter");
        QVERIFY(m_exporter);
        // This matches Main.
        m_window = std::make_unique<QQuickWindow>();
        m_window->resize(800, 500);
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "SlideExportCanvas");
        m_canvas.reset(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY2(m_canvas, qPrintable(component.errorString()));
        m_canvas->setParentItem(m_window->contentItem());
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }
    void cleanup()
    {
        m_canvas.reset();
        m_window.reset();
        closeOutputs();
    }

    void aSongsSlidesBecomePictures()
    {
        Song song = textSong("Joy/Peace", {"Joy to the world", "The Lord is come"});
        song.defaultBackground = BackgroundRef::solid("#204060");
        QVERIFY(exportSong(save(song)));
        QVERIFY(m_exporter->running());
        QCOMPARE(m_exporter->title(), QString("Exporting the song's slides"));
        QTRY_VERIFY(!m_exporter->running());

        QCOMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(m_exporter->title(), QString("Slides exported"));
        QCOMPARE(m_exporter->report(), QString("Exported 2 pictures."));
        QVERIFY(!m_exporter->hasProblems());
        QCOMPARE(m_exporter->folder(), m_out + "/Visualis Slides Joy-Peace");
        QCOMPARE(files(), (QStringList{"1 Verse.png", "2 Verse.png"}));
        for (const QString &name : files()) {
            const QImage image = picture(name);
            QCOMPARE(image.size(), QSize(1920, 1080));
            QVERIFY(!image.hasAlphaChannel());
            QCOMPARE(image.pixelColor(10, 10), QColor("#204060"));
            QVERIFY(hasWhite(image));
        }
        QVERIFY(picture("1 Verse.png") != picture("2 Verse.png"));
    }

    void aPictureMatchesTheAudienceOutput()
    {
        if (qApp->devicePixelRatio() != 1)
            QSKIP("the output's window would have more pixels than the picture");
        Song song = textSong("Joy", {"Joy to the world\nThe Lord is come"});
        song.defaultBackground = BackgroundRef::solid("#204060");
        song = save(song);
        QVERIFY(exportSong(song));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);

        QQuickWindow *audience = output("audience");
        m_live->show(liveSong(song, {}, m_songs->templates(), {}), 0);
        QTRY_COMPARE(audience->grabWindow().pixelColor(10, 10), QColor("#204060"));
        QVERIFY(hasWhite(picture("1 Verse.png")));   // its text
        QTRY_VERIFY(audience->grabWindow().convertToFormat(QImage::Format_RGB32)
                    == picture("1 Verse.png").convertToFormat(QImage::Format_RGB32));
    }

    // An image has more pixels in the picture than in its thumbnail. An image that a service's slides share is
    // behind every one of them.
    void aStillFillsThePictureInFullSize()
    {
        QImage halves(1600, 900, QImage::Format_RGB32);
        halves.fill(Qt::red);
        for (int y = 0; y < halves.height(); ++y)
            for (int x = 800; x < halves.width(); ++x)
                halves.setPixelColor(x, y, Qt::blue);
        const QUuid still = import(halves, "Halves.png");
        const Song song = save(textSong("Joy", {"One", "Two"}));
        const Service service = saveService({songItem(song), songItem(song)}, BackgroundRef::media(still));
        QVERIFY(exportItem(ExportItem::Kind::Service, service.id, service.title));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);

        QCOMPARE(files(), (QStringList{"1-1 Joy - Verse.png", "1-2 Joy - Verse.png", "2-1 Joy - Verse.png",
                                       "2-2 Joy - Verse.png"}));
        for (const QString &name : files()) {
            const QImage image = picture(name);
            // A thumbnail would blur the edge over several pixels.
            QCOMPARE(image.pixelColor(956, 40), QColor(Qt::red));
            QCOMPARE(image.pixelColor(964, 40), QColor(Qt::blue));
        }
        QCOMPARE(m_exporter->report(), QString("Exported 4 pictures."));
    }

    void aVideoGivesItsFirstFrame()
    {
        const QUuid video = import(QFINDTESTDATA("fixtures/media/h264-640x360-30fps-1s.mp4"));
        Song song = textSong("Joy", {""});
        song.defaultBackground = BackgroundRef::media(video);
        QVERIFY(exportSong(save(song)));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        const QColor middle = picture("1 Verse.png").pixelColor(480, 270);
#ifdef Q_OS_MACOS
        QVERIFY(middle != QColor(Qt::black));
        QCOMPARE(m_exporter->report(), QString("Exported 1 picture."));
#else
        QCOMPARE(middle, QColor(Qt::black));
        QVERIFY(m_exporter->report().contains("needs macOS"));
#endif
    }

    void aDecksSlidesShowTheirPictures()
    {
        QImage green(1280, 720, QImage::Format_RGB32);
        green.fill(Qt::green);
        const Presentation deck = saveDeck("Sermon", {pngOf(green), "not a picture"});
        QVERIFY(exportItem(ExportItem::Kind::Presentation, deck.id, deck.title));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(files(), (QStringList{"1 Sermon.png", "2 Sermon.png"}));
        QCOMPARE(picture("1 Sermon.png").pixelColor(960, 540), QColor(Qt::green));
        QCOMPARE(m_exporter->report(), QString("Exported 2 pictures.\nSome things aren't in the pictures:\n"
                                               "Sermon, slide 2: its picture is missing or damaged"));
        QVERIFY(m_exporter->hasProblems());
    }

    void aMissingBackgroundIsBlackAndReportedOnce()
    {
        QImage red(64, 36, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QUuid still = import(red, "Cross.png");
        const auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        const MediaCheck file = checkMedia(media->snapshot(), still);
        QVERIFY(file.ok() && QFile::remove(file.path));
        Song song = textSong("Joy", {"One", "Two"});
        song.defaultBackground = BackgroundRef::media(still);
        QVERIFY(exportSong(save(song)));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(picture("2 Verse.png").pixelColor(10, 10), QColor(Qt::black));
        QCOMPARE(m_exporter->report().count("Cross.png"), 1);
        QVERIFY2(m_exporter->report().contains("Joy, slide 1: its background is black."), qPrintable(m_exporter->report()));
    }

    void cancelRemovesTheFolder()
    {
        m_window->hide();   // so the first slide waits
        QVERIFY(exportSong(save(textSong("Joy", {"One"}))));
        QTRY_VERIFY(m_exporter->report().contains("Waiting"));
        QCOMPARE(entries().size(), 1);   // the partial folder
        m_exporter->cancel();
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Cancelled);
        QVERIFY(!m_exporter->needsLook());
        QCOMPARE(m_exporter->report(), QString("The export was cancelled."));
        QVERIFY(m_exporter->folder().isEmpty());
        QCOMPARE(entries(), QStringList());

        m_window->show();
        QVERIFY(exportSong(save(textSong("Joy", {"One"}))));   // the next one works
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
    }

    void quittingRemovesTheFolder()
    {
        m_window->hide();
        QVERIFY(exportSong(save(textSong("Joy", {"One"}))));
        QTRY_COMPARE(entries().size(), 1);
        cleanup();
        QCOMPARE(entries(), QStringList());
    }

    void quittingWhileAVideoIsReadRemovesTheFolder()
    {
        Song song = textSong("Joy", {"One"});
        song.defaultBackground = BackgroundRef::media(import(QFINDTESTDATA("fixtures/media/h264-640x360-30fps-1s.mp4")));
        QVERIFY(exportSong(save(song)));
        QTRY_VERIFY(!entries().isEmpty());
        cleanup();
        QVERIFY2(!entries().join(' ').contains(".partial"), qPrintable(entries().join(' ')));
    }

    // The timer that checks for the window doesn't run between slides that draw quickly.
    void aWaitEndsWithTheFirstSlideAfterTheWindowIsBack()
    {
        SlideExportItem canvas(m_window->contentItem());
        canvas.setSize({64, 36});
        SlideDrawer drawer;
        drawer.setLimits(1min, 0ms);
        drawer.setCanvas(&canvas);
        drawer.begin({64, 36});
        QSignalSpy drawn(&drawer, &SlideDrawer::drawn);
        m_window->hide();
        drawer.draw({}, {});
        QTRY_COMPARE(drawn.size(), 1);
        QVERIFY(drawer.waiting());
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        drawer.draw({}, {});
        QVERIFY(!drawer.waiting());
        QTRY_COMPARE(drawn.size(), 2);
        QCOMPARE(drawn[1][0].value<QImage>().size(), QSize(64, 36));
    }

    void closingTheLibraryStopsTheExport()
    {
        m_window->hide();
        QVERIFY(exportSong(save(textSong("Joy", {"One"}))));
        QTRY_COMPARE(entries().size(), 1);
        m_songs->closeLibrary();
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Failed);   // the operator didn't cancel it
        QVERIFY(m_exporter->needsLook());
        QCOMPARE(m_exporter->report(), QString("The export stopped because its library was closed."));
        QCOMPARE(entries(), QStringList());
    }

    void aSlideThatTakesTooLongIsReportedAndTheRestAreExported()
    {
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\nimport Visualis.Ui\nSlideExportItem {\n"
                          "width: 1920; height: 1080\n"
                          "loading: SlideExporter.drawer.content.regions.main?.text === 'Slow'\n"
                          "Rectangle { anchors.fill: parent; color: 'teal' }\n}", {});
        std::unique_ptr<SlideExportItem> stuck(qobject_cast<SlideExportItem *>(component.create()));
        QVERIFY2(stuck, qPrintable(component.errorString()));
        stuck->setParentItem(m_window->contentItem());
        m_exporter->drawer()->setCanvas(stuck.get());
        m_exporter->setLimits(1s, 1min);
        QVERIFY(exportSong(save(textSong("Joy", {"One", "Slow", "Three"}))));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(files(), (QStringList{"1 Verse.png", "3 Verse.png"}));
        QCOMPARE(m_exporter->report(), QString("Exported 2 pictures.\nSome things aren't in the pictures:\n"
                                               "Joy, slide 2: it took too long to draw"));
    }

    // macOS draws nothing in a minimized or covered window.
    void anExportWaitsForAHiddenWindow()
    {
        m_exporter->setLimits(100ms, 1min);
        m_window->hide();
        QVERIFY(exportSong(save(textSong("Joy", {"One", "Two"}))));
        const QString waiting = "1 of 2. Waiting: Visualis can only draw the slides while its window can be seen.";
        QTRY_COMPARE(m_exporter->report(), waiting);
        QTest::qWait(500);   // longer than a slide may take in a window that's on screen
        QVERIFY(m_exporter->running());
        QCOMPARE(m_exporter->report(), waiting);
        QStringList reports;
        connect(m_exporter, &SlideExporter::reportChanged, this, [&] { reports << m_exporter->report(); });
        m_exporter->setLimits(1min, 1min);   // for a slow Mac
        m_window->show();
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(files().size(), 2);
        QVERIFY2(!reports.isEmpty() && !reports.contains(waiting), qPrintable(reports.join('\n')));
        QCOMPARE(m_exporter->report(), QString("Exported 2 pictures."));
    }

    // A substitute font draws immediately, so the slide doesn't reach its time limit.
    void aSlideWithAMissingFontIsDrawnInAnother()
    {
        Song song = textSong("Joy", {"One"});
        Template t = m_songs->templates().value(song.defaultTemplate);
        t.id = QUuid();
        t.name = "Missing font";
        t.regions[0].style.fontFamily = "No Such Font 606";
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(t).ok);
        song.defaultTemplate = t.id;
        // The first lookup of any missing font can outlast the wait below on a loaded Mac (#615).
        QFontInfo(QFont(t.regions[0].style.fontFamily)).family();
        QVERIFY(exportSong(save(song)));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(m_exporter->report(), QString("Exported 1 picture."));
        QVERIFY(hasWhite(picture("1 Verse.png")));
    }

    void anExportWhoseWindowStaysHiddenFails()
    {
        m_exporter->setLimits(1min, 200ms);
        m_window->hide();
        QVERIFY(exportSong(save(textSong("Joy", {"One", "Two"}))));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Failed);
        QVERIFY2(m_exporter->report().startsWith("The export failed: none of the slides could be drawn\n"),
                 qPrintable(m_exporter->report()));
        QCOMPARE(m_exporter->report().count("minimized or covered"), 2);
        QCOMPARE(entries(), QStringList());
    }

    void aFileThatCantBeWrittenStopsTheExport()
    {
        m_window->hide();
        QVERIFY(exportSong(save(textSong("Joy", {"One", "Two"}))));
        QTRY_COMPARE(entries().size(), 1);
        QVERIFY(QDir(m_out + '/' + entries().first()).removeRecursively());
        m_window->show();
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Failed);
        QVERIFY2(m_exporter->report().startsWith("The export failed: 1 Verse.png couldn't be written: "),
                 qPrintable(m_exporter->report()));
        QCOMPARE(entries(), QStringList());
    }

    void aFolderThatIsThereIsNeverReplaced()
    {
        const Song song = save(textSong("Joy", {"One"}));
        QVERIFY(QDir(m_out).mkdir("Visualis Slides Joy"));
        QVERIFY(exportSong(song));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(m_exporter->folder(), m_out + "/Visualis Slides Joy 2");
    }

    void onlyOneExportRunsAtATime()
    {
        const Song song = save(textSong("Joy", {"One"}));
        QVERIFY(exportSong(song));
        QVERIFY(!exportSong(song));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QCOMPARE(entries().size(), 1);
        QVERIFY(!m_exporter->exportItem(ExportItem::Kind::Song, song.id.toString(QUuid::WithoutBraces), song.title,
                                        QUrl("https://example.com/")));
    }

    void anItemWithNothingToExportFailsAndSaysWhy()
    {
        QVERIFY(exportItem(ExportItem::Kind::Song, QUuid::createUuid(), "Deleted"));
        QCOMPARE(m_exporter->status(), SlideExporter::Status::Failed);
        QCOMPARE(m_exporter->report(), QString("There are no slides to export.\nDeleted: it isn't in the library any more"));
        QCOMPARE(entries(), QStringList());
    }

    void editsThatArentSavedYetAreNamed()
    {
        const Song song = save(textSong("Joy", {"One"}));
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nSongEditor {}", {});
        const std::unique_ptr<QObject> object(component.create());
        auto *editor = qobject_cast<SongEditor *>(object.get());
        QVERIFY2(editor, qPrintable(component.errorString()));
        editor->setSongId(song.id.toString(QUuid::WithoutBraces));
        OtherProgram other(m_songs->folder());
        QVERIFY(other.holdWriteLock());
        editor->setTitle("New title");
        QVERIFY(exportSong(song));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);
        QVERIFY2(m_exporter->report().endsWith("New title\": the latest changes aren't saved yet"), qPrintable(m_exporter->report()));
    }

    // The service can be live while an export runs.
    void nothingLiveChangesWhileAnExportRuns()
    {
        QQuickWindow *audience = output("audience");
        Song live = textSong("Live", {"On screen"});
        live.defaultBackground = BackgroundRef::solid("#802020");
        m_live->show(libraryItem(live), 0);
        QTRY_COMPARE(audience->grabWindow().pixelColor(10, 10), QColor("#802020"));
        QTest::qWait(LyricsFadeWaitMs);
        const QImage before = audience->grabWindow();
        const Content content = m_live->content();
        auto *player = m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
        QSignalSpy liveChanged(m_live, &LiveState::changed);
        QSignalSpy slots_(player, &BackgroundPlayer::slotsChanged), status(player, &BackgroundPlayer::statusChanged),
            motion(player, &BackgroundPlayer::motionChanged);
        QSignalSpy frames(audience, &QQuickWindow::frameSwapped);

        Song other = textSong("Exported", {"One", "Two", "Three"});
        other.defaultBackground = BackgroundRef::solid("#208020");
        QVERIFY(exportSong(save(other)));
        QTRY_COMPARE(m_exporter->status(), SlideExporter::Status::Done);

        QCOMPARE(frames.size(), 0);
        QCOMPARE(liveChanged.size(), 0);
        QCOMPARE(slots_.size() + status.size() + motion.size(), 0);
        QVERIFY(m_live->content() == content);
        QVERIFY(audience->grabWindow() == before);
    }

private:
    // The text has no shadow, because the tests' renderer can't draw one.
    Song textSong(const QString &title, const QStringList &slides)
    {
        if (m_plain.isNull() || !m_songs->templates().contains(m_plain)) {
            Template t = builtInLyricsTemplate();
            t.id = QUuid();
            t.name = "Plain";
            t.regions[0].style = plainBox();
            auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
            if (!templates->save(t).ok || !m_songs->templates().contains(t.id))
                qFatal("the template wasn't saved");
            m_plain = t.id;
        }
        Song s;
        s.title = title;
        s.defaultTemplate = m_plain;
        s.groups = {Group{QUuid::createUuid(), "Verse", {}, slides}};
        return s;
    }
    Song save(Song song)
    {
        if (!SongStore(*m_songs->library()).saveAlone(song, Library::Transaction::Lock::Wait).ok)
            qFatal("the song wasn't saved");
        return song;
    }
    static ServiceItem songItem(const Song &song)
    {
        ServiceItem item;
        item.kind = ServiceItem::Kind::Song;
        item.title = song.title;
        item.ref = song.id;
        return item;
    }
    Service saveService(const QList<ServiceItem> &items, const BackgroundRef &background)
    {
        Service service;
        service.title = "Sunday";
        service.items = items;
        service.defaultBackground = background;
        if (!ServiceStore(*m_songs->library()).save(service, Library::Transaction::Lock::Wait).ok)
            qFatal("the service wasn't saved");
        return service;
    }
    static QByteArray pngOf(const QImage &image)
    {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return png;
    }
    Presentation saveDeck(const QString &title, const QList<QByteArray> &slides)
    {
        Presentation deck;
        deck.title = title;
        for (const QByteArray &bytes : slides) {
            const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
            const QString file = mediaFileFor(hash, "png"), path = m_songs->library()->mediaPath() + '/' + file;
            QDir().mkpath(QFileInfo(path).path());
            QFile out(path);
            if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size())
                qFatal("the slide wasn't written");
            deck.slides << PresentationSlide{hash, file, QSize(1280, 720), {}};
        }
        Library::Transaction tx(*m_songs->library());
        PresentationStore(*m_songs->library()).write(deck);
        tx.commit();
        return deck;
    }
    // Imports the file and returns its asset's id.
    QUuid import(const QString &path)
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        if (!media->importFiles({QUrl::fromLocalFile(path)}) || !finished.wait(30'000) || media->snapshot().assets.isEmpty())
            qFatal("%s wasn't imported", qPrintable(path));
        return media->snapshot().assets.cbegin().key();
    }
    QUuid import(const QImage &image, const QString &name)
    {
        QTemporaryDir in;
        image.save(in.filePath(name));
        return import(in.filePath(name));
    }
    bool exportItem(ExportItem::Kind kind, const QUuid &id, const QString &title)
    {
        return m_exporter->exportItem(kind, id.toString(QUuid::WithoutBraces), title, QUrl::fromLocalFile(m_out));
    }
    bool exportSong(const Song &song) { return exportItem(ExportItem::Kind::Song, song.id, song.title); }
    // The contents of the folder that the operator picked.
    QStringList entries() const { return QDir(m_out).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); }
    QStringList files() const { return QDir(m_exporter->folder()).entryList(QDir::Files, QDir::Name); }
    QImage picture(const QString &name) const { return QImage(m_exporter->folder() + '/' + name); }
    static bool hasWhite(const QImage &image)
    {
        for (int y = 0; y < image.height(); y += 2)
            for (int x = 0; x < image.width(); x += 2)
                if (image.pixelColor(x, y) == QColor(Qt::white))
                    return true;
        return false;
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_out;
    QUuid m_plain;
    SongLibrary *m_songs = nullptr;
    SlideExporter *m_exporter = nullptr;
    std::unique_ptr<QQuickWindow> m_window;   // stands for the operator window
    std::unique_ptr<QQuickItem> m_canvas;
};

QTEST_MAIN(SlideExporterTest)
#include "tst_slideexporter.moc"
