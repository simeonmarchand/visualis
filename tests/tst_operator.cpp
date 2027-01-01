#include "background/backgroundplayer.h"
#include "input/inputmappings.h"
#include "library/cclilicense.h"
#include "library/churchlogo.h"
#include "library/backup.h"
#include "library/grouplibrary.h"
#include "library/librarybackup.h"
#include "library/libraryexporter.h"
#include "library/slideexporter.h"
#include "library/libraryimporter.h"
#include "library/librarylocation.h"
#include "library/libraryrestore.h"
#include "library/medialibrary.h"
#include "library/missingmediasearch.h"
#include "media/mediaresolve.h"
#include "output/outputcontroller.h"
#include "output/outputmasks.h"
#include "output/previewlayout.h"
#include "output/testpattern.h"
#include "library/servicelist.h"
#include "library/sheetprinter.h"
#include "library/songlibrary.h"
#include "library/templateeditor.h"
#include "library/templatelibrary.h"
#include "library/library.h"
#include "library/libraryexport.h"
#include "library/libraryfiles.h"
#include "pco/planimport.h"
#include "pco/planimporter.h"
#include "pco/songlink.h"
#include "scripture/biblelibrary.h"
#include "service/servicestore.h"
#include "service/servicejson.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "live/commands.h"
#include "live/livestate.h"
#include "live/slidelabels.h"
#include "propresenterbytes.h"
#include "song/songlimits.h"
#include "ui/secondclickfilter.h"

#include <QFont>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <algorithm>

#include "operatorharness.h"
#include "contrast.h"
#include "otherprogram.h"
#include "unreadabletable.h"
#include "fakeplanningcenter.h"
#include "fakemidibackend.h"
#include "midi/midiinputs.h"
#include "testpco.h"
#include "testbuild.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QStringList titles(const QVariantList &list)
{
    QStringList out;
    for (const QVariant &s : list)
        out << s.toMap().value("title").toString();
    return out;
}

// Exports a library holding one song, "Imported Hymn", into `parent`. Returns the export's folder.
QString exportOneSong(const QString &parent)
{
    QTemporaryDir other;
    std::unique_ptr<Library> library = Library::open(other.path()).library;
    if (!library)
        return {};
    Song song;
    song.title = "Imported Hymn";
    song.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {"a line"}}};
    if (!SongStore(*library).saveAlone(song, Library::Transaction::Lock::Wait).ok)
        return {};
    const LibraryExportResult result = exportLibrary(library->databasePath(), library->mediaPath(), parent,
                                                     QDateTime::currentDateTimeUtc());
    return result.ok() ? result.folder : QString();
}

} // namespace

class OperatorTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init() { QVERIFY(initHarness()); }

    void cleanup()
    {
        m_engine.reset();
        // The backup tests (#350) choose a temporary folder that is deleted after they finish.
        QSettings().remove("backup");
        // A mask (#436) would hide part of the outputs in the tests after this one.
        for (const char *role : {"audience", "stage"})
            QSettings().remove(QStringLiteral("outputs/%1-mask").arg(role));
    }

    void aNewLibraryIsEmpty()
    {
        QVERIFY(m_songs->error().isEmpty());
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(m_songs->selectedSlides().isEmpty());
    }

    void pastedLyricsBecomeASelectedSongWithTwoLineSlides()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QCOMPARE(titles(m_songs->songs()), QStringList{"Amazing Grace"});
        QCOMPARE(m_songs->selectedTitle(), QStringLiteral("Amazing Grace"));
        const QVariantList slides = m_songs->selectedSlides();
        QCOMPARE(slides.size(), 3);   // the 4-line verse splits in two
        QCOMPARE(slides[0].toMap().value("text").toString(),
                 QStringLiteral("Amazing grace how sweet the sound\nThat saved a wretch like me"));
        QCOMPARE(slides[2].toMap().value("groupLabel").toString(), QStringLiteral("Chorus"));
        QVERIFY(!slides[2].toMap().value("groupColor").toString().isEmpty());
        QVERIFY(m_songs->report().contains("Created"));
    }

    void pastingNeedsATitleAndLyrics()
    {
        QVERIFY(!m_songs->createFromPaste("", kLyrics));
        QVERIFY(!m_songs->createFromPaste("Title", "  \n"));
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(!m_songs->report().isEmpty());
    }

    void searchMatchesEveryWordIgnoringCase()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QVERIFY(m_songs->createFromPaste("Grace Alone", kLyrics));
        QVERIFY(m_songs->createFromPaste("Holy Spirit", kLyrics));
        m_songs->setSearch("grace");
        QCOMPARE(titles(m_songs->songs()), (QStringList{"Amazing Grace", "Grace Alone"}));
        m_songs->setSearch("GRACE amaz");
        QCOMPARE(titles(m_songs->songs()), QStringList{"Amazing Grace"});
        m_songs->setSearch("");
        QCOMPARE(m_songs->songs().size(), 3);
    }

    // The service's song picker has its own search, so the sidebar's filter stays as the
    // operator left it (#341). The sidebar's filter also filters the service's items.
    void songsMatchingSearchesWithoutTheSharedSearch()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QVERIFY(m_songs->createFromPaste("Grace Alone", kLyrics));
        QVERIFY(m_songs->createFromPaste("Holy Spirit", kLyrics));
        m_songs->setSearch("holy");
        QSignalSpy changed(m_songs, &SongLibrary::songsChanged);
        QCOMPARE(titles(m_songs->songsMatching("GRACE")), (QStringList{"Amazing Grace", "Grace Alone"}));
        QCOMPARE(titles(m_songs->songsMatching("grace amaz")), QStringList{"Amazing Grace"});
        QCOMPARE(m_songs->songsMatching("").size(), 3);
        QVERIFY(m_songs->songsMatching("nothing like it").isEmpty());
        QCOMPARE(m_songs->search(), QStringLiteral("holy"));
        QCOMPARE(titles(m_songs->songs()), QStringList{"Holy Spirit"});
        QCOMPARE(changed.count(), 0);
    }

    void importsVisualisSongExports()
    {
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(FIXTURES_DIR "/songs")));
        QVERIFY(waitForImport());
        QCOMPARE(titles(m_songs->songs()), (QStringList{"Amazing Grace", "Holy, Holy, Holy"}));
        QVERIFY(m_songs->report().startsWith("Imported 2 songs"));
    }

    // #68: what the import noticed reaches the operator, not just the counts.
    void songImportWarningsAreReported()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));   // same title, another song
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(FIXTURES_DIR "/songs")));
        QVERIFY(waitForImport());
        QVERIFY2(m_songs->report().contains("Amazing Grace") && m_songs->report().contains("both are kept"),
                 qPrintable(m_songs->report()));
    }

    void proPresenterImportWarningsAreReported()
    {
        QVERIFY(m_songs->importProPresenter(QUrl::fromLocalFile(FIXTURES_DIR "/propresenter")));
        QVERIFY(waitForImport());
        QVERIFY2(m_songs->report().startsWith("Imported 1 songs from ProPresenter."), qPrintable(m_songs->report()));
        QVERIFY2(m_songs->report().contains("Missing Group.pro: 1 arrangement step(s) pointed at groups that don't exist"),
                 qPrintable(m_songs->report()));
    }

    void importReportEndsWithTheWarnings()
    {
        const SongLibrary::ImportSummary s{{}, {"A"}, {}, {{"bad.json", "truncated"}}, {"a.json: one", "b.json: two"}};
        QCOMPARE(SongLibrary::importReport(s),
                 QStringLiteral("Imported 1 songs.\nCouldn't read bad.json: truncated\na.json: one\nb.json: two"));
    }

    void aLongReportIsSummarized()
    {
        QCOMPARE(SongLibrary::summarizeReport("a\nb\nc", 6), QStringLiteral("a\nb\nc"));
        QCOMPARE(SongLibrary::summarizeReport("1\n2\n3\n4\n5\n6", 6), QStringLiteral("1\n2\n3\n4\n5\n6"));
        QCOMPARE(SongLibrary::summarizeReport("1\n2\n3\n4\n5\n6\n7\n8\n9", 6),
                 QStringLiteral("1\n2\n3\n4\n5\n…and 4 more (see Details)"));
    }

    // Hundreds of warnings stay a few lines in the narrow pane, with the full list behind
    // Details.
    void manyWarningsDontSwampTheLibraryPane()
    {
        // The same 300 titles twice, as different songs: every one of the second set clashes.
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(writeSongFiles(300))));
        QVERIFY(waitForImport());
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(writeSongFiles(300))));
        QVERIFY(waitForImport());
        QVERIFY2(m_songs->report().count("both are kept") == 300, qPrintable(m_songs->report().left(300)));

        QQuickWindow *window = loadOperatorWindow();
        auto *label = window->findChild<QQuickItem *>("libraryReport");
        QVERIFY(label);
        QCOMPARE(label->property("text").toString(), m_songs->reportSummary());
        QVERIFY(m_songs->reportSummary().contains("…and 296 more"));
        QVERIFY(label->property("lineCount").toInt() <= 10);
        QVERIFY2(label->height() < 250, qPrintable(QString::number(label->height())));

        auto *details = window->findChild<QQuickItem *>("libraryReportDetails");
        QVERIFY(details && details->isVisible());
        click(window, details);
        auto *dialog = window->findChild<QObject *>("libraryReportDialog");
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->findChild<QObject *>("libraryReportText")->property("text").toString(), m_songs->report());
    }

    void aShortReportHasNoDetailsButton()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(!window->findChild<QQuickItem *>("libraryReportDetails")->isVisible());
    }

    // Smoke test. The × closes the song list's message, and the next result shows, even with the
    // same words (#619).
    void theSongListsMessageCloses()
    {
        QVERIFY(!m_songs->createFromPaste("", ""));
        const QString refused = m_songs->report();
        QVERIFY(!refused.isEmpty());
        QQuickWindow *window = loadOperatorWindow();
        QTRY_VERIFY(item(window, "libraryReport")->isVisible());
        QVERIFY(waitForReportLine(window, "libraryReport"));
        click(window, "libraryReportClose");
        QCOMPARE(m_songs->report(), QString());
        QTRY_VERIFY(!item(window, "libraryReport")->isVisible());
        QVERIFY(!item(window, "libraryReportClose")->isVisible());

        QVERIFY(!m_songs->createFromPaste("", ""));
        QCOMPARE(m_songs->report(), refused);
        QTRY_VERIFY(item(window, "libraryReport")->isVisible());
    }

    // While an import runs, the line is its progress, which has nothing to close (#619).
    void anImportsProgressHasNoClose()
    {
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(writeSongFiles(300))));
        QTRY_VERIFY(item(window, "libraryReport")->isVisible());
        QVERIFY(m_songs->importing());
        QVERIFY(!item(window, "libraryReportClose")->isVisible());
        QVERIFY(waitForImport());
        QTRY_VERIFY(item(window, "libraryReportClose")->isVisible());
    }

    // #97: deleting media a service shows names the service before anything is removed.
    void deletingMediaAServiceUsesAsksFirst()
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QVERIFY(media);
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(in.filePath("Sunrise.png")));
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        QVERIFY(media->importFiles({QUrl::fromLocalFile(in.filePath("Sunrise.png"))}));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(media->assets().size(), 1);
        const QString id = media->assets()[0].toMap().value("id").toString();

        Service s;
        s.title = "Easter Sunday";
        ServiceItem item;
        item.kind = ServiceItem::Kind::Media;
        item.title = "Sunrise";
        item.ref = QUuid::fromString(id);
        s.items << item;
        QVERIFY(ServiceStore(*m_songs->library()).save(s).ok);

        QQuickWindow *window = loadOperatorWindow();
        QObject *dialog = window->findChild<QObject *>("mediaDeleteDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QString, id), Q_ARG(QString, "Sunrise.png")));
        QTRY_VERIFY(dialog->property("visible").toBool());
        const QString text = window->findChild<QObject *>("mediaDeleteText")->property("text").toString();
        QVERIFY2(text.contains("Easter Sunday"), qPrintable(text));
        QCOMPARE(media->assets().size(), 1);   // nothing gone while it asks

        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(media->assets().isEmpty());
    }

    // #98: the background is picked from the media library and plays from the library's file.
    // One whose file has gone is refused with a warning, and what was showing stays.
    void aBackgroundIsPickedFromTheMediaLibrary()
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        auto *player = m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
        QVERIFY(media && player);
        QTemporaryDir in;
        for (const auto &[name, color] : {std::pair{"Sunrise.png", Qt::red}, std::pair{"Cross.png", Qt::blue}}) {
            QImage image(64, 36, QImage::Format_RGB32);
            image.fill(color);
            QVERIFY(image.save(in.filePath(name)));
        }
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        QVERIFY(media->importFiles({QUrl::fromLocalFile(in.path())}));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(media->assets().size(), 2);
        const QString cross = media->assets()[0].toMap().value("id").toString();
        const QString sunrise = media->assets()[1].toMap().value("id").toString();

        QQuickWindow *window = loadOperatorWindow();
        QObject *picker = window->findChild<QObject *>("backgroundPicker");
        QVERIFY(picker);
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, sunrise)));
        QCOMPARE(m_live->backgroundId(), sunrise);
        QTRY_COMPARE_WITH_TIMEOUT(player->showing().mediaAsset(), QUuid::fromString(sunrise), 5000);
        QCOMPARE(player->status(), QStringLiteral("Showing a still"));

        // Its file goes missing from the media folder: picking it warns and keeps Sunrise.
        QVERIFY(QFile::remove(checkMedia(media->snapshot(), QUuid::fromString(cross)).path));
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, cross)));
        QCOMPARE(m_live->backgroundId(), sunrise);
        QCOMPARE(player->showing().mediaAsset(), QUuid::fromString(sunrise));
        auto *alert = window->findChild<QQuickItem *>("backgroundAlert");
        QTRY_VERIFY(alert->isVisible());
        QVERIFY2(alert->property("text").toString().contains("Cross.png"), qPrintable(alert->property("text").toString()));
    }

    // The picker's Color button (#399) picks a solid color through the color dialog. The color goes
    // where a media choice goes, which here is the live background.
    void thePickersColorButtonChoosesASolidColor()
    {
        QQuickWindow *window = loadOperatorWindow();
        QObject *picker = window->findChild<QObject *>("backgroundPicker");
        QVERIFY(picker);
        QVERIFY(QMetaObject::invokeMethod(picker, "open"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QObject *button = picker->findChild<QObject *>("colorBackground");
        auto *dialog = picker->findChild<QObject *>("backgroundColorDialog");
        QVERIFY(button && dialog);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        dialog->setProperty("selectedColor", QColor("#336699"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(m_live->backgroundId(), QStringLiteral("#336699"));
        QTRY_VERIFY(!picker->property("visible").toBool());
    }

    // #493: the live background picker closes on the first click of a double-click on a background.
    // The second click must not reach the item under the picker, such as a slide tile in Show.
    void aDoubleClickThatClosesTheBackgroundPickerDoesNothingUnderIt()
    {
        const QString sunrise = importStill("Sunrise.png");
        QVERIFY(!sunrise.isEmpty());

        QQuickWindow *window = liveOperatorWindow();
        QObject *picker = window->findChild<QObject *>("backgroundPicker");
        QVERIFY(picker);
        QVERIFY(QMetaObject::invokeMethod(picker, "open"));
        QTRY_VERIFY(picker->property("opened").toBool());
        QQuickItem *choices = popupItem(picker, "backgroundChoices");
        QVERIFY(choices);
        QQuickItem *tile = nullptr;
        QTRY_VERIFY((tile = placedItem(choices, 0)));
        QObject *counter = coverWithPressCounter(window);

        QTest::mouseDClick(window, Qt::LeftButton, {}, centreOf(*tile));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(m_live->backgroundId(), sunrise);
        QCOMPARE(counter->property("presses").toInt(), 0);
    }

    // #493: the plan picker's service-type list sets its own popup, so the list declares the guard
    // itself. No test can pick a service type without Planning Center, so this test only checks that
    // the list declares the guard.
    void thePlanPickersServiceTypeListIsGuarded()
    {
        QQuickWindow *window = loadOperatorWindow();
        QObject *types = window->findChild<QObject *>("serviceTypes");
        QVERIFY(types);
        auto *popup = types->property("popup").value<QObject *>();
        QVERIFY(popup);
        QVERIFY(popup->findChild<SecondClickFilter *>());
    }

    void goLiveShowsTheSelectedSongsSlide()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QVERIFY(m_songs->goLive(1));
        QCOMPARE(m_live->songId(), m_songs->selectedId());
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->currentText(), QStringLiteral("I once was lost but now am found\nWas blind but now I see"));
        QVERIFY(!m_songs->goLive(99));
    }

    void aLibraryThatCantOpenIsReportedNotFatal()
    {
        QFile file(m_dir.filePath("not-a-folder"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(!m_songs->openLibrary(file.fileName()));
        QVERIFY(!m_songs->error().isEmpty());
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(!m_songs->createFromPaste("Amazing Grace", kLyrics));
    }

    void clickingATileGoesLiveAndHighlightsCurrentAndNext()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QQuickWindow *window = loadOperatorWindow();

        QQuickItem *first = tile(window, 0);
        QVERIFY(first);
        QVERIFY(!first->property("isCurrent").toBool());
        click(window, first);
        QCOMPARE(m_live->slideIndex(), 0);
        QTRY_VERIFY(tile(window, 0)->property("isCurrent").toBool());
        QVERIFY(tile(window, 1)->property("isNext").toBool());
        QVERIFY(!tile(window, 2)->property("isNext").toBool());

        click(window, tile(window, 2));
        QCOMPARE(m_live->slideIndex(), 2);
        QTRY_VERIFY(tile(window, 2)->property("isCurrent").toBool());
        QVERIFY(!tile(window, 0)->property("isCurrent").toBool());

        // VISUALIS_SNAPSHOT_DIR saves a picture of the window for a look by eye.
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            click(window, tile(window, 1));
            QTest::qWait(300);
            window->grabWindow().save(dir + "/operator.png");
        }
    }

    void anotherSongSelectedShowsNoLiveHighlight()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QVERIFY(m_songs->goLive(0));
        QVERIFY(m_songs->createFromPaste("Grace Alone", kLyrics));   // selects the new song
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(!tile(window, 0)->property("isCurrent").toBool());
    }

    // #24: keys, as an operator or a clicker sends them.
    void keysStepThroughSlides()
    {
        // Three slides, live at the first. Each key, then where it should land.
        QQuickWindow *window = liveOperatorWindow();
        const QList<std::pair<Qt::Key, int>> steps{
            {Qt::Key_Right, 1}, {Qt::Key_Down, 2}, {Qt::Key_Space, 2},   // the end: stays
            {Qt::Key_PageUp, 1}, {Qt::Key_Left, 0}, {Qt::Key_Up, 0},     // the start: stays
            {Qt::Key_Space, 1}, {Qt::Key_PageDown, 2},
        };
        for (const auto &[key, expected] : steps) {
            QTest::keyClick(window, key);
            QCOMPARE(m_live->slideIndex(), expected);
        }
    }

    void keysClearLayers()
    {
        QQuickWindow *window = liveOperatorWindow();
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(m_live->textCleared());
        QVERIFY(!m_live->backgroundCleared());
        QTest::keyClick(window, Qt::Key_Right);   // the next slide shows text again
        QVERIFY(!m_live->textCleared());
        QTest::keyClick(window, Qt::Key_B);
        QVERIFY(m_live->backgroundCleared());
        QVERIFY(!m_live->textCleared());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared() && m_live->backgroundCleared());
    }

    // #381: the live keys come from the mapping profile in use, so an edit in Settings changes
    // them at once.
    void aRemappedKeyRunsItsCommand()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        int right = -1;
        for (int row = 0; row < mappings->rowCount(); ++row) {
            if (mappings->profiles()[0].mappings[row].key == "Right")
                right = row;
        }
        QVERIFY(mappings->setRow(right, {{"key", "N"}}));
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_N);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // The keys fixed in Main.qml and the menus can't be mapped, or two shortcuts would share a key
    // and neither would fire (thermo #3). A fixed key must be one the profile in use maps, such as
    // Esc. Esc leaves a text field while the operator types and clears all otherwise.
    void theFixedKeysAreTheOnesMappingsRefuse()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QStringList mapped;
        for (const QVariant &row : mappings->keyRows())
            mapped << row.toMap()["key"].toString();
        QStringList fixed;
        const auto addKey = [&](const QVariant &v) {
            if (v.metaType().id() == QMetaType::QString)
                fixed << QKeySequence(v.toString()).toString(QKeySequence::PortableText);
            else if (v.metaType().id() == QMetaType::QKeySequence)
                fixed << v.value<QKeySequence>().toString(QKeySequence::PortableText);
        };
        for (QObject *o : window->findChildren<QObject *>()) {
            if (o->inherits("QQuickShortcut")) {
                addKey(o->property("sequence"));
                for (const QVariant &v : o->property("sequences").toList())
                    addKey(v);
            } else if (o->inherits("QQuickAction")) {
                addKey(o->property("shortcut"));   // a StandardKey comes as an int: those all use Cmd
            }
        }
        fixed.removeAll(QString());
        QVERIFY(fixed.contains("Return") && fixed.contains("Ctrl+Alt+K") && fixed.contains("Shift+C"));
        for (const QString &key : std::as_const(fixed)) {
            if (!mapped.contains(key))
                QVERIFY2(!InputMappings::reservedKeyProblem(key).isEmpty(), qPrintable(key));
        }
    }

    // #360. This has one smoke test per entry point, and LiveState's tests cover the cases.
    // Period goes to black, and F12 and L go to the logo. A second press of each uncovers. The
    // audience output and the preview show the cover. The stage display doesn't.
    void keysGoToBlackAndToTheLogo()
    {
        const QString logo = importImage("Logo");
        QVERIFY(m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(logo));
        QQuickWindow *window = liveOperatorWindow();
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        auto *stage = window->findChild<QQuickWindow *>("stageOutput");
        QQuickItem *cover = findItem(audience->contentItem(), "liveCover");
        QVERIFY(cover && !cover->isVisible());

        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QTRY_VERIFY(cover->isVisible());
        QVERIFY(item(window, "previewCover")->isVisible());
        QVERIFY(!findItem(stage->contentItem(), "liveCover"));
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), LiveState::Cover::None);

        // The audience output has the logo loaded before the press, so it cuts straight to it.
        QVERIFY(!m_live->logoSource().isEmpty());
        QCOMPARE(findItem(cover, "coverLogo")->property("source").toUrl(), m_live->logoSource());
        QTest::keyClick(window, Qt::Key_F12);
        QCOMPARE(m_live->cover(), LiveState::Cover::Logo);
        QTRY_VERIFY(findItem(cover, "coverLogo")->isVisible());
        QCOMPARE(findItem(cover, "coverLogo")->property("source").toUrl(), m_live->logoSource());
        QTest::keyClick(window, Qt::Key_L);
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
        QTest::keyClick(window, Qt::Key_L);
        QCOMPARE(m_live->cover(), LiveState::Cover::Logo);
    }

    // Tests holding a key down (#579). tst_inputmappings tests which commands repeat.
    void aHeldKeyRepeatsOnlyWhenItSteps()
    {
        QQuickWindow *window = liveOperatorWindow();
        holdKey(window, Qt::Key_Right, 2);
        QCOMPARE(m_live->slideIndex(), 2);
        holdKey(window, Qt::Key_Period, 3);   // four toggles would end uncovered
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QTest::keyClick(window, Qt::Key_Period);   // a new press still uncovers
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
    }

    // Shift and a letter jumps once, however long the keys are held.
    void aHeldGroupKeyJumpsOnce()
    {
        QQuickWindow *window = liveOperatorWindow();
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);
        holdKey(window, Qt::Key_C, 3, Qt::ShiftModifier);
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(wentLive.count(), 1);
    }

    // The first press leaves the text field. Its repeats must not reach Clear All (#579).
    void escHeldInATextFieldOnlyLeavesTheField()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *search = window->findChild<QQuickItem *>("songSearch");
        click(window, search);
        QTRY_VERIFY(search->hasActiveFocus());
        holdKey(window, Qt::Key_Escape, 3);
        QVERIFY(!search->hasActiveFocus());
        QVERIFY(!m_live->textCleared());
    }

    void theRailsButtonsGoToBlackAndToTheLogo()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *black = item(window, "blackButton");
        QQuickItem *logo = item(window, "logoButton");
        QCOMPARE(logo->property("text").toString(), QStringLiteral("No Logo"));

        click(window, black);
        QTRY_COMPARE(m_live->cover(), LiveState::Cover::Black);
        QTRY_VERIFY(black->property("layerActive").toBool());
        // Clear All removes the cover, so the button looks active while a cover is up, even with nothing else live.
        m_live->clearAll();
        m_live->goToBlack();
        QTRY_VERIFY(item(window, "clearAllButton")->property("layerActive").toBool());

        QVERIFY(m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(importImage("Logo")));
        QTRY_COMPARE(logo->property("text").toString(), QStringLiteral("Logo"));
        click(window, logo);
        QTRY_COMPARE(m_live->cover(), LiveState::Cover::Logo);
        QTRY_VERIFY(logo->property("layerActive").toBool());
    }

    // A logo the media library no longer has shows on the Logo button before anyone presses it.
    void theLogoButtonWarnsBeforeThePress()
    {
        const QString logo = importImage("Logo");
        QVERIFY(m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->choose(logo));
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *button = item(window, "logoButton");
        QTRY_COMPARE(button->property("text").toString(), QStringLiteral("Logo"));
        QVERIFY(m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary")->removeAsset(logo));
        QTRY_COMPARE(button->property("text").toString(), QStringLiteral("Logo Missing"));
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
    }

    // The General pane in Settings picks the logo from the media library's images.
    void settingsPicksTheLogo()
    {
        const QString logo = importImage("Logo");
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(findItem(settings->contentItem(), "chooseLogo"), "clicked"));
        QObject *picker = settings->findChild<QObject *>("logoPicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, logo)));
        QCOMPARE(m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->assetId(), logo);
        QCOMPARE(m_live->logoId(), logo);
    }

    // #421. In the General pane's Missing media section, the operator adds a search folder
    // from the folder dialog, runs a search with Search now, and removes the folder.
    void settingsMissingMediaReachesTheSearch()
    {
        QSettings().remove("media/searchFolders");
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *search = m_engine->singletonInstance<MissingMediaSearch *>("Visualis.Ui", "MissingMediaSearch");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "General")));
        QVERIFY(QMetaObject::invokeMethod(findItem(settings->contentItem(), "addSearchFolder"), "clicked"));
        QObject *dialog = settings->findChild<QObject *>("searchFolderDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTemporaryDir folder;
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(folder.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(search->folders(), QStringList{folder.path()});

        QSignalSpy finished(search, &MissingMediaSearch::finished);
        QQuickItem *searchNow = findItem(settings->contentItem(), "searchMissingMedia");
        QVERIFY(searchNow && searchNow->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(searchNow, "clicked"));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(findItem(settings->contentItem(), "missingSearchReport")->property("text").toString(),
                 QStringLiteral("No media is missing."));

        QTRY_VERIFY(findItem(settings->contentItem(), "searchFolderRemove0"));
        QVERIFY(QMetaObject::invokeMethod(findItem(settings->contentItem(), "searchFolderRemove0"), "clicked"));
        QVERIFY(search->folders().isEmpty());
        QVERIFY(!searchNow->isEnabled());
    }

    // #350. In the Backup pane the operator chooses a backup folder from the folder dialog and
    // backs up with Back Up Now.
    void settingsBackupPaneBacksUp()
    {
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *backup = m_engine->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Backup")));
        QVERIFY(QMetaObject::invokeMethod(findItem(settings->contentItem(), "chooseBackupFolder"), "clicked"));
        QObject *dialog = settings->findChild<QObject *>("backupFolderDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTemporaryDir folder;
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(folder.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(backup->folder(), folder.path());

        QQuickItem *backUpNow = findItem(settings->contentItem(), "backUpNow");
        QTRY_VERIFY(backUpNow && backUpNow->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(backUpNow, "clicked"));
        QTRY_VERIFY(!backup->running());
        QCOMPARE(visualis::listBackups(folder.path(), visualis::backupLibraryId(*m_songs->library())).size(), 1);
        QVERIFY(!findItem(settings->contentItem(), "lastBackup")->property("text").toString().contains("No backups"));
    }

    // #351. Restore… on a backup in the Backup pane asks to confirm, then restores it.
    void settingsBackupPaneRestores()
    {
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *backup = m_engine->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup");
        auto *restore = m_engine->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
        QTemporaryDir folder;
        QVERIFY(backup->setFolder(QUrl::fromLocalFile(folder.path())));
        QTRY_VERIFY(backup->canBackUp());
        QVERIFY(backup->backUpNow());
        QTRY_VERIFY(!backup->running());
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Backup")));
        QVERIFY(QTest::qWaitForWindowActive(settings));   // the pane asks only while Settings is in front

        QQuickItem *restoreButton = nullptr;
        QTRY_VERIFY((restoreButton = findItem(settings->contentItem(), "restoreBackup0")) && restoreButton->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(restoreButton, "clicked"));
        QObject *dialog = settings->findChild<QObject *>("restoreConfirm");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->property("message").toString().contains("this library"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QVERIFY(restore->running());
        QTRY_VERIFY(!restore->running());
        QVERIFY2(!restore->failed(), qPrintable(restore->report()));
        QVERIFY(m_songs->library());
    }

    // #350 added a seventh Settings tab. The tabs still fit the window at its narrowest width.
    void settingsTabsFitTheNarrowestWindow()
    {
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Backup")));
        settings->setWidth(settings->minimumWidth());
        QQuickItem *tabs = findItem(settings->contentItem(), "settingsTabs");
        QTRY_COMPARE(settings->width(), settings->minimumWidth());
        const QRectF onWindow = tabs->mapRectToScene(QRectF(0, 0, tabs->width(), tabs->height()));
        QVERIFY2(onWindow.left() >= 0 && onWindow.right() <= settings->width(),
                 qPrintable(QStringLiteral("tabs span %1 to %2 in %3").arg(onWindow.left()).arg(onWindow.right()).arg(settings->width())));
        settings->close();
    }

    // #350. File > Back Up Library Now backs up the library and opens the Backup tab of Settings
    // with the outcome.
    void backUpLibraryMenuBacksUp()
    {
        QTemporaryDir folder;
        QQuickWindow *window = loadOperatorWindow();
        auto *backup = m_engine->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup");
        QVERIFY(backup->setFolder(QUrl::fromLocalFile(folder.path())));
        QTRY_VERIFY(backup->canBackUp());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("backUpLibraryAction"), "trigger"));
        QTRY_VERIFY(!backup->running());
        QCOMPARE(visualis::listBackups(folder.path(), visualis::backupLibraryId(*m_songs->library())).size(), 1);
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(findItem(settings->contentItem(), "settingsTabs")->property("currentIndex").toInt(),
                 findItem(settings->contentItem(), "settingsTabs")->property("model").toStringList().indexOf("Backup"));
    }

    // #352. File > Export Library… asks for a folder, exports the library into it, and shows the
    // outcome.
    void exportLibraryMenuExports()
    {
        QTemporaryDir folder;
        QQuickWindow *window = loadOperatorWindow();
        auto *exporter = m_engine->singletonInstance<LibraryExporter *>("Visualis.Ui", "LibraryExporter");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("exportLibraryAction"), "trigger"));
        QObject *dialog = window->findChild<QObject *>("exportLibraryFolderDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(folder.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!exporter->running());
        QCOMPARE(exporter->status(), LibraryExporter::Status::Done);
        QCOMPARE(QFileInfo(exporter->folder()).absolutePath(), QFileInfo(folder.path()).absoluteFilePath());
        QObject *outcome = window->findChild<QObject *>("exportLibraryDialog");
        QVERIFY(outcome->property("visible").toBool());
        QCOMPARE(outcome->findChild<QObject *>("exportReport")->property("text").toString(), exporter->report());
    }

    // #613. An export can run during a service, so the live keys work while its dialog is open. The dialog's
    // close button hides it, and a banner then shows the export and how it ended.
    void theLiveKeysWorkDuringALibraryExportAndItsReportStaysInReach()
    {
        QTemporaryDir folder;
        QQuickWindow *window = liveOperatorWindow();
        auto *exporter = m_engine->singletonInstance<LibraryExporter *>("Visualis.Ui", "LibraryExporter");
        const auto release = std::make_shared<std::atomic_bool>(false);
        exporter->setBeforeExport(waitFor(release));
        const auto unhook = qScopeGuard([&] {
            exporter->cancel();
            exporter->setBeforeExport({});
        });
        QObject *dialog = window->findChild<QObject *>("exportLibraryDialog");
        startLibraryExport(window, folder.path());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(exporter->running());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);

        QVERIFY(QMetaObject::invokeMethod(dialog->findChild<QObject *>("dialogClose"), "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(exporter->running());
        QObject *banner = window->findChild<QObject *>("libraryExportBanner");
        QVERIFY(banner);
        QVERIFY(banner->property("visible").toBool());
        QCOMPARE(banner->property("text").toString(),
                 QStringLiteral("Exporting the library: Writing songs, services, templates, presentations and media."));
        *release = true;
        QTRY_COMPARE(banner->property("text").toString(), QStringLiteral("Library exported."));
        QVERIFY(banner->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(banner->findChild<QObject *>("exportDetails"), "clicked"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!banner->property("visible").toBool());
        QCOMPARE(dialog->findChild<QObject *>("exportReport")->property("text").toString(), exporter->report());
    }

    // #613. A new export would replace the last one's report. If that report names a problem and the operator
    // hasn't seen it, choosing Export Library… again shows it first.
    void anUnreadExportReportShowsBeforeTheNextExport()
    {
        QTemporaryDir folder;
        QQuickWindow *window = loadOperatorWindow();
        auto *exporter = m_engine->singletonInstance<LibraryExporter *>("Visualis.Ui", "LibraryExporter");
        const auto release = std::make_shared<std::atomic_bool>(false);
        exporter->setBeforeExport(waitFor(release));
        QObject *dialog = window->findChild<QObject *>("exportLibraryDialog");
        QObject *folderDialog = window->findChild<QObject *>("exportLibraryFolderDialog");
        startLibraryExport(window, folder.filePath("Unplugged Drive"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        *release = true;
        QTRY_COMPARE(exporter->status(), LibraryExporter::Status::Failed);

        QObject *action = window->findChild<QObject *>("exportLibraryAction");
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!folderDialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!window->findChild<QObject *>("libraryExportBanner")->property("visible").toBool());
        startLibraryExport(window, folder.path());   // now it asks for a folder
        QTRY_COMPARE(exporter->status(), LibraryExporter::Status::Done);
    }

    // #613. A job can fail just as the operator presses Esc to hide it. Its report counts as read once they click
    // Done, or open the dialog on it. Until then, the banner asks for a look.
    void escOnAFailedJobsReportLeavesItsBanner_data()
    {
        QTest::addColumn<QString>("job");
        for (const char *job : {"Export", "Import"})
            QTest::newRow(job) << QString::fromLatin1(job);
    }
    void escOnAFailedJobsReportLeavesItsBanner()
    {
        QFETCH(QString, job);
        QTemporaryDir empty;
        const bool isExport = job == "Export";
        const QString folder = isExport ? empty.filePath("Unplugged Drive") : empty.path();
        const QByteArray name = isExport ? "exportLibrary" : "importLibrary";
        QQuickWindow *window = activeOperatorWindow();
        QObject *dialog = window->findChild<QObject *>(name + "Dialog");
        QObject *banner = window->findChild<QObject *>(isExport ? "libraryExportBanner" : "libraryImportBanner");
        const auto fail = [&] {
            pickFolder(window, name + "Action", name + "FolderDialog", folder);
            QTRY_COMPARE(dialog->property("title").toString(), job + " failed");
            QTRY_VERIFY(dialog->property("opened").toBool());
        };
        fail();
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(banner->property("visible").toBool());
        QCOMPARE(banner->property("tone").toString(), QStringLiteral("warning"));

        QObject *details = banner->findChild<QObject *>(isExport ? "exportDetails" : "libraryImportDetails");
        QVERIFY(QMetaObject::invokeMethod(details, "clicked"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!banner->property("visible").toBool());

        fail();
        QVERIFY(QMetaObject::invokeMethod(dialog->findChild<QObject *>("jobDone"), "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!banner->property("visible").toBool());
    }

    // #613. Each running export has its own banner, so one doesn't hide the other.
    void twoExportsAtOnceEachHaveABanner()
    {
        QTemporaryDir folder;
        QQuickWindow *window = liveOperatorWindow();
        auto *library = m_engine->singletonInstance<LibraryExporter *>("Visualis.Ui", "LibraryExporter");
        auto *slides = m_engine->singletonInstance<SlideExporter *>("Visualis.Ui", "SlideExporter");
        library->setBeforeExport(waitFor());
        slides->setBeforeExport(waitFor());
        const auto unhook = qScopeGuard([&] {
            library->cancel();
            slides->cancel();
        });
        QObject *libraryDialog = window->findChild<QObject *>("exportLibraryDialog");
        QObject *slidesDialog = window->findChild<QObject *>("slideExportDialog");
        QObject *libraryBanner = window->findChild<QObject *>("libraryExportBanner");
        QObject *slidesBanner = window->findChild<QObject *>("slideExportBanner");
        startLibraryExport(window, folder.path());
        QTRY_VERIFY(libraryDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);   // the same as Hide
        QTRY_VERIFY(libraryBanner->property("visible").toBool());
        QVERIFY(!slidesBanner->property("visible").toBool());

        QVERIFY(slides->exportItem(ExportItem::Kind::Song, m_songs->selectedId(), "Amazing Grace",
                                   QUrl::fromLocalFile(folder.path())));
        QVERIFY(QMetaObject::invokeMethod(slidesDialog, "open"));
        QTRY_VERIFY(slidesDialog->property("opened").toBool());
        QVERIFY(libraryBanner->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(slidesDialog->findChild<QObject *>("hideExport"), "clicked"));
        QTRY_VERIFY(slidesBanner->property("visible").toBool());
        QVERIFY(libraryBanner->property("visible").toBool());

        library->cancel();   // the end of one leaves the other's banner alone
        QTRY_COMPARE(libraryBanner->property("text").toString(), QStringLiteral("Export cancelled."));
        QCOMPARE(slidesBanner->property("text").toString(), QStringLiteral("Exporting the song's slides: 0 of 3"));
    }

    // #432. File > Print… prints what the mode shows. In Show it prints the open service. In Edit and Reflow
    // it prints the song being edited. It prints nothing in Theme, or while a reading is edited.
    void printMenuPrintsWhatTheModeShows()
    {
        Song song;
        song.title = QStringLiteral("Joy");
        song.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("line")}}};
        QVERIFY(m_songs->saveSong(song).ok);
        const QString songId = song.id.toString(QUuid::WithoutBraces);
        QQuickWindow *window = loadOperatorWindow();
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QObject *action = window->findChild<QObject *>("printAction");
        QObject *dialog = window->findChild<QObject *>("printDialog");
        QVERIFY(action && dialog);
        QVERIFY(services->openId().isEmpty());
        QVERIFY(!action->property("enabled").toBool());
        QVERIFY(services->createService("Sunday"));
        const auto printed = [&]() -> QString {
            if (!QMetaObject::invokeMethod(action, "trigger")
                || !QTest::qWaitFor([&] { return dialog->property("opened").toBool(); }))
                return QStringLiteral("no dialog");
            const QString title = dialog->property("title").toString();
            QMetaObject::invokeMethod(dialog, "close");
            return QTest::qWaitFor([&] { return !dialog->property("visible").toBool(); }) ? title
                                                                                          : QStringLiteral("still open");
        };
        QCOMPARE(printed(), "Print \"Sunday\"");
        for (const char *mode : {"edit", "reflow"}) {
            QVERIFY(QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, songId), Q_ARG(QString, mode)));
            QTRY_COMPARE(window->property("mode").toString(), QString(mode));
            QCOMPARE(printed(), "Print \"Joy\"");
        }
        QVERIFY(window->setProperty("editingReading", true));
        QVERIFY(!action->property("enabled").toBool());
        QVERIFY(window->setProperty("editingReading", false));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "theme")));
        QTRY_VERIFY(!action->property("enabled").toBool());
    }

    // #432. The dialog prints a service's words if the operator asks for them. It stays open to say what went
    // wrong. Cancel stops the print.
    void printDialogPrintsTheWordsAndShowsProblems()
    {
        QTemporaryDir out;
        QQuickWindow *window = loadOperatorWindow();
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        auto *printer = m_engine->singletonInstance<SheetPrinter *>("Visualis.Ui", "SheetPrinter");
        printer->setFolder(out.path());
        printer->setOpener([](const QString &) { return false; });
        QVERIFY(services->createService("Sunday"));
        QVERIFY(services->addText(services->openId(), "Welcome", "Good morning"));
        QVERIFY(m_songs->createFromPaste("Gone", "[Verse 1]\nline"));
        const QString gone = m_songs->selectedId();
        QVERIFY(services->addSong(gone));
        QVERIFY(m_songs->removeSong(gone));
        QObject *dialog = window->findChild<QObject *>("printDialog");
        QObject *button = window->findChild<QObject *>("printOpenPdf");
        QObject *problem = window->findChild<QObject *>("printReport");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printAction"), "trigger"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!problem->property("visible").toBool());
        QVERIFY(window->findChild<QObject *>("printWords")->setProperty("checked", true));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY(!button->property("enabled").toBool());   // until this one is done
        QTRY_VERIFY(!printer->running());
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY(problem->property("visible").toBool());
        QCOMPARE(problem->property("text").toString(), printer->report());
        QVERIFY(button->property("enabled").toBool());
        QFile pdf(out.filePath("Sunday.pdf"));
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QVERIFY(pdf.readAll().contains("/Count 2"));   // the words are on a second page

        QStringList opened;
        printer->setOpener([&opened](const QString &path) {
            opened << path;
            return true;
        });
        // The PDF is open, but the dialog stays open to name the song that is missing from it.
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_COMPARE(printer->status(), SheetPrinter::Status::Done);
        QCOMPARE(opened.size(), 1);
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY2(problem->property("text").toString().contains("\"Gone\": it isn't in the library"),
                 qPrintable(problem->property("text").toString()));
        QVERIFY(!button->property("visible").toBool());
        QObject *cancel = window->findChild<QObject *>("printCancel");
        QCOMPARE(cancel->property("text").toString(), QStringLiteral("Done"));
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        opened.clear();

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printAction"), "trigger"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        printer->setBeforePrint(waitFor());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printCancel"), "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(!printer->running());
        QCOMPARE(opened, QStringList());
        QCOMPARE(printer->report(), QString());   // forgotten for the next time the dialog opens
    }

    // #613. The live keys work while the PDF is made, even if the operator was typing. Esc closes the dialog and
    // stops the print, as Cancel does. It doesn't clear any output.
    void theLiveKeysWorkDuringAPrintAndEscStopsIt()
    {
        QTemporaryDir out;
        QQuickWindow *window = liveOperatorWindow();
        auto *services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        auto *printer = m_engine->singletonInstance<SheetPrinter *>("Visualis.Ui", "SheetPrinter");
        printer->setFolder(out.path());
        printer->setOpener([](const QString &) { return false; });
        printer->setBeforePrint(waitFor());
        QVERIFY(services->createService("Sunday"));
        QObject *dialog = window->findChild<QObject *>("printDialog");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->property("editingText").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printAction"), "trigger"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 0);   // while it asks, the keys are the dialog's
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printOpenPdf"), "clicked"));
        QVERIFY(printer->running());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(m_live->slideIndex(), 1);

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(!printer->running());
        QCOMPARE(printer->status(), SheetPrinter::Status::Idle);
        QTest::keyClick(window, Qt::Key_PageDown);   // the search field doesn't get the focus back
        QCOMPARE(m_live->slideIndex(), 2);
        QVERIFY(!m_live->textCleared());
    }

    // #430. File > Export Template… exports Theme mode's template. It is disabled for a built-in template,
    // because every library has those.
    void exportTemplateMenuExportsTheSelectedTemplate()
    {
        QTemporaryDir folder;
        QQuickWindow *window = loadOperatorWindow();
        auto *exporter = m_engine->singletonInstance<LibraryExporter *>("Visualis.Ui", "LibraryExporter");
        QObject *action = window->findChild<QObject *>("exportTemplateAction");
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(action && editor);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "theme")));
        QTRY_COMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QVERIFY(editor->builtIn());
        QVERIFY(!action->property("enabled").toBool());

        QVERIFY(!editor->duplicate().isEmpty());
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QObject *dialog = window->findChild<QObject *>("exportItemFolderDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(folder.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!exporter->running());
        QCOMPARE(exporter->status(), LibraryExporter::Status::Done);
        QCOMPARE(QDir(exporter->folder() + "/templates").entryList(QDir::Files),
                 QStringList{visualis::fileNameStem(editor->name()) + ".visualis-template.json"});
        QObject *outcome = window->findChild<QObject *>("exportLibraryDialog");
        QVERIFY(outcome->property("visible").toBool());
        QCOMPARE(outcome->property("title").toString(), QStringLiteral("Template exported"));
    }

    // #540. File > Import Library… asks for an export's folder, adds its songs to this library,
    // and shows the outcome.
    void importLibraryMenuImports()
    {
        QTemporaryDir out;
        const QString exported = exportOneSong(out.path());
        QVERIFY(!exported.isEmpty());
        QQuickWindow *window = loadOperatorWindow();
        auto *importer = m_engine->singletonInstance<LibraryImporter *>("Visualis.Ui", "LibraryImporter");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("importLibraryAction"), "trigger"));
        QObject *dialog = window->findChild<QObject *>("importLibraryFolderDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(exported)));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!importer->running());
        QCOMPARE(importer->status(), LibraryImporter::Status::Done);
        QVERIFY(titles(m_songs->songs()).contains("Imported Hymn"));
        QVERIFY(window->findChild<QObject *>("importLibraryDialog")->property("visible").toBool());
        QCOMPARE(window->findChild<QObject *>("importLibraryReport")->property("text").toString(), importer->report());
    }

    // #540. Hide closes the import's dialog while the import goes on, so the operator can run the
    // service. A banner says when it's done, and its Details shows the report.
    void importLibraryHidesAndABannerReportsTheOutcome()
    {
        QTemporaryDir out;
        const QString exported = exportOneSong(out.path());
        QVERIFY(!exported.isEmpty());
        QQuickWindow *window = loadOperatorWindow();
        auto *importer = m_engine->singletonInstance<LibraryImporter *>("Visualis.Ui", "LibraryImporter");
        auto release = std::make_shared<std::atomic_bool>(false);
        importer->setBeforeRead(waitFor(release));
        auto unhook = qScopeGuard([importer] { importer->setBeforeRead({}); });
        QObject *action = window->findChild<QObject *>("importLibraryAction");
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QObject *folderDialog = window->findChild<QObject *>("importLibraryFolderDialog");
        QTRY_VERIFY(folderDialog->property("visible").toBool());
        QVERIFY(folderDialog->setProperty("selectedFolder", QUrl::fromLocalFile(exported)));
        QVERIFY(QMetaObject::invokeMethod(folderDialog, "accept"));
        QObject *dialog = window->findChild<QObject *>("importLibraryDialog");
        QTRY_VERIFY(dialog->property("visible").toBool());

        QObject *hide = window->findChild<QObject *>("hideImportButton");
        QVERIFY(QMetaObject::invokeMethod(hide, "clicked"));

        // The keys are back, and a banner shows the import running, with Show to see it again.
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!window->property("dialogOpen").toBool());
        QVERIFY(importer->running());
        QVERIFY(!action->property("enabled").toBool());
        QObject *banner = window->findChild<QObject *>("libraryImportBanner");
        QVERIFY(banner);
        QTRY_VERIFY(banner->property("visible").toBool());
        QCOMPARE(banner->property("text").toString(), QStringLiteral("Importing a library…"));
        QObject *details = window->findChild<QObject *>("libraryImportDetails");
        QVERIFY(QMetaObject::invokeMethod(details, "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(hide, "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());

        *release = true;
        QTRY_VERIFY(!importer->running());
        QTRY_COMPARE(banner->property("text").toString(), QStringLiteral("The library import finished."));
        QVERIFY(banner->property("visible").toBool());
        QVERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(details, "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(!banner->property("visible").toBool());
        QCOMPARE(window->findChild<QObject *>("importLibraryReport")->property("text").toString(), importer->report());
    }

    // #613. The live keys work while an import runs. Esc hides the import's dialog, as Hide does. If the operator
    // cancels the import in the dialog, it doesn't come back in the banner.
    void theLiveKeysWorkDuringALibraryImportAndEscHidesIt()
    {
        QTemporaryDir out;
        const QString exported = exportOneSong(out.path());
        QVERIFY(!exported.isEmpty());
        QQuickWindow *window = liveOperatorWindow();
        auto *importer = m_engine->singletonInstance<LibraryImporter *>("Visualis.Ui", "LibraryImporter");
        importer->setBeforeRead(waitFor());
        const auto unhook = qScopeGuard([importer] { importer->cancel(); });
        pickFolder(window, "importLibraryAction", "importLibraryFolderDialog", exported);
        QObject *dialog = window->findChild<QObject *>("importLibraryDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!m_live->textCleared());
        QVERIFY(importer->running());
        QObject *banner = window->findChild<QObject *>("libraryImportBanner");
        QVERIFY(banner->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(banner->findChild<QObject *>("libraryImportDetails"), "clicked"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog->findChild<QObject *>("jobCancel"), "clicked"));
        QTRY_COMPARE(dialog->property("title").toString(), QStringLiteral("Import cancelled"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!banner->property("visible").toBool());
    }

    // #353. On a computer that never chose a library folder, the first-run setup creates the library
    // in the folder it offers, then Start goes straight to the app. Until then the output keys are off.
    void firstRunSetupCreatesTheLibraryThenStarts()
    {
        QTemporaryDir documents;
        const QString offered = QDir(documents.path()).filePath("Visualis");
        QSettings().remove("library/folder");
        m_songs->closeLibrary();
        QQuickWindow *window = loadOperatorWindow();
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        location->openAtLaunch(offered, QDir(documents.path()).filePath("Old/Visualis"));
        QObject *dialog = window->findChild<QObject *>("firstRunDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(window->property("dialogOpen").toBool());

        QVERIFY(QMetaObject::invokeMethod(item(window, "firstRunUseOffered"), "clicked"));
        QCOMPARE(m_songs->folder(), offered);
        QQuickItem *start = item(window, "firstRunStart");
        QTRY_VERIFY(start->isVisible());
        QVERIFY(QMetaObject::invokeMethod(start, "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(location->step(), LibraryLocation::Step::None);
    }

    // #353. Choose Another Folder… in the first-run setup opens the folder dialog, and the library
    // goes in the folder picked there.
    void firstRunSetupChoosesAnotherFolder()
    {
        QTemporaryDir documents, chosen;
        QSettings().remove("library/folder");
        m_songs->closeLibrary();
        QQuickWindow *window = loadOperatorWindow();
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        location->openAtLaunch(QDir(documents.path()).filePath("Visualis"), QDir(documents.path()).filePath("Old/Visualis"));
        QTRY_VERIFY(window->findChild<QObject *>("firstRunDialog")->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(item(window, "firstRunChooseFolder"), "clicked"));
        QObject *folderDialog = window->findChild<QObject *>("firstRunFolderDialog");
        QVERIFY(folderDialog);
        QTRY_VERIFY(folderDialog->property("visible").toBool());
        QVERIFY(folderDialog->setProperty("selectedFolder", QUrl::fromLocalFile(chosen.path())));
        QVERIFY(QMetaObject::invokeMethod(folderDialog, "accept"));
        QCOMPARE(m_songs->folder(), QFileInfo(chosen.path()).absoluteFilePath());
        QCOMPARE(QSettings().value("library/folder").toString(), m_songs->folder());
    }

    // #353, #630. When a library is missing, the setup's button says whether it opens a library or starts an
    // empty one in the offered folder. The setup hides the offered folder when the text above already names it.
    void aMissingLibrarysSetupSaysWhatTheOfferedFolderHolds_data()
    {
        QTest::addColumn<QString>("missing");
        QTest::addColumn<bool>("moved");   // the library is in the offered folder now
        QTest::addColumn<QString>("button");
        QTest::addColumn<bool>("folderShown");
        QTest::newRow("gone from the offered folder") << "Visualis" << false << "Start an Empty Library Here" << false;
        QTest::newRow("gone from Documents") << "Old/Visualis" << false << "Start an Empty Library Here" << true;
        QTest::newRow("moved from Documents") << "Old/Visualis" << true << "Use This Folder" << true;
    }
    void aMissingLibrarysSetupSaysWhatTheOfferedFolderHolds()
    {
        QFETCH(QString, missing);
        QFETCH(bool, moved);
        QFETCH(QString, button);
        QFETCH(bool, folderShown);
        QTemporaryDir documents;
        const QString offered = QDir(documents.path()).filePath("Visualis");
        if (moved)
            QVERIFY(visualis::Library::open(offered).library);
        QSettings().setValue("library/folder", QDir(documents.path()).filePath(missing));
        m_songs->closeLibrary();
        QQuickWindow *window = loadOperatorWindow();
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        location->openAtLaunch(offered, QDir(documents.path()).filePath("Old/Visualis"));
        QCOMPARE(location->step(), LibraryLocation::Step::LibraryMissing);
        QTRY_VERIFY(window->findChild<QObject *>("firstRunDialog")->property("visible").toBool());
        QCOMPARE(item(window, "firstRunUseOffered")->property("text").toString(), button);
        QCOMPARE(item(window, "firstRunOfferedFolder")->isVisible(), folderShown);
    }

    // #630. The setup stays open and says so when the folder picked for a missing library holds none.
    void theSetupSaysThatAChosenFolderHoldsNoLibrary()
    {
        QTemporaryDir documents, chosen;
        QSettings().setValue("library/folder", QDir(documents.path()).filePath("Gone"));
        m_songs->closeLibrary();
        QQuickWindow *window = loadOperatorWindow();
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        location->openAtLaunch(QDir(documents.path()).filePath("Visualis"), QDir(documents.path()).filePath("Old/Visualis"));
        QObject *dialog = window->findChild<QObject *>("firstRunDialog");
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(!item(window, "firstRunReport")->isVisible());

        QVERIFY(QMetaObject::invokeMethod(item(window, "firstRunChooseFolder"), "clicked"));
        QObject *folderDialog = window->findChild<QObject *>("firstRunFolderDialog");
        QTRY_VERIFY(folderDialog->property("visible").toBool());
        QVERIFY(folderDialog->setProperty("selectedFolder", QUrl::fromLocalFile(chosen.path())));
        QVERIFY(QMetaObject::invokeMethod(folderDialog, "accept"));
        QVERIFY2(location->report().contains("There's no library in"), qPrintable(location->report()));
        QTRY_VERIFY(item(window, "firstRunReport")->isVisible());
        QCOMPARE(item(window, "firstRunReport")->property("text").toString(), location->report());
        snapshot(window, "setup-wrong-folder");
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY(!m_songs->library());
    }

    // #630. The offered library is gone, so the first click changes the button to start an empty library. The
    // second click of a double-click must not do that.
    void aDoubleClickOnAStaleOfferStartsNoEmptyLibrary()
    {
        const auto restore = useDoubleClickInterval(2000);
        QTemporaryDir documents;
        const QString offered = QDir(documents.path()).filePath("Visualis");
        QVERIFY(visualis::Library::open(offered).library);
        QSettings().setValue("library/folder", QDir(documents.path()).filePath("Gone"));
        m_songs->closeLibrary();
        QQuickWindow *window = loadOperatorWindow();
        auto *location = m_engine->singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation");
        location->openAtLaunch(offered, QDir(documents.path()).filePath("Old/Visualis"));
        QTRY_VERIFY(window->findChild<QObject *>("firstRunDialog")->property("opened").toBool());
        QQuickItem *button = item(window, "firstRunUseOffered");
        QTRY_VERIFY(button->isEnabled());
        QVERIFY(QDir().rename(offered, QDir(documents.path()).filePath("Moved")));

        QTest::mouseClick(window, Qt::LeftButton, {}, centre(button));
        QCOMPARE(button->property("text").toString(), QStringLiteral("Start an Empty Library Here"));
        QVERIFY(!button->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, {}, centre(button));
        QVERIFY(!m_songs->library());
        QVERIFY(!QFileInfo::exists(offered));
        QTRY_VERIFY(button->isEnabled());   // a click after that counts
    }

    // #353. The General pane in Settings shows the library's folder, and Change… opens another.
    void settingsChangesTheLibraryFolder()
    {
        QTemporaryDir chosen;
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "General")));
        QQuickItem *shown = findItem(settings->contentItem(), "libraryFolder");
        QVERIFY(shown);
        QCOMPARE(shown->property("text").toString(), m_songs->folder());

        QVERIFY(QMetaObject::invokeMethod(findItem(settings->contentItem(), "changeLibraryFolder"), "clicked"));
        QObject *dialog = settings->findChild<QObject *>("libraryFolderDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(chosen.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        const QString folder = QFileInfo(chosen.path()).absoluteFilePath();
        QCOMPARE(m_songs->folder(), folder);
        QCOMPARE(shown->property("text").toString(), folder);
    }

    // #362: the General pane in Settings sets the CCLI license number.
    void settingsSetsTheLicenseNumber()
    {
        QQuickWindow *window = loadOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QQuickItem *field = findItem(settings->contentItem(), "ccliLicense");
        QVERIFY(field);
        field->setProperty("text", " 7654321 ");
        QVERIFY(QMetaObject::invokeMethod(field, "editingFinished"));
        QCOMPARE(m_engine->singletonInstance<CcliLicense *>("Visualis.Ui", "CcliLicense")->number(), QStringLiteral("7654321"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("7654321"));   // as saved
    }

    // #611. Settings, the Logo button and the preview's picker say when a setting couldn't be read.
    void settingsThatCantBeReadSaySoWhereTheyreEdited()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        const auto text = [](QQuickItem *in, const char *name) {
            QQuickItem *found = findItem(in, name);
            return found ? found->property("text").toString() : QStringLiteral("(not found)");
        };
        QCOMPARE(text(settings->contentItem(), "logoReport"), QString());
        QCOMPARE(text(window->contentItem(), "logoButton"), QStringLiteral("No Logo"));
        QVERIFY(!item(window, "previewReadProblem")->isVisible());

        UnreadableTable settingTable(m_songs->library()->database(), "setting");
        QVERIFY(settingTable.hide());
        m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo")->reload();
        m_songs->ccliLicenseSetting()->reload();
        m_engine->singletonInstance<PreviewLayout *>("Visualis.Ui", "PreviewLayout")->reload();
        const QString why = QStringLiteral("couldn't be read: ");
        QVERIFY(text(settings->contentItem(), "logoReport").contains(why));
        QVERIFY(text(settings->contentItem(), "ccliLicenseReport").contains(why));
        QCOMPARE(text(window->contentItem(), "logoButton"), QStringLiteral("Logo Missing"));
        QObject *tooltip = window->findChild<QObject *>("logoTooltip");
        QVERIFY(tooltip && tooltip->property("text").toString().contains(why));
        QTRY_VERIFY(item(window, "previewReadProblem")->isVisible());
        QVERIFY(text(window->contentItem(), "previewReadProblem").contains(why));
        QVERIFY(settingTable.restore());
    }

    // #611 review. A number that is read late doesn't replace what the operator is typing, and only what they
    // typed is saved.
    void aLateLicenseNumberLeavesWhatIsBeingTyped()
    {
        CcliLicense *license = m_songs->ccliLicenseSetting();
        QVERIFY(license->setNumber("7654321"));
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "General")));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *field = findItem(settings->contentItem(), "ccliLicense");
        QTRY_VERIFY(field->isVisible());
        const auto type = [&](const char *keys) {
            for (const char *c = keys; *c; ++c)
                QTest::keyClick(settings, *c);
        };
        const auto startUnread = [&] {
            UnreadableTable settingTable(m_songs->library()->database(), "setting");
            const bool hidden = settingTable.hide();
            license->reload();
            field->forceActiveFocus();
            return hidden && settingTable.restore() && field->property("text").toString().isEmpty();
        };

        QVERIFY(startUnread());
        type("111");
        license->reload();   // reads it, as the retry does
        QCOMPARE(license->number(), QStringLiteral("7654321"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("111"));
        type("222");
        QTest::keyClick(settings, Qt::Key_Return);
        QCOMPARE(license->number(), QStringLiteral("111222"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("111222"));

        // Typing that was taken back isn't a pick of no number.
        QVERIFY(startUnread());
        type("1");
        license->reload();
        QTest::keyClick(settings, Qt::Key_Backspace);
        QTest::keyClick(settings, Qt::Key_Return);
        QCOMPARE(license->number(), QStringLiteral("111222"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("111222"));
    }

    void shiftLetterJumpsToAGroup()
    {
        QQuickWindow *window = liveOperatorWindow();
        QTest::keyClick(window, Qt::Key_C, Qt::ShiftModifier);
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Chorus"));
        QTest::keyClick(window, Qt::Key_V, Qt::ShiftModifier);   // wraps back to the verse
        QCOMPARE(m_live->groupLabel(), QStringLiteral("Verse 1"));
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // The first tile of each group shows its hot key and updates after an edit in Settings (#429).
    void aGroupsFirstTileShowsItsHotKey()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto hotKey = [window](int slide) { return item(window, "slideTile" + QString::number(slide))->property("hotKey").toString(); };
        QCOMPARE(hotKey(0), "V");
        QCOMPARE(hotKey(1), "");   // Verse 1's second slide
        QCOMPARE(hotKey(2), "C");
        auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(groups->setHotKey(0, "A"));   // Verse
        QTRY_COMPARE(hotKey(0), "A");
        QVERIFY(findItem(item(window, "slideTile0"), "hotKeyBadge")->isVisible());
        QVERIFY(!findItem(item(window, "slideTile1"), "hotKeyBadge")->isVisible());
    }

    void typingInSearchDoesNotDriveSlides()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *search = window->findChild<QQuickItem *>("songSearch");
        click(window, search);
        QTRY_VERIFY(search->hasActiveFocus());
        for (char ch : {'c', ' ', 'b'})
            QTest::keyClick(window, ch);
        QCOMPARE(search->property("text").toString(), QStringLiteral("c b"));
        QVERIFY(!m_live->textCleared() && !m_live->backgroundCleared());
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_Escape);   // leaves the field (#154), then it's the panic key
        QVERIFY(!m_live->textCleared());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
    }

    // P1 keyboard test row 8: after a click, the keys drive slides, not what was clicked.
    void afterClickingATileKeysStillDriveSlides()
    {
        QQuickWindow *window = liveOperatorWindow();
        click(window, window->findChild<QQuickItem *>("songSearch"));
        click(window, tile(window, 1));
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // #51: services.
    void servicesAreCreatedRenamedAndDeleted()
    {
        QVERIFY(m_services->services().isEmpty());
        QVERIFY(m_services->openId().isEmpty());
        QVERIFY(!m_services->createService("  "));
        QVERIFY(m_services->createService("Sunday AM"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Sunday AM"));
        QVERIFY(m_live->serviceIdString().isEmpty());   // opening only views it (#163)
        QVERIFY(m_services->createService("Christmas Eve"));
        QVERIFY(m_services->renameService(m_services->openId(), "Christmas Eve 2026"));
        QCOMPARE(titles(m_services->services()), (QStringList{"Christmas Eve 2026", "Sunday AM"}));

        const QString christmas = m_services->openId();
        const QString sunday = m_services->services()[1].toMap().value("id").toString();
        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Sunday AM"));
        QVERIFY(m_services->removeService(sunday));
        QCOMPARE(titles(m_services->services()), QStringList{"Christmas Eve 2026"});
        QVERIFY(m_services->openId().isEmpty());
        QVERIFY(m_live->serviceIdString().isEmpty());
        QVERIFY(m_services->openService(christmas));
        QVERIFY(m_services->removeService(christmas));
        QVERIFY(m_services->services().isEmpty());
        QVERIFY(m_services->openId().isEmpty());
    }

    void itemsGoAfterTheSelectionAndSaveAsTheyChange()
    {
        const QStringList songs = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addSong(songs[1]));
        m_services->select(0);
        QVERIFY(m_services->addHeader(service, "Welcome"));   // after Amazing Grace, and selected
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(m_services->addText(service, "", ""));
        QVERIFY(!m_services->addHeader(service, " "));
        QVERIFY(!m_services->addSong("not-a-song"));
        // Gives the reason for the song picker, whose song may be deleted while the picker is
        // open (#341).
        QCOMPARE(m_services->report(), QStringLiteral("Nothing was added: that song is no longer in the library."));
        QCOMPARE(titles(m_services->items()), (QStringList{"Amazing Grace", "Welcome", "Blank", "Holy Spirit"}));

        QVERIFY(m_services->moveItem(3, 0));
        QCOMPARE(m_services->selectedIndex(), 3);   // Blank, pushed down by the move
        QVERIFY(m_services->moveItem(3, 1));
        QCOMPARE(m_services->selectedIndex(), 1);   // the moved item stays selected
        QVERIFY(!m_services->moveItem(0, 4));
        QVERIFY(m_services->removeItem(service, itemId(2)));   // Amazing Grace
        QCOMPARE(titles(m_services->items()), (QStringList{"Holy Spirit", "Blank", "Welcome"}));

        // Saved as it went, and the open service comes back with the library.
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(m_libraries))));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Sunday"));
        QCOMPARE(titles(m_services->items()), (QStringList{"Holy Spirit", "Blank", "Welcome"}));
        const QVariantList items = m_services->items();
        QCOMPARE(items[0].toMap().value("kind").toString(), QStringLiteral("song"));
        QVERIFY(items[1].toMap().value("hasSlides").toBool());
        QVERIFY(!items[2].toMap().value("hasSlides").toBool());   // a header
    }

    // When the live item changes to another item, the selection changes to that item, so the grid
    // shows the slides on screen. ServiceList::followLive does this.
    void theSelectionFollowsTheLiveItem()
    {
        const QStringList songs = makeSongs({"Song 1", "Song 2"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addSong(songs[1]));
        m_services->select(0);
        QVERIFY(m_services->goLive(0, 2));   // the first song's last slide
        QCOMPARE(m_services->selectedIndex(), 0);
        QVERIFY(m_live->next());
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(m_live->previous());
        QCOMPARE(m_services->selectedIndex(), 0);

        // Stepping within the live item leaves the operator's selection alone.
        QVERIFY(m_services->goLive(0, 0));
        m_services->select(1);
        QVERIFY(m_live->next());
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_services->selectedIndex(), 1);
    }

    void selectingAnItemShowsItsSlidesInTheGrid()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addText(m_services->openId(), "Notices", "Coffee after the service"));
        QVERIFY(m_services->addMedia(m_services->openId(), importImage("Sunrise"), "Sunrise", -1));
        QQuickWindow *window = loadOperatorWindow();
        // Show lists the whole service (#156): each item's slides, under its header.
        QVERIFY(serviceTile(window, 0, 2)->isVisible());
        QVERIFY(serviceTile(window, 1, 0)->isVisible());
        // Only songs show hot keys (#429). The media item's group is named "Sunrise", so it
        // would show S if non-songs got them.
        QCOMPARE(serviceTile(window, 0, 0)->property("hotKey").toString(), "V");
        QCOMPARE(serviceTile(window, 2, 0)->property("hotKey").toString(), "");
        click(window, item(window, "serviceItem0"));
        QCOMPARE(m_services->selectedIndex(), 0);
        QCOMPARE(m_services->selectedSongId(), songs[0]);
    }

    // Return takes the selected item live. Pressing Next after the item's last slide moves the grid
    // to the next item. tst_livestate tests stepping through the service in
    // nextStartsTheServiceAndCrossesItemsSkippingThoseWithoutSlides and
    // previousGoesToThePreviousItemsLastSlide. theSelectionFollowsTheLiveItem tests the selection
    // following the live item.
    void returnTakesTheSelectedItemLiveAndTheGridFollows()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QTest::keyClick(window, Qt::Key_Return);   // the selected item: the first song
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 0);
        for (int i = 0; i < 3; ++i)
            QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->itemIndex(), 1);
        QTRY_VERIFY(serviceTile(window, 1, 0)->property("isCurrent").toBool());
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            QTest::qWait(300);
            window->grabWindow().save(dir + "/operator-service.png");
        }
    }

    // The live slide is marked LIVE under a test pattern, but the audience doesn't see it. Return removes
    // the pattern, as a click on the slide's tile does (#579).
    void returnOnTheLiveItemRemovesATestPattern()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *pattern = m_engine->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
        QVERIFY(m_services->goLive(0, 1));
        pattern->choose(TestPattern::ColorBars, "stage");
        QTest::keyClick(window, Qt::Key_Return);   // the audience still sees the slide
        QCOMPARE(pattern->kind(), TestPattern::ColorBars);
        pattern->choose(TestPattern::ColorBars, "audience");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(pattern->kind(), TestPattern::None);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // tst_servicelive tests what Return does after Clear, Black and Logo (#579).
    void returnOnTheLiveItemKeepsTheSlide()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QTest::keyClick(window, Qt::Key_Return);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Period);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #93: editing a template in the library shows at once in the open service and on what's
    // live, at the same slide; deleting it falls back to the built-in with a warning.
    void aTemplateEditReachesTheServiceAndWhatsLive()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates);
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Ours";
        t.regions[0].style.fontFamily = "Avenir";
        QVERIFY(templates->save(t).ok);
        QVERIFY(templates->templates().contains(t.id));

        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        Song song = *m_songs->loadSong(QUuid::fromString(ids[0]));
        song.defaultTemplate = t.id;
        const SongStore::Result saved = m_songs->saveSong(song);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->goLive(0, 1));
        auto mainFont = [this] { return m_live->content().regions.value("main").style.fontFamily; };
        QCOMPARE(mainFont(), QStringLiteral("Avenir"));

        t.regions[0].style.fontFamily = "Georgia";
        QVERIFY(templates->save(t).ok);
        QCOMPARE(mainFont(), QStringLiteral("Georgia"));
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_services->items()[0].toMap()["warnings"].toString().isEmpty());

        // A song taken live from the library follows too.
        m_songs->select(ids[0]);
        QVERIFY(m_songs->goLive(2));
        t.regions[0].style.fontFamily = "Menlo";
        QVERIFY(templates->save(t).ok);
        QCOMPARE(mainFont(), QStringLiteral("Menlo"));
        QCOMPARE(m_live->slideIndex(), 2);

        QVERIFY(templates->remove(t.id).ok);   // gone: never a blank output
        QCOMPARE(mainFont(), builtInLyricsTemplate().regions[0].style.fontFamily);
        QVERIFY(!m_services->items()[0].toMap()["warnings"].toString().isEmpty());
    }

    // #362: a service song's credit line shows the church's license, and a new number shows at once.
    void theLicenseNumberReachesTheServicesCredit()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Credited";
        t.creditSlides = CreditSlides::Last;
        t.regions << creditRegion(t);
        QVERIFY(templates->save(t).ok);
        auto *license = m_engine->singletonInstance<CcliLicense *>("Visualis.Ui", "CcliLicense");
        QVERIFY(license->setNumber("7654321"));

        const QStringList ids = makeSongs({"Amazing Grace"});
        Song song = *m_songs->loadSong(QUuid::fromString(ids[0]));
        song.defaultTemplate = t.id;
        song.credits.copyright = "Public Domain";
        song.credits.ccliNumber = "22025";
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        const int last = 2;   // kLyrics has three slides
        QVERIFY(m_services->goLive(0, last));
        auto credit = [this] { return m_live->content().regions.value("credit").text; };
        QCOMPARE(credit(), QStringLiteral("Amazing Grace\nPublic Domain\nCCLI Song # 22025 · CCLI License # 7654321"));

        QVERIFY(license->setNumber("1111111"));
        QCOMPARE(credit(), QStringLiteral("Amazing Grace\nPublic Domain\nCCLI Song # 22025 · CCLI License # 1111111"));
        QCOMPARE(m_live->slideIndex(), last);
    }

    // #93 with #44: a template change re-renders a library song as it went live, so an edit
    // saved since still waits for the next go-live.
    void aTemplateChangeDoesntBringInALiveSongsUnshownEdit()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const QStringList ids = makeSongs({"Amazing Grace"});
        m_songs->select(ids[0]);
        QVERIFY(m_songs->goLive(0));
        const QString shown = m_live->currentText();

        Song song = *m_songs->loadSong(QUuid::fromString(ids[0]));
        song.groups[0].slides[0] = "Edited since";
        const SongStore::Result saved = m_songs->saveSong(song);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Any";
        QVERIFY(templates->save(t).ok);

        QCOMPARE(m_live->currentText(), shown);
    }

    // #93 review: deleting the song that's live in a service never blanks the output. The
    // copy on screen stays and the operator is told.
    void deletingTheLiveSongKeepsItOnScreen()
    {
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(m_services->goLive(0, 1));
        const QString shown = m_live->currentText();

        QVERIFY(m_songs->removeSong(ids[0]));
        QCOMPARE(m_live->currentText(), shown);
        QCOMPARE(m_live->slideIndex(), 1);
        QQuickItem *banner = findItem(window->contentItem(), "liveHeldBack");
        QVERIFY(banner);
        QTRY_VERIFY(banner->isVisible());

        QVERIFY(m_services->goLive(1, 0));
        QTRY_VERIFY(!banner->isVisible());
    }

    // #93: a stored template that can't be read is left out and logged; what uses it shows
    // in the built-in, never blank.
    void anUnreadableTemplateFallsBackToTheBuiltIn()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Damaged";
        t.regions[0].style.fontFamily = "Avenir";
        QVERIFY(templates->save(t).ok);
        const QStringList ids = makeSongs({"Amazing Grace"});
        Song song = *m_songs->loadSong(QUuid::fromString(ids[0]));
        song.defaultTemplate = t.id;
        const SongStore::Result saved = m_songs->saveSong(song);
        QVERIFY2(saved.ok, qPrintable(saved.error));

        {
            QSqlQuery q(m_songs->library()->database());
            q.prepare("UPDATE template SET body = '{not json' WHERE id = ?");
            q.addBindValue(t.id.toString(QUuid::WithoutBraces));
            QVERIFY2(q.exec() && q.numRowsAffected() == 1, qPrintable(q.lastError().text()));
        }
        const QString folder = m_songs->folder();   // a copy: openLibrary closes the old library first
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("template \"Damaged\":"));
        QVERIFY(m_songs->openLibrary(folder));   // re-read, as at startup

        QVERIFY(!templates->templates().contains(t.id));
        QVERIFY(m_services->createService("Sunday"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("built-in"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->goLive(0, 0));
        QCOMPARE(m_live->content().regions.value("main").style.fontFamily,
                 builtInLyricsTemplate().regions[0].style.fontFamily);
        QVERIFY(m_services->items()[0].toMap()["warnings"].toString().contains("built-in"));
    }

    // #93: the grid's tiles draw the slide's content, so a preview matches the output.
    void previewTilesRenderThroughTheSlidesTemplate()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Ours";
        t.regions[0].style.fontFamily = "Georgia";
        t.regions[0].style.frame = QRectF(0.1, 0.6, 0.8, 0.3);
        QVERIFY(templates->save(t).ok);
        const QStringList ids = makeSongs({"Amazing Grace"});
        Song song = *m_songs->loadSong(QUuid::fromString(ids[0]));
        song.defaultTemplate = t.id;
        const SongStore::Result saved = m_songs->saveSong(song);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        m_songs->select(ids[0]);

        QQuickWindow *window = loadOperatorWindow();
        const auto lyricsA = [&]() -> QQuickItem * {
            QQuickItem *preview = findItem(window->contentItem(), "slideTile1");
            return preview ? findItem(preview, "lyricsA") : nullptr;
        };
        QQuickItem *text = nullptr;
        QTRY_VERIFY((text = lyricsA()) && !text->property("text").toString().isEmpty());
        QCOMPARE(text->property("font").value<QFont>().family(), QStringLiteral("Georgia"));
        // The frame sits where the template puts it, at the tile's scale.
        auto *box = text->parentItem()->parentItem();   // the region's RegionBox
        QCOMPARE(box->y(), box->parentItem()->height() * 0.6);

        QVERIFY(m_songs->goLive(1));   // the output gets the same content
        Content shown = m_live->content();
        shown.song.reset();   // only the live layer names its song (#378)
        QCOMPARE(shown, m_songs->selectedSlides()[1].toMap()["content"].value<Content>());
    }

    // #93: an item that shows, but not as asked, is marked in the service list.
    void anItemWhoseTemplateIsMissingIsMarked()
    {
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        Song song = *m_songs->loadSong(QUuid::fromString(ids[0]));
        song.defaultTemplate = QUuid::createUuid();   // a template that's gone
        const SongStore::Result saved = m_songs->saveSong(song);
        QVERIFY2(saved.ok, qPrintable(saved.error));
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        QQuickWindow *window = loadOperatorWindow();
        QTRY_VERIFY(shown(window, "itemWarning0"));
        QVERIFY(m_services->items()[0].toMap()["warnings"].toString().contains("built-in"));
        QVERIFY(!findItem(window->contentItem(), "itemWarning1")->isVisible());
    }

    // #95: a service item can use another template for this service only.
    void anItemsTemplateIsChosenFromTheServiceList()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = "Christmas";
        t.regions[0].style.color = "#ff0000";
        QVERIFY(templates->save(t).ok);
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        const QString tid = t.id.toString(QUuid::WithoutBraces);

        QVERIFY(m_services->setItemTemplate(service, itemId(0), tid));
        QCOMPARE(m_services->items()[0].toMap()["templateId"].toString(), tid);
        QCOMPARE(m_services->items()[1].toMap()["templateId"].toString(), QString());
        QVERIFY(m_services->goLive(0, 1));
        QCOMPARE(m_live->content().regions.value("main").style.color, QStringLiteral("#ff0000"));
        // Saved with the service; the song itself keeps its own template.
        const Service stored = *ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()));
        QCOMPARE(overrideTemplateId(stored.items[0].overrides), t.id);
        QVERIFY(m_songs->loadSong(QUuid::fromString(ids[0]))->defaultTemplate.isNull());

        QVERIFY(m_services->setItemTemplate(service, itemId(0), ""));   // back to the song's
        QCOMPARE(m_services->items()[0].toMap()["templateId"].toString(), QString());
        QCOMPARE(m_live->content().regions.value("main").style.color, builtInLyricsTemplate().regions[0].style.color);
        QVERIFY(!m_services->setItemTemplate(service, QUuid::createUuid().toString(QUuid::WithoutBraces), tid));
    }

    // #99: media goes into a service where it's dropped, or after the selection.
    void mediaIsAddedToAServiceWhereItsDropped()
    {
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        const QUuid asset = QUuid::createUuid();
        QVERIFY(m_services->addMedia(service, asset.toString(QUuid::WithoutBraces), "Countdown", 1));
        QCOMPARE(titles(m_services->items()), (QStringList{"Amazing Grace", "Countdown", "Holy Spirit"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(m_services->addMedia(service, asset.toString(QUuid::WithoutBraces), "Announcements", -1));
        QCOMPARE(titles(m_services->items()), (QStringList{"Amazing Grace", "Countdown", "Announcements", "Holy Spirit"}));
        QVERIFY(!m_services->addMedia(service, "", "Nothing", -1));
        QVERIFY(!m_services->addMedia(service, asset.toString(QUuid::WithoutBraces), "Too far", 9));

        const Service stored = *ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()));
        QCOMPARE(stored.items[1].kind, ServiceItem::Kind::Media);
        QCOMPARE(stored.items[1].ref, asset);
        QCOMPARE(m_services->items()[1].toMap()["kind"].toString(), QStringLiteral("media"));
        QVERIFY(m_services->items()[1].toMap()["hasSlides"].toBool());
        // A media item is its asset: an override of it wouldn't show.
        QVERIFY(!m_services->items()[1].toMap()["canHaveBackground"].toBool());
        QVERIFY(m_services->items()[0].toMap()["canHaveBackground"].toBool());
    }

    // #263: a song dropped on the service is inserted at the drop position, like media.
    void aSongIsAddedToAServiceWhereItsDropped()
    {
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit", "Way Maker"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        QVERIFY(m_services->addSong(ids[2], 1));
        QCOMPARE(titles(m_services->items()), (QStringList{"Amazing Grace", "Way Maker", "Holy Spirit"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(m_services->addSong(ids[0], -1));
        QCOMPARE(titles(m_services->items()), (QStringList{"Amazing Grace", "Way Maker", "Amazing Grace", "Holy Spirit"}));
        QVERIFY(m_services->addSong(ids[1], 4));   // the end
        QCOMPARE(titles(m_services->items()).last(), QStringLiteral("Holy Spirit"));
        QVERIFY(!m_services->addSong(ids[0], 6));
        QVERIFY(!m_services->addSong(ids[0], -2));
        QCOMPARE(m_services->items().size(), 5);
    }

    // #99: an item's background and the service's default are set from the service list,
    // saved with the service, and reach LiveState.
    void backgroundsAreSetFromTheServiceList()
    {
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        // Real files: LiveState checks each against the media library before it goes up.
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QTemporaryDir in;
        for (const auto &[name, color] : {std::pair{"Cross.png", Qt::blue}, std::pair{"Sunrise.png", Qt::red}}) {
            QImage image(16, 9, QImage::Format_RGB32);
            image.fill(color);
            QVERIFY(image.save(in.filePath(name)));
        }
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        QVERIFY(media->importFiles({QUrl::fromLocalFile(in.path())}));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(media->assets().size(), 2);
        const QString own = media->assets()[0].toMap().value("id").toString();
        const QString fallback = media->assets()[1].toMap().value("id").toString();

        const QString service = m_services->openId();
        QVERIFY(m_services->setItemBackground(service, itemId(0), own));
        QVERIFY(m_services->setServiceBackground(service, fallback));
        QCOMPARE(m_services->items()[0].toMap()["backgroundId"].toString(), own);
        QCOMPARE(m_services->items()[1].toMap()["backgroundId"].toString(), QString());
        QCOMPARE(m_services->serviceBackgroundId(), fallback);
        QVERIFY(!m_services->setItemBackground(service, QUuid::createUuid().toString(QUuid::WithoutBraces), own));

        const Service stored = *ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()));
        QCOMPARE(overrideBackground(stored.items[0].overrides).mediaAsset(), QUuid::fromString(own));
        QCOMPARE(stored.defaultBackground.mediaAsset(), QUuid::fromString(fallback));

        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->backgroundId(), own);
        QVERIFY(m_live->pickBackground(""));
        QVERIFY(m_services->goLive(1));
        QCOMPARE(m_live->backgroundId(), fallback);   // the default fills the empty layer

        QVERIFY(m_services->setItemBackground(service, itemId(0), ""));
        QVERIFY(m_services->setServiceBackground(service, ""));
        const Service cleared = *ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()));
        QVERIFY(overrideBackground(cleared.items[0].overrides).mediaAsset().isNull());
        QVERIFY(cleared.defaultBackground.isNull());
        QCOMPARE(m_services->serviceBackgroundId(), QString());
    }

    // An item's background and the service's default can be a solid color (#399) in the form the picker
    // returns, and they go live without a media check.
    void anItemAndAServiceCanHaveAColorBackground()
    {
        const QStringList ids = makeSongs({"Amazing Grace", "Holy Spirit"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addSong(ids[1]));
        const QString service = m_services->openId();
        QVERIFY(m_services->setItemBackground(service, itemId(0), "#336699"));
        QVERIFY(m_services->setServiceBackground(service, "#000000"));
        QCOMPARE(m_services->items()[0].toMap()["backgroundId"].toString(), QStringLiteral("#336699"));
        QCOMPARE(m_services->serviceBackgroundId(), QStringLiteral("#000000"));
        const Service stored = *ServiceStore(*m_songs->library()).load(QUuid::fromString(service));
        QCOMPARE(overrideBackground(stored.items[0].overrides), BackgroundRef::solid("#336699"));
        QCOMPARE(stored.defaultBackground, BackgroundRef::solid("#000000"));
        // Something that isn't a background is refused and clears nothing.
        QVERIFY(!m_services->setItemBackground(service, itemId(0), "#bad"));
        QVERIFY(!m_services->setServiceBackground(service, "#bad"));
        QCOMPARE(m_services->items()[0].toMap()["backgroundId"].toString(), QStringLiteral("#336699"));
        QCOMPARE(m_services->serviceBackgroundId(), QStringLiteral("#000000"));

        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->backgroundId(), QStringLiteral("#336699"));
        QVERIFY(m_live->pickBackground(""));
        QVERIFY(m_services->goLive(1));
        QCOMPARE(m_live->backgroundId(), QStringLiteral("#000000"));   // the default fills the empty layer
    }

    // Adding items requires the open service's id (#130). The service list refuses any
    // other id, writes a report, and changes neither service. Service-level edits act on
    // any service (#466, tst_serviceedits).
    void serviceMutatorsRefuseANonOpenService()
    {
        const QString asset = importImage("Sunrise");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(christmas != easter);
        QTRY_VERIFY(!m_services->preflightChecking());

        QVERIFY(!m_services->addHeader(easter, "Welcome"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->addText(easter, "Notes", "Body"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->addMedia(easter, asset, "Sunrise", -1));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));

        ServiceStore store(*m_songs->library());
        const auto storedEaster = store.load(QUuid::fromString(easter));
        const auto storedChristmas = store.load(QUuid::fromString(christmas));
        QVERIFY(storedEaster.has_value() && storedChristmas.has_value());
        QCOMPARE(storedEaster->title, QStringLiteral("Easter Sunday"));
        QCOMPARE(storedChristmas->title, QStringLiteral("Christmas"));
        QVERIFY(storedEaster->items.isEmpty());
        QVERIFY(storedChristmas->items.isEmpty());
        QVERIFY(storedEaster->defaultBackground.isNull());
        QVERIFY(storedChristmas->defaultBackground.isNull());
    }

    // #130: item-level mutators check the open service and item id inside ServiceList,
    // follow moved items by id, refuse removed items, and guard setItemBackground by kind.
    void itemMutatorsCheckServiceItemAndBackgroundKind()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template custom = builtInLyricsTemplate();
        custom.id = QUuid();
        custom.name = "Festive";
        QVERIFY(templates->save(custom).ok);
        const QString tid = custom.id.toString(QUuid::WithoutBraces);
        const QStringList songs = makeSongs({"Amazing Grace"});
        const QString asset = importImage("Sunrise");

        const QString easter = openImportedService({"Unknown Song"});
        QVERIFY(m_services->addHeader(easter, "Welcome"));
        QVERIFY(m_services->addMedia(easter, asset, "Countdown", -1));
        QVERIFY(m_services->addText(easter, "Notes", "Body"));
        QVERIFY(m_services->addSong(songs[0]));
        const QString placeholderId = itemId(0);
        const QString headerId = itemId(1);
        const QString mediaId = itemId(2);
        const QString textId = itemId(3);
        const QString songId = itemId(4);

        // Only songs and text items can carry a background override; refusing any other kind
        // explains why instead of leaving an earlier report on screen.
        QVERIFY(!m_services->removeItem(easter, QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        for (const QString &unsupported : {placeholderId, headerId, mediaId}) {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->setItemBackground(easter, unsupported, asset));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("can't have a background"), qPrintable(m_services->report()));
        }
        QVERIFY(m_services->setItemBackground(easter, textId, asset));
        QVERIFY(m_services->setItemBackground(easter, songId, asset));
        ServiceStore store(*m_songs->library());
        {
            const Service stored = *store.load(QUuid::fromString(easter));
            QVERIFY(overrideBackground(stored.items[0].overrides).mediaAsset().isNull());
            QVERIFY(overrideBackground(stored.items[1].overrides).mediaAsset().isNull());
            QVERIFY(overrideBackground(stored.items[2].overrides).mediaAsset().isNull());
            QCOMPARE(overrideBackground(stored.items[3].overrides).mediaAsset(), QUuid::fromString(asset));
            QCOMPARE(overrideBackground(stored.items[4].overrides).mediaAsset(), QUuid::fromString(asset));
        }

        // Same report under the lock if another program turned the item into a header on disk.
        {
            Service onDisk = *store.load(QUuid::fromString(easter));
            onDisk.items[3].kind = ServiceItem::Kind::Header;
            onDisk.items[3].overrides = {};
            QVERIFY(store.save(onDisk).ok);
            QVERIFY(!m_services->removeItem(easter, QUuid::createUuid().toString(QUuid::WithoutBraces)));
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->setItemBackground(easter, textId, asset));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("can't have a background"), qPrintable(m_services->report()));
            const Service after = *store.load(QUuid::fromString(easter));
            QVERIFY(overrideBackground(after.items[3].overrides).mediaAsset().isNull());
            // Restore text item for the rest of the test.
            onDisk.items[3].kind = ServiceItem::Kind::Text;
            QVERIFY(store.save(onDisk).ok);
        }

        // Another service opens: every item mutator targeting Easter is refused and changes neither.
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(!m_services->setItemTemplate(easter, songId, tid));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->setItemBackground(easter, songId, ""));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->linkSong(easter, placeholderId, songs[0]));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->leaveBlank(easter, placeholderId));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->removeItem(easter, headerId));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QCOMPARE(store.load(QUuid::fromString(christmas))->items.size(), 1);
        QCOMPARE(store.load(QUuid::fromString(easter))->items.size(), 5);

        // Back in Easter: moving an item still addresses it by id, and removing it makes all
        // item mutators refuse with a report and touch nothing else.
        QVERIFY(m_services->openService(easter));
        QVERIFY(m_services->moveItem(4, 0));   // song moves from 4 to 0
        QVERIFY(m_services->setItemTemplate(easter, songId, tid));
        QCOMPARE(item(0)["templateId"].toString(), tid);
        QCOMPARE(item(4)["templateId"].toString(), QString());

        QVERIFY(m_services->removeItem(easter, headerId));
        QVERIFY(!m_services->setItemTemplate(easter, headerId, tid));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->setItemBackground(easter, headerId, asset));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->linkSong(easter, headerId, songs[0]));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->leaveBlank(easter, headerId));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QVERIFY(!m_services->removeItem(easter, headerId));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QCOMPARE(m_services->items().size(), 4);
    }

    // #130 review: every id-addressed item mutator resolves the item by QUuid directly inside
    // the locked edit (no index round-trip, no stale pre-lock kind check), so edits still
    // land on the right item after another program reorders or updates the service on disk.
    void idMutatorsFollowItemsAfterExternalReorder()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template custom = builtInLyricsTemplate();
        custom.id = QUuid();
        custom.name = "Festive";
        QVERIFY(templates->save(custom).ok);
        const QString tid = custom.id.toString(QUuid::WithoutBraces);
        const QStringList songs = makeSongs({"Grace Alpha", "Amazing Grace"});
        const QString asset = importImage("Sunrise");

        const QString easter = openImportedService({"Grace Alpha", "Grace Beta"});
        QVERIFY(m_services->addHeader(easter, "Welcome"));
        QVERIFY(m_services->addSong(songs[1]));
        QVERIFY(m_services->addText(easter, "Notes", "Body"));
        const QString placeholderAId = itemId(0);
        const QString placeholderBId = itemId(1);
        const QString headerId = itemId(2);
        const QString songId = itemId(3);
        const QString textId = itemId(4);

        ServiceStore store(*m_songs->library());
        auto reverseOnDisk = [&] {
            Service s = *store.load(QUuid::fromString(easter));
            std::reverse(s.items.begin(), s.items.end());
            QVERIFY(store.save(s).ok);
        };
        auto findById = [&](const QString &id) -> QVariantMap {
            for (const QVariant &v : m_services->items()) {
                const QVariantMap m = v.toMap();
                if (m.value("id").toString() == id)
                    return m;
            }
            return {};
        };

        // Template edit lands on songId even though another program reversed the list on disk.
        reverseOnDisk();
        QVERIFY(m_services->setItemTemplate(easter, songId, tid));
        QCOMPARE(findById(songId)["templateId"].toString(), tid);
        QCOMPARE(findById(textId)["templateId"].toString(), QString());

        // Background edit lands on textId after another external reorder.
        reverseOnDisk();
        QVERIFY(m_services->setItemBackground(easter, textId, asset));
        QCOMPARE(findById(textId)["backgroundId"].toString(), asset);
        QCOMPARE(findById(songId)["backgroundId"].toString(), QString());

        // linkSong and leaveBlank each hit their target placeholder after external reorders.
        reverseOnDisk();
        QVERIFY(m_services->linkSong(easter, placeholderAId, songs[0]));
        QCOMPARE(findById(placeholderAId)["kind"].toString(), QStringLiteral("song"));
        QCOMPARE(findById(placeholderBId)["kind"].toString(), QStringLiteral("placeholder"));

        reverseOnDisk();
        QVERIFY(m_services->leaveBlank(easter, placeholderBId));
        QCOMPARE(findById(placeholderBId)["kind"].toString(), QStringLiteral("text"));

        // Kind check runs under the lock on the stored item: if another program turned the
        // item into a text slide while reordering, setItemBackground accepts it instead of
        // rejecting on a stale pre-lock index lookup.
        {
            Service s = *store.load(QUuid::fromString(easter));
            std::reverse(s.items.begin(), s.items.end());
            for (ServiceItem &it : s.items) {
                if (it.id == QUuid::fromString(headerId))
                    it.kind = ServiceItem::Kind::Text;
            }
            QVERIFY(store.save(s).ok);
        }
        QVERIFY(m_services->setItemBackground(easter, headerId, asset));
        QCOMPARE(findById(headerId)["backgroundId"].toString(), asset);

        // removeItem removes only headerId after another external reorder.
        reverseOnDisk();
        QVERIFY(m_services->removeItem(easter, headerId));
        QCOMPARE(m_services->items().size(), 4);
        QVERIFY(findById(headerId).isEmpty());
        QVERIFY(!findById(songId).isEmpty());
        QVERIFY(!findById(textId).isEmpty());
        QVERIFY(!findById(placeholderAId).isEmpty());
        QVERIFY(!findById(placeholderBId).isEmpty());
    }

    // The "Default background…" picker captures the service it was opened for (#130, #466).
    // If another service opens while the picker is up, choosing an asset or "None" still sets
    // the captured service's default background and leaves the newly open service unchanged.
    void defaultBackgroundChosenAfterAnotherServiceOpenedSetsItsOwn()
    {
        const QString first = importImage("First");
        const QString second = importImage("Second");
        const QString third = importImage("Third");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->setServiceBackground(easter, first));
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->setServiceBackground(christmas, second));
        QVERIFY(m_services->openService(easter));

        QQuickWindow *window = loadOperatorWindow();
        QObject *serviceMenu = window->findChild<QObject *>("serviceMenu");
        QObject *action = window->findChild<QObject *>("serviceBackground");
        QObject *picker = window->findChild<QObject *>("serviceBackgroundPicker");
        QVERIFY(serviceMenu && action && picker);

        auto openDefaultPicker = [&] {
            QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
            QTRY_VERIFY(serviceMenu->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(action, "triggered"));
            QTRY_VERIFY(picker->property("visible").toBool());
        };

        // Choosing a new asset after another service opened sets Easter's default background.
        openDefaultPicker();
        QVERIFY(m_services->openService(christmas));
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, third)));
        QCOMPARE(m_services->serviceBackgroundId(), second);
        ServiceStore store(*m_songs->library());
        QCOMPARE(store.load(QUuid::fromString(easter))->defaultBackground.mediaAsset(), QUuid::fromString(third));
        QCOMPARE(store.load(QUuid::fromString(christmas))->defaultBackground.mediaAsset(), QUuid::fromString(second));

        // So does choosing "None".
        QVERIFY(m_services->openService(easter));
        openDefaultPicker();
        QVERIFY(m_services->openService(christmas));
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, QString())));
        QCOMPARE(m_services->serviceBackgroundId(), second);
        QVERIFY(store.load(QUuid::fromString(easter))->defaultBackground.isNull());
        QCOMPARE(store.load(QUuid::fromString(christmas))->defaultBackground.mediaAsset(), QUuid::fromString(second));

        // While the same service stays open, picking an asset or "None" shows immediately.
        QVERIFY(m_services->openService(easter));
        openDefaultPicker();
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, third)));
        QCOMPARE(m_services->serviceBackgroundId(), third);
        QCOMPARE(store.load(QUuid::fromString(easter))->defaultBackground.mediaAsset(), QUuid::fromString(third));

        openDefaultPicker();
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, QString())));
        QCOMPARE(m_services->serviceBackgroundId(), QString());
        QVERIFY(store.load(QUuid::fromString(easter))->defaultBackground.isNull());
        QCOMPARE(store.load(QUuid::fromString(christmas))->defaultBackground.mediaAsset(), QUuid::fromString(second));
    }

    // #208: tst_apibibles tests what this action does.
    void refreshScriptureReachesApiBibles()
    {
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QQuickWindow *window = loadOperatorWindow();
        QObject *serviceMenu = window->findChild<QObject *>("serviceMenu");
        QObject *action = window->findChild<QObject *>("refreshScripture");
        QVERIFY(serviceMenu && action);
        serviceMenu->setProperty("serviceId", easter);
        QVERIFY(!action->property("enabled").toBool());   // no translation from API.Bible
        BibleTranslation t{{}, "NXT", "Next Test Bible", "api_bible", R"({"bibleId":"nxt-01"})", "api_terms", "NXT", {}, true};
        QVERIFY(TranslationStore(*m_songs->library()).save(t).ok);
        m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary")->registryChanged();
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "triggered"));
        QTRY_COMPARE(m_services->report(), "No reading in this service gets its text from API.Bible.");
    }

    // #354 entry points. The service menu's Pre-service check… opens the check's list and checks
    // the media again. The service list's Review… opens the list. Check Again checks again.
    // Displays… opens the Displays tab. Offscreen, no display is free for the audience or stage
    // outputs, so the check always finds problems here.
    void thePreserviceCheckEntryPointsReachTheCheck()
    {
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QTRY_VERIFY(!m_services->preflightChecking());
        QQuickWindow *window = loadOperatorWindow();
        QObject *serviceMenu = window->findChild<QObject *>("serviceMenu");
        QObject *action = window->findChild<QObject *>("preserviceCheck");
        QObject *dialog = window->findChild<QObject *>("preserviceDialog");
        QVERIFY(serviceMenu && action && dialog);

        serviceMenu->setProperty("serviceId", easter);
        QVERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "triggered"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY2(m_services->report().contains("Checked the media in \"Easter Sunday\""),
                     qPrintable(m_services->report()));
        QQuickItem *lines = item(window, "preserviceLines");
        QTRY_VERIFY(lines->property("count").toInt() >= 6);   // a line or more for each area

        QSignalSpy reports(m_services, &ServiceList::reportChanged);
        QVERIFY(QMetaObject::invokeMethod(item(window, "preserviceCheckAgain"), "clicked"));
        QTRY_VERIFY(reports.count() >= 2);   // Checking…, then what it found
        QTRY_VERIFY2(m_services->report().contains("Checked the media in \"Easter Sunday\""),
                     qPrintable(m_services->report()));

        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(item(window, "preserviceDisplays"), "clicked"));
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(findItem(settings->contentItem(), "settingsTabs")->property("currentIndex").toInt(), 2);
        settings->close();

        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QQuickItem *problems = item(window, "preserviceProblems");
        QTRY_VERIFY(problems->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item(window, "preserviceReview"), "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());

        // A service row that isn't open has no pre-service check. Displays and MIDI belong to
        // this computer, so the check is only for the service about to go live.
        QVERIFY(m_services->createService("Christmas"));
        QVERIFY(!action->property("enabled").toBool());   // the menu is still Easter's
    }

    // Tests the #546 entry point. When the check finds that the plan changed since import, its
    // Planning Center line offers Update from Planning Center…, which reads the plan so the operator
    // can review the update.
    void thePreserviceCheckOffersTheUpdateWhenThePlanChanged()
    {
        using namespace visualis::testing;
        FakePlanningCenter server;
        serveFixtures(server);
        QNetworkAccessManager network;
        auto *importer = m_engine->singletonInstance<PlanImporter *>("Visualis.Ui", "PlanImporter");
        importer->setSongLibrary(m_songs);
        importer->setClient(fakeClient(network, server.url()));
        const auto dropClient = qScopeGuard([importer] { importer->setClient(nullptr); });   // before `network` goes
        QSignalSpy imported(importer, &PlanImporter::imported);
        importer->importPlan("1001", "5001");
        QVERIFY(idle(*importer));
        QCOMPARE(imported.size(), 1);
        const QString id = imported[0][0].toString();
        QVERIFY(m_services->openService(id));
        const auto changePlan = [&server] {   // for one read: the fake server's queue is spent after it
            server.clear(kItems);
            server.onBody(kItems, fixtureWith("items_page1.json", [](QJsonArray &items) { retitle(items, "9002", "Worship Set"); }));
            server.on(kItems, {"items_page2.json"});
        };
        changePlan();

        QQuickWindow *window = loadOperatorWindow();
        QObject *dialog = window->findChild<QObject *>("preserviceDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "check"));
        QQuickItem *lines = item(window, "preserviceLines");
        // Every line has the button, but only the line that offers the update shows it.
        const auto shownUpdate = [lines]() -> QQuickItem * {
            for (QQuickItem *row : lines->property("contentItem").value<QQuickItem *>()->childItems()) {
                if (QQuickItem *button = findItem(row, "preserviceUpdateFromPlan"); button && button->isVisible())
                    return button;
            }
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(shownUpdate(), kLoadedWaitMs);

        changePlan();
        QVERIFY(QMetaObject::invokeMethod(shownUpdate(), "clicked"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(window->findChild<QObject *>("reimportDialog")->property("visible").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(importer->reimportServiceId(), id, kLoadedWaitMs);
        importer->cancelReimport();
    }

    // #130: service, add, and media tile menus close when another service opens, and neither
    // stale menu triggers nor already-open dialogs can change the newly opened service. The
    // service menu's own actions still act on the service the menu was opened for (#466).
    void serviceMenusAndDialogsKeepToTheirServiceAfterAnotherOpens()
    {
        const QString cross = importImage("Cross");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->openService(easter));
        QTRY_VERIFY(!m_services->preflightChecking());

        QQuickWindow *window = loadOperatorWindow();
        QObject *serviceMenu = window->findChild<QObject *>("serviceMenu");
        QObject *addMenu = window->findChild<QObject *>("addMenu");
        QObject *renameAction = window->findChild<QObject *>("renameService");
        QObject *checkMediaAction = window->findChild<QObject *>("checkMedia");
        QObject *deleteAction = window->findChild<QObject *>("deleteService");
        QObject *addHeaderAction = menuEntry(window, "addMenu", "addHeader");
        QObject *addBlankAction = menuEntry(window, "addMenu", "addBlank");
        QObject *nameDialog = window->findChild<QObject *>("serviceNameDialog");
        QObject *deleteDialog = window->findChild<QObject *>("deleteServiceDialog");
        QObject *tileMenu = window->findChild<QObject *>("mediaTileMenu");
        QObject *addMediaAction = window->findChild<QObject *>("addMediaToService");
        QVERIFY(serviceMenu && addMenu && renameAction && checkMediaAction && deleteAction);
        QVERIFY(addHeaderAction && addBlankAction && nameDialog && deleteDialog && tileMenu && addMediaAction);

        ServiceStore store(*m_songs->library());

        // serviceMenu closes when Christmas opens. A stale Check media trigger still checks Easter.
        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QTRY_VERIFY(!serviceMenu->property("visible").toBool());
        QTRY_VERIFY(!m_services->preflightChecking());
        QVERIFY(QMetaObject::invokeMethod(checkMediaAction, "triggered"));
        QTRY_VERIFY2(m_services->report().contains("Checked the media in \"Easter Sunday\""),
                     qPrintable(m_services->report()));

        // A Rename dialog opened for Easter and accepted after Christmas opens renames Easter.
        QVERIFY(m_services->openService(easter));
        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(renameAction, "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Easter Morning");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QCOMPARE(store.load(QUuid::fromString(easter))->title, QStringLiteral("Easter Morning"));
        QCOMPARE(store.load(QUuid::fromString(christmas))->title, QStringLiteral("Christmas"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Christmas"));

        // addMenu closes when Christmas opens, and stale blank / add-header dialog are refused.
        QVERIFY(m_services->openService(easter));
        QVERIFY(QMetaObject::invokeMethod(addMenu, "open"));
        QTRY_VERIFY(addMenu->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QTRY_VERIFY(!addMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addBlankAction, "triggered"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(store.load(QUuid::fromString(christmas))->items.isEmpty());
        QVERIFY(store.load(QUuid::fromString(easter))->items.isEmpty());

        QVERIFY(m_services->openService(easter));
        QVERIFY(QMetaObject::invokeMethod(addMenu, "open"));
        QTRY_VERIFY(addMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addHeaderAction, "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Stale Header");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(store.load(QUuid::fromString(christmas))->items.isEmpty());
        QVERIFY(store.load(QUuid::fromString(easter))->items.isEmpty());

        // Media tile menu closes when Christmas opens, and stale Add to service is refused.
        QVERIFY(m_services->openService(easter));
        tileMenu->setProperty("assetId", cross);
        tileMenu->setProperty("mediaTitle", "Cross");
        QVERIFY(QMetaObject::invokeMethod(tileMenu, "open"));
        QTRY_VERIFY(tileMenu->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QTRY_VERIFY(!tileMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addMediaAction, "triggered"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(store.load(QUuid::fromString(christmas))->items.isEmpty());
        QVERIFY(store.load(QUuid::fromString(easter))->items.isEmpty());

        // A Delete dialog opened for Easter keeps showing Easter's title and deletes Easter
        // after Christmas opens.
        QVERIFY(m_services->openService(easter));
        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(deleteAction, "triggered"));
        QTRY_VERIFY(deleteDialog->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QCOMPARE(deleteDialog->property("title").toString(), QStringLiteral("Delete \"Easter Morning\"?"));
        QVERIFY(QMetaObject::invokeMethod(deleteDialog, "accept"));
        QVERIFY(!store.load(QUuid::fromString(easter)).has_value());
        QVERIFY(store.load(QUuid::fromString(christmas)).has_value());
        QCOMPARE(m_services->openTitle(), QStringLiteral("Christmas"));

        // Happy path: opening each menu before triggering edits the open service (Christmas).
        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(renameAction, "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Christmas Eve");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Christmas Eve"));

        QVERIFY(QMetaObject::invokeMethod(addMenu, "open"));
        QTRY_VERIFY(addMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addBlankAction, "triggered"));
        QCOMPARE(m_services->items().size(), 1);

        QVERIFY(QMetaObject::invokeMethod(tileMenu, "open"));
        QTRY_VERIFY(tileMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(addMediaAction, "triggered"));
        QCOMPARE(m_services->items().size(), 2);

        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(deleteAction, "triggered"));
        QTRY_VERIFY(deleteDialog->property("visible").toBool());
        QCOMPARE(deleteDialog->property("title").toString(), QStringLiteral("Delete \"Christmas Eve\"?"));
        QVERIFY(QMetaObject::invokeMethod(deleteDialog, "accept"));
        QVERIFY(!store.load(QUuid::fromString(christmas)).has_value());
        QVERIFY(m_services->openId().isEmpty());
    }

    // #226 review: a reading's Template menu lists scripture templates, a song's lyrics ones,
    // and a text item's title ones (#363). It also lists the item's current choice under its real kind.
    void theTemplateMenuListsTemplatesOfTheItemsKind()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template banner = builtInTitleTemplate();
        banner.id = QUuid();
        banner.name = "Banner";
        QVERIFY(templates->save(banner).ok);
        Service s;
        s.title = "Sunday";
        ServiceItem text;
        text.id = QUuid::createUuid();
        text.kind = ServiceItem::Kind::Text;
        text.title = "Welcome";
        ServiceItem song;
        song.id = QUuid::createUuid();
        song.kind = ServiceItem::Kind::Song;
        song.title = "Grace";
        song.ref = QUuid::createUuid();
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.title = "Scripture Reading";
        reading.body = "John 3:16";
        s.items = {song, reading, text};
        QVERIFY(ServiceStore(*m_songs->library()).save(s).ok);
        QVERIFY(m_services->openService(s.id.toString(QUuid::WithoutBraces)));

        QQuickWindow *window = loadOperatorWindow();
        QObject *itemMenu = window->findChild<QObject *>("itemMenu");
        QObject *templateMenu = menuEntry(window, "itemMenu", "itemTemplateMenu");
        QVERIFY(itemMenu && templateMenu);
        QStringList names;
        auto listed = [&](int index) {
            names.clear();
            m_services->select(index);
            QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
            QTRY_VERIFY(itemMenu->property("visible").toBool());
            for (int i = 0; i < templateMenu->property("count").toInt(); ++i) {
                QQuickItem *entry = nullptr;
                QMetaObject::invokeMethod(templateMenu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i));
                if (entry)
                    names << entry->property("text").toString();
            }
            QVERIFY(QMetaObject::invokeMethod(itemMenu, "close"));
            QTRY_VERIFY(!itemMenu->property("visible").toBool());
        };
        listed(1);
        QVERIFY2(names.contains("Scripture") && !names.contains("Lyrics") && !names.contains("Lower Third"),
                 qPrintable(names.join(", ")));
        QCOMPARE(names.value(0), QStringLiteral("The reading's default"));
        listed(0);
        QVERIFY2(names.contains("Lyrics") && !names.contains("Scripture") && !names.contains("Title")
                     && !names.contains("Lower Third"),
                 qPrintable(names.join(", ")));
        QCOMPARE(names.value(0), QStringLiteral("The song's own"));
        listed(2);
        // The built-in Title is the first entry only, not a row of its own as well; lower-third
        // templates are also offered for text items (#385).
        QVERIFY2(names.contains("Banner") && names.contains("Lower Third") && !names.contains("Title")
                     && !names.contains("Lyrics"),
                 qPrintable(names.join(", ")));
        QCOMPARE(names.value(0), QStringLiteral("The built-in Title"));

        // Picking one sets the text item's template.
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QQuickItem *title = nullptr;
        QVERIFY(QMetaObject::invokeMethod(templateMenu, "itemAt", Q_RETURN_ARG(QQuickItem *, title),
                                          Q_ARG(int, int(names.indexOf("Banner")))));
        QVERIFY(title);
        QVERIFY(QMetaObject::invokeMethod(title, "triggered"));
        QTRY_COMPARE(m_services->items()[2].toMap()["templateId"].toString(), banner.id.toString(QUuid::WithoutBraces));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());

        // Picking Lower Third from the text item's Template submenu sets it on the item (#385).
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QQuickItem *ltEntry = nullptr;
        QVERIFY(QMetaObject::invokeMethod(templateMenu, "itemAt", Q_RETURN_ARG(QQuickItem *, ltEntry),
                                          Q_ARG(int, int(names.indexOf("Lower Third")))));
        QVERIFY(ltEntry);
        QVERIFY(QMetaObject::invokeMethod(ltEntry, "triggered"));
        QTRY_COMPARE(m_services->items()[2].toMap()["templateId"].toString(),
                     builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());

        // A text item that picked a lyrics template before title templates existed still shows it.
        const QString textId = text.id.toString(QUuid::WithoutBraces);
        QVERIFY(m_services->setItemTemplate(m_services->openId(), textId, builtInLyricsTemplateId().toString(QUuid::WithoutBraces)));
        listed(2);
        QVERIFY2(names.contains("Banner") && names.contains("Lyrics"), qPrintable(names.join(", ")));
    }

    // #130: item and resolve menus bind both display and actions to their snapshot, close
    // when the open service or selected item changes, follow moved items by id, and refuse
    // when another service opens or the target item was removed.
    void itemAndResolveMenusFollowTheirSnapshot()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template custom = builtInLyricsTemplate();
        custom.id = QUuid();
        custom.name = "Festive";
        QVERIFY(templates->save(custom).ok);
        const QString tid = custom.id.toString(QUuid::WithoutBraces);
        const QStringList songs = makeSongs({"Grace Alpha", "Grace Beta"});
        const QString sunrise = importImage("Sunrise");

        const QString easter = openImportedService({"Grace Alpha", "Grace Beta"});
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addMedia(easter, sunrise, "Sunrise", -1));
        const QString easterPlaceholderA = itemId(0);
        const QString easterPlaceholderB = itemId(1);
        const QString easterSong = itemId(2);
        QVERIFY(m_services->setItemTemplate(easter, easterSong, tid));

        const QString christmas = openImportedService({"Christmas Song"});
        QVERIFY(m_services->addSong(songs[1]));
        const QString christmasSong = itemId(1);
        QVERIFY(m_services->setItemTemplate(christmas, christmasSong, tid));

        QQuickWindow *window = loadOperatorWindow();
        QObject *itemMenu = window->findChild<QObject *>("itemMenu");
        QObject *templateOwn = menuEntry(window, "itemMenu", "itemTemplateOwn");
        QObject *itemBackground = menuEntry(window, "itemMenu", "itemBackground");
        QObject *removeItem = menuEntry(window, "itemMenu", "removeServiceItem");
        QObject *resolveMenu = window->findChild<QObject *>("resolveMenu");
        QObject *resolvePaste = menuEntry(window, "resolveMenu", "resolvePaste");
        QObject *resolveLeaveBlank = menuEntry(window, "resolveMenu", "resolveLeaveBlank");
        QObject *removePlaceholder = menuEntry(window, "resolveMenu", "removePlaceholderItem");
        QObject *pasteDialog = window->findChild<QObject *>("resolvePasteDialog");
        QObject *picker = window->findChild<QObject *>("serviceBackgroundPicker");
        QVERIFY(itemMenu && templateOwn && itemBackground && removeItem);
        QVERIFY(resolveMenu && resolvePaste && resolveLeaveBlank && removePlaceholder && pasteDialog && picker);

        ServiceStore store(*m_songs->library());

        // 1. Another service opens while itemMenu, backgroundPicker, or pasteDialog is up.
        QVERIFY(m_services->openService(easter));
        m_services->select(2);   // easterSong
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        m_services->select(1);
        QVERIFY(QMetaObject::invokeMethod(removeItem, "triggered"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QVERIFY(QMetaObject::invokeMethod(templateOwn, "triggered"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QCOMPARE(store.load(QUuid::fromString(christmas))->items.size(), 2);
        QCOMPARE(overrideTemplateId(store.load(QUuid::fromString(christmas))->items[1].overrides), custom.id);
        QCOMPARE(store.load(QUuid::fromString(easter))->items.size(), 4);

        QVERIFY(m_services->openService(easter));
        m_services->select(0);   // easterPlaceholderA
        QVERIFY(QMetaObject::invokeMethod(resolveMenu, "open"));
        QTRY_VERIFY(resolveMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(resolvePaste, "triggered"));
        QTRY_VERIFY(pasteDialog->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        m_services->select(0);
        pasteDialog->findChild<QObject *>("pasteTitle")->setProperty("text", "Pasted Song");
        pasteDialog->findChild<QObject *>("pasteLyrics")->setProperty("text", "Verse 1\nHello world\n");
        QVERIFY(QMetaObject::invokeMethod(pasteDialog, "accept"));
        QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
        QCOMPARE(store.load(QUuid::fromString(christmas))->items[0].kind, ServiceItem::Kind::Placeholder);
        QCOMPARE(store.load(QUuid::fromString(easter))->items[0].kind, ServiceItem::Kind::Placeholder);
        QCOMPARE(m_songs->selectedTitle(), QStringLiteral("Pasted Song"));   // lyrics were still saved

        // 2. Same service, item updated while menu is open refreshes its checkmark for that
        // item id; then item moved and selection moved to another item: menu closes, display
        // stays bound to the snapshot, and a stale action targets the moved item by id.
        QVERIFY(m_services->openService(easter));
        m_services->select(2);   // easterSong (has custom template, canHaveBackground == true)
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QVERIFY(itemBackground->property("enabled").toBool());
        QVERIFY(!templateOwn->property("chosen").toBool());

        QVERIFY(m_services->setItemTemplate(easter, easterSong, ""));
        QVERIFY(itemMenu->property("visible").toBool());
        QVERIFY(templateOwn->property("chosen").toBool());
        QVERIFY(m_services->setItemTemplate(easter, easterSong, tid));
        QVERIFY(itemMenu->property("visible").toBool());
        QVERIFY(!templateOwn->property("chosen").toBool());

        QVERIFY(m_services->moveItem(2, 3));   // easterSong moves from 2 -> 3, media moves to 2
        m_services->select(2);                 // select media (canHaveBackground == false, no template)
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QVERIFY(itemBackground->property("enabled").toBool());   // snapshot, not live media item
        QVERIFY(!templateOwn->property("chosen").toBool());     // snapshot, not live media item
        QVERIFY(QMetaObject::invokeMethod(templateOwn, "triggered"));
        QCOMPARE(item(3)["templateId"].toString(), QString());   // cleared on moved easterSong

        // Resolve menu: selection moves from Placeholder A to Placeholder B -> menu closes,
        // suggestion row stays bound to Placeholder A's suggestion, and linking hits A with Song A.
        m_services->select(0);   // easterPlaceholderA ("Grace Alpha")
        QVERIFY(QMetaObject::invokeMethod(resolveMenu, "open"));
        QTRY_VERIFY(resolveMenu->property("visible").toBool());
        QObject *suggestion0 = menuEntry(window, "resolveMenu", "resolveSuggestion0");
        QVERIFY(suggestion0);
        QCOMPARE(suggestion0->property("text").toString(), QStringLiteral("Use \u201cGrace Alpha\u201d"));

        m_services->select(1);   // easterPlaceholderB ("Grace Beta")
        QTRY_VERIFY(!resolveMenu->property("visible").toBool());
        QCOMPARE(suggestion0->property("text").toString(), QStringLiteral("Use \u201cGrace Alpha\u201d"));
        QVERIFY(QMetaObject::invokeMethod(suggestion0, "triggered"));
        QCOMPARE(item(0)["id"].toString(), easterPlaceholderA);
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
        QCOMPARE(item(0)["title"].toString(), QStringLiteral("Grace Alpha"));
        QCOMPARE(item(1)["id"].toString(), easterPlaceholderB);
        QCOMPARE(item(1)["kind"].toString(), QStringLiteral("placeholder"));

        // 3. Same service, target item removed -> menu closes and stale action refuses without
        // touching the item that slid into its index.
        m_services->select(3);   // easterSong
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QVERIFY(m_services->removeItem(easter, easterSong));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(removeItem, "triggered"));
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
        QCOMPARE(m_services->items().size(), 3);

        // 4. Happy path: open menu (aboutToShow) before triggering item & resolve actions.
        m_services->select(0);   // linked Grace Alpha song
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(itemBackground, "triggered"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, sunrise)));
        QCOMPARE(item(0)["backgroundId"].toString(), sunrise);

        m_services->select(1);   // easterPlaceholderB
        QVERIFY(QMetaObject::invokeMethod(resolveMenu, "open"));
        QTRY_VERIFY(resolveMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(resolveLeaveBlank, "triggered"));
        QCOMPARE(item(1)["kind"].toString(), QStringLiteral("text"));

        m_services->select(2);   // Sunrise media item
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QVERIFY(!itemBackground->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(removeItem, "triggered"));
        QCOMPARE(m_services->items().size(), 2);
    }

    // #130 round 3: activating ServiceMenu items via real mouse clicks (not direct triggered
    // emission) exercises Qt Quick Controls' press/release activation and menu dismissal for
    // immediate mutations, submenu actions, and dialog-opening actions.
    void clickingServiceMenuItemsActivatesAndDismisses()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template custom = builtInLyricsTemplate();
        custom.id = QUuid();
        custom.name = "Festive";
        QVERIFY(templates->save(custom).ok);
        const QString tid = custom.id.toString(QUuid::WithoutBraces);
        const QStringList songs = makeSongs({"Grace Alpha"});
        const QString sunrise = importImage("Sunrise");

        const QString easter = openImportedService({"Unlinked Song"});
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addMedia(easter, sunrise, "Sunrise", -1));
        QVERIFY(m_services->setItemTemplate(easter, itemId(1), tid));

        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto clickQuickItem = [](QQuickItem *target) -> bool {
            if (!target || !target->window() || target->width() <= 0 || target->height() <= 0)
                return false;
            const QPoint pt = target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
            QTest::mouseClick(target->window(), Qt::LeftButton, {}, pt);
            return true;
        };

        QObject *itemMenu = window->findChild<QObject *>("itemMenu");
        auto *templateMenu = menuEntry(window, "itemMenu", "itemTemplateMenu");
        auto *templateOwn = qobject_cast<QQuickItem *>(menuEntry(window, "itemMenu", "itemTemplateOwn"));
        auto *itemBackground = qobject_cast<QQuickItem *>(menuEntry(window, "itemMenu", "itemBackground"));
        auto *removeItem = qobject_cast<QQuickItem *>(menuEntry(window, "itemMenu", "removeServiceItem"));
        QObject *resolveMenu = window->findChild<QObject *>("resolveMenu");
        auto *resolveLeaveBlank = qobject_cast<QQuickItem *>(menuEntry(window, "resolveMenu", "resolveLeaveBlank"));
        QObject *picker = window->findChild<QObject *>("serviceBackgroundPicker");
        QVERIFY(itemMenu && templateMenu && templateOwn && itemBackground && removeItem);
        QVERIFY(resolveMenu && resolveLeaveBlank && picker);

        // 1. Immediate mutation via real right-click -> click in resolveMenu ("Leave as a blank slide").
        QQuickItem *row0 = item(window, "serviceItem0");
        QVERIFY(row0);
        const QPoint row0Centre = row0->mapToScene(QPointF(row0->width() / 2, row0->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::RightButton, {}, row0Centre);
        QTRY_VERIFY(resolveMenu->property("visible").toBool());
        QTRY_VERIFY(resolveLeaveBlank->window() && resolveLeaveBlank->width() > 0 && resolveLeaveBlank->height() > 0);
        QVERIFY(clickQuickItem(resolveLeaveBlank));
        QTRY_VERIFY(!resolveMenu->property("visible").toBool());
        QTRY_COMPARE(item(0)["kind"].toString(), QStringLiteral("text"));

        // 2. Dialog-opening action via real right-click -> click in itemMenu ("Background…").
        QQuickItem *row1 = item(window, "serviceItem1");
        QVERIFY(row1);
        const QPoint row1Centre = row1->mapToScene(QPointF(row1->width() / 2, row1->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::RightButton, {}, row1Centre);
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QTRY_VERIFY(itemBackground->window() && itemBackground->width() > 0 && itemBackground->height() > 0);
        QVERIFY(clickQuickItem(itemBackground));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, sunrise)));
        QCOMPARE(item(1)["backgroundId"].toString(), sunrise);

        // 3. Submenu action via real right-click -> click "Template" -> click "The song's own".
        row1 = item(window, "serviceItem1");
        QVERIFY(row1);
        QTest::mouseClick(window, Qt::RightButton, {}, row1->mapToScene(QPointF(row1->width() / 2, row1->height() / 2)).toPoint());
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QQuickItem *submenuEntry = nullptr;
        for (int i = 0; i < itemMenu->property("count").toInt(); ++i) {
            QQuickItem *entry = nullptr;
            QVERIFY(QMetaObject::invokeMethod(itemMenu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i)));
            if (entry && entry->property("subMenu").value<QObject *>() == templateMenu) {
                submenuEntry = entry;
                break;
            }
        }
        QVERIFY(submenuEntry);
        QTRY_VERIFY(submenuEntry->window() && submenuEntry->width() > 0 && submenuEntry->height() > 0);
        QVERIFY(clickQuickItem(submenuEntry));
        QTRY_VERIFY(templateMenu->property("visible").toBool());
        QTRY_VERIFY(templateOwn->window() && templateOwn->width() > 0 && templateOwn->height() > 0);
        QVERIFY(clickQuickItem(templateOwn));
        QTRY_VERIFY(!templateMenu->property("visible").toBool());
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QCOMPARE(item(1)["templateId"].toString(), QString());

        // 4. Immediate destructive mutation via real right-click -> click ("Remove from service").
        QQuickItem *row2 = item(window, "serviceItem2");
        QVERIFY(row2);
        QTest::mouseClick(window, Qt::RightButton, {}, row2->mapToScene(QPointF(row2->width() / 2, row2->height() / 2)).toPoint());
        QTRY_VERIFY(itemMenu->property("visible").toBool());
        QTRY_VERIFY(removeItem->window() && removeItem->width() > 0 && removeItem->height() > 0);
        QVERIFY(clickQuickItem(removeItem));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QCOMPARE(m_services->items().size(), 2);
    }

    // #417: the operator picks a reading's reference look from its item menu. Other kinds have the menu disabled.
    void theReferenceMenuPicksAReadingsReferenceTemplate()
    {
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        Template look = builtInScriptureTemplate();
        look.id = QUuid();
        look.name = "Lower left";
        QVERIFY(templates->save(look).ok);
        const QUuid lookId = look.id;   // save gives it one
        QVERIFY(!lookId.isNull());
        Template versesOnly = builtInScriptureTemplate();   // nothing to draw the reference with
        versesOnly.id = QUuid();
        versesOnly.name = "Verses only";
        versesOnly.regions.removeIf([](const TextRegion &r) { return r.id == "reference"; });
        QVERIFY(templates->save(versesOnly).ok);
        Service s;
        s.title = "Sunday";
        ServiceItem song;
        song.id = QUuid::createUuid();
        song.kind = ServiceItem::Kind::Song;
        song.title = "Grace";
        song.ref = QUuid::createUuid();
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        reading.title = reading.body = "John 3:16";
        s.items = {song, reading};
        QVERIFY(ServiceStore(*m_songs->library()).save(s).ok);
        QVERIFY(m_services->openService(s.id.toString(QUuid::WithoutBraces)));

        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QObject *itemMenu = window->findChild<QObject *>("itemMenu");
        QObject *referenceMenu = menuEntry(window, "itemMenu", "itemReferenceMenu");
        QVERIFY(itemMenu && referenceMenu);
        auto openItemMenu = [&](int index) {
            m_services->select(index);
            QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
            QTRY_VERIFY(itemMenu->property("opened").toBool());
        };

        openItemMenu(0);
        QVERIFY(!referenceMenu->property("enabled").toBool());   // a song has no reference
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "close"));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());

        openItemMenu(1);
        QVERIFY(referenceMenu->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(referenceMenu, "open"));
        QTRY_VERIFY(referenceMenu->property("opened").toBool());
        const QString lookName = "itemReference_" + lookId.toString(QUuid::WithoutBraces);
        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = qobject_cast<QQuickItem *>(window->findChild<QObject *>(lookName))) && entry->width() > 0
                    && entry->height() > 0);
        QVERIFY(!menuEntry(window, "itemMenu", "itemReference_" + versesOnly.id.toString(QUuid::WithoutBraces)));
        QTest::mouseClick(window, Qt::LeftButton, {},
                          entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint());
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QCOMPARE(item(1)["referenceTemplateId"].toString(), lookId.toString(QUuid::WithoutBraces));

        // A chosen template that can't draw the reference (its box was removed) still shows, checked.
        const QString versesOnlyId = versesOnly.id.toString(QUuid::WithoutBraces);
        QVERIFY(m_services->setReadingReferenceTemplate(m_services->openId(), itemId(1), versesOnlyId));
        openItemMenu(1);
        QVERIFY(QMetaObject::invokeMethod(referenceMenu, "open"));
        QTRY_VERIFY(referenceMenu->property("opened").toBool());
        QObject *stale = nullptr;
        QTRY_VERIFY((stale = menuEntry(window, "itemMenu", "itemReference_" + versesOnlyId)));
        QVERIFY(stale->property("chosen").toBool());
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "close"));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());

        // A deleted one shows, checked, as missing.
        const QString deletedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVERIFY(m_services->setReadingReferenceTemplate(m_services->openId(), itemId(1), deletedId));
        openItemMenu(1);
        QVERIFY(QMetaObject::invokeMethod(referenceMenu, "open"));
        QTRY_VERIFY(referenceMenu->property("opened").toBool());
        QObject *missing = nullptr;
        QTRY_VERIFY((missing = menuEntry(window, "itemMenu", "itemReference_" + deletedId)));
        QVERIFY(missing->property("chosen").toBool());
        QCOMPARE(missing->property("text").toString(), QStringLiteral("Missing template"));
        QVERIFY(QMetaObject::invokeMethod(itemMenu, "close"));
        QTRY_VERIFY(!itemMenu->property("visible").toBool());

        // "Same as the verse" is no template: only its own entry is checked, and nothing is added.
        QVERIFY(m_services->setReadingReferenceTemplate(m_services->openId(), itemId(1), QString()));
        openItemMenu(1);
        QVERIFY(QMetaObject::invokeMethod(referenceMenu, "open"));
        QTRY_VERIFY(referenceMenu->property("opened").toBool());
        QTRY_VERIFY(!menuEntry(window, "itemMenu", "itemReference_" + deletedId));
        QVERIFY(!menuEntry(window, "itemMenu", "itemReference_"));
        QVERIFY(menuEntry(window, "itemMenu", "itemReferenceOwn")->property("chosen").toBool());
    }

    // Clicking the template the item already uses keeps its check (#281). A checkable item would
    // toggle its check off on that click. The template doesn't change, so nothing would turn the
    // check back on.
    void pickingTheCurrentTemplateAgainKeepsItsCheck()
    {
        const QStringList songs = makeSongs({"Grace Alpha"});
        openImportedService({});
        QVERIFY(m_services->addSong(songs[0]));
        m_services->select(0);

        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QObject *itemMenu = window->findChild<QObject *>("itemMenu");
        QObject *templateMenu = menuEntry(window, "itemMenu", "itemTemplateMenu");
        auto *templateOwn = qobject_cast<QQuickItem *>(menuEntry(window, "itemMenu", "itemTemplateOwn"));
        QVERIFY(itemMenu && templateMenu && templateOwn);
        auto checkShown = [templateOwn] {
            auto *check = templateOwn->property("indicator").value<QQuickItem *>();
            return check && check->property("visible").toBool();
        };

        auto openTemplateMenu = [&] {
            QVERIFY(QMetaObject::invokeMethod(itemMenu, "open"));
            QTRY_VERIFY(itemMenu->property("opened").toBool());
            QVERIFY(QMetaObject::invokeMethod(templateMenu, "open"));
            QTRY_VERIFY(templateMenu->property("opened").toBool());
            QTRY_VERIFY(templateOwn->width() > 0 && templateOwn->height() > 0);
        };
        openTemplateMenu();
        QVERIFY(checkShown());
        QTest::mouseClick(window, Qt::LeftButton, {},
                          templateOwn->mapToScene(QPointF(templateOwn->width() / 2, templateOwn->height() / 2)).toPoint());
        QTRY_VERIFY(!itemMenu->property("visible").toBool());
        QCOMPARE(item(0)["templateId"].toString(), QString());

        openTemplateMenu();
        QVERIFY(checkShown());
    }

    // An edit reloads the list another program shortened: the selection follows its item by id.
    void theSelectionFollowsItsItemThroughAnotherProgramsChanges()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        for (const char *title : {"A", "B", "C", "D", "E"})
            QVERIFY(m_services->addHeader(service, title));
        m_services->select(3);
        ServiceStore other(*m_songs->library());
        Service changed = *other.load(QUuid::fromString(m_services->openId()));
        changed.items.remove(0, 2);   // D moves to 1
        QVERIFY(other.save(changed).ok);

        QVERIFY(m_services->setServiceBackground(service, ""));
        QCOMPARE(m_services->selectedIndex(), 1);
        QCOMPARE(m_services->selectedTitle(), QStringLiteral("D"));

        changed = *other.load(QUuid::fromString(m_services->openId()));
        changed.items.remove(1, 2);   // D and E go: the old index is past the end
        QVERIFY(other.save(changed).ok);
        QVERIFY(m_services->setServiceBackground(service, ""));
        QCOMPARE(m_services->selectedIndex(), -1);
        QCOMPARE(m_services->selectedTitle(), QString());
        QCOMPARE(m_services->selectedSongId(), QString());
    }

    // #99: a media tile dragged from the media pane goes into the service where it's dropped.
    void aMediaTileIsDraggedIntoTheService()
    {
        const QString asset = importImage("Countdown");
        QQuickWindow *window = serviceOperatorWindow();
        QQuickItem *onto = item(window, "serviceItem1");
        dragMediaTile(window, onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint());
        QTRY_COMPARE(titles(m_services->items()), (QStringList{"Song 1", "Song 2", "Countdown", "Offering", "Song 3", "Song 4"}));
        QCOMPARE(m_services->items()[2].toMap()["kind"].toString(), QStringLiteral("media"));
        QVERIFY(m_services->goLive(2));
        QCOMPARE(m_live->backgroundId(), asset);
    }

    void mediaDroppedOnAnEmptyServiceOrBelowTheLastRowIsAdded()
    {
        importImage("Countdown");
        QVERIFY(m_services->createService("Sunday"));
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *list = item(window, "serviceItems");
        dragMediaTile(window, list->mapToScene(QPointF(list->width() / 2, list->height() / 2)).toPoint());
        QTRY_COMPARE(titles(m_services->items()), QStringList{"Countdown"});
        dragMediaTile(window, list->mapToScene(QPointF(list->width() / 2, list->height() - 10)).toPoint());
        QTRY_COMPARE(titles(m_services->items()), (QStringList{"Countdown", "Countdown"}));
    }

    void mediaDroppedOnAScrolledServiceLandsUnderThePointer()
    {
        importImage("Countdown");
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        for (int i = 0; i < 60; ++i)
            QVERIFY(m_services->addHeader(service, QStringLiteral("Header %1").arg(i)));
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *list = item(window, "serviceItems");
        const qreal tenRows = 10 * item(window, "serviceItem0")->height();
        QVERIFY(list->property("contentHeight").toReal() > list->height() + tenRows);
        list->setProperty("contentY", tenRows);
        // A few rows under the top of the scrolled list, so it's in view however tall the list is.
        QQuickItem *onto = waitForPlacedNamed(list, "serviceItem13");
        QVERIFY(onto);
        dragMediaTile(window, onto->mapToScene(QPointF(onto->width() / 2, onto->height() - 4)).toPoint());
        QTRY_COMPARE(m_services->items().size(), 61);
        QCOMPARE(m_services->items()[14].toMap()["title"].toString(), QStringLiteral("Countdown"));
    }

    // PR #127 review: adding to a service from the GUI thread never waits on another
    // program's lock. It says so, and the operator adds again.
    void addingToAServiceWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->addMedia(service, asset, "Countdown", 0));
            QVERIFY(!m_services->addHeader(service, "Offering"));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(titles(m_services->items()), QStringList{"Welcome"});
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->addMedia(service, asset, "Countdown", 0));
        QCOMPARE(titles(m_services->items()), (QStringList{"Countdown", "Welcome"}));
        QCOMPARE(m_services->selectedIndex(), 0);
    }

    // PR #129 review: taking an item out saves what the library holds now, not the copy
    // from when the service opened.
    void removingAnItemKeepsWhatAnotherProgramChanged()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        QVERIFY(m_services->addHeader(service, "Offering"));
        ServiceStore other(*m_songs->library());
        Service changed = *other.load(QUuid::fromString(m_services->openId()));
        ServiceItem theirs = changed.items[0];
        theirs.id = QUuid::createUuid();
        theirs.title = QStringLiteral("Theirs");
        changed.items << theirs;
        QVERIFY(other.save(changed).ok);

        QVERIFY(m_services->removeItem(service, itemId(0)));
        QCOMPARE(titles(m_services->items()), (QStringList{"Offering", "Theirs"}));
        const Service stored = *other.load(QUuid::fromString(m_services->openId()));
        QCOMPARE(stored.items.size(), 2);
        QCOMPARE(stored.items[1].title, QStringLiteral("Theirs"));
    }

    void removingAnItemWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        QVERIFY(m_services->addHeader(service, "Offering"));
        const QString welcomeId = itemId(0);
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->removeItem(service, welcomeId));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(titles(m_services->items()), (QStringList{"Welcome", "Offering"}));
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->removeItem(service, welcomeId));
        QCOMPARE(titles(m_services->items()), QStringList{"Offering"});
    }

    // #131: leaving an item blank edits the service as stored, without waiting.
    void leavingAnItemBlankKeepsWhatAnotherProgramChanged()
    {
        const QString service = openImportedService({"Not In The Library", "Another"});
        const QString firstPlaceholder = itemId(0);
        const QString secondPlaceholder = itemId(1);
        ServiceStore other(*m_songs->library());
        Service changed = *other.load(QUuid::fromString(m_services->openId()));
        ServiceItem first;
        first.id = QUuid::createUuid();
        first.kind = ServiceItem::Kind::Header;
        first.title = QStringLiteral("Prepended");
        ServiceItem last;
        last.id = QUuid::createUuid();
        last.kind = ServiceItem::Kind::Header;
        last.title = QStringLiteral("Appended");
        changed.items.prepend(first);
        changed.items.append(last);
        QVERIFY(other.save(changed).ok);

        QVERIFY(m_services->leaveBlank(service, secondPlaceholder));   // "Another", now at 2 in the library
        QCOMPARE(titles(m_services->items()), (QStringList{"Prepended", "Not In The Library", "Another", "Appended"}));
        QCOMPARE(item(2)["kind"].toString(), QStringLiteral("text"));
        QVERIFY(item(2)["hasSlides"].toBool());
        QVERIFY(!item(2)["songPlaceholder"].toBool());
        QCOMPARE(item(1)["kind"].toString(), QStringLiteral("placeholder"));
        QCOMPARE(m_services->selectedIndex(), 2);
        QCOMPARE(m_services->selectedTitle(), QStringLiteral("Another"));
        const Service stored = *other.load(QUuid::fromString(m_services->openId()));
        QCOMPARE(stored.items.size(), 4);
        QCOMPARE(stored.items[0].title, QStringLiteral("Prepended"));
        QCOMPARE(stored.items[2].kind, ServiceItem::Kind::Text);
        QVERIFY(stored.items[2].body.isEmpty());
        QCOMPARE(stored.items[3].title, QStringLiteral("Appended"));

        // Another program takes out the item before we try to blank it: nothing is written and
        // the operator is told why.
        changed = stored;
        changed.items.removeAt(1);
        QVERIFY(other.save(changed).ok);
        QSignalSpy reported(m_services, &ServiceList::reportChanged);
        QVERIFY(!m_services->leaveBlank(service, firstPlaceholder));
        QCOMPARE(other.load(QUuid::fromString(m_services->openId()))->items.size(), 3);
        QCOMPARE(reported.count(), 1);
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
    }

    void leavingAnItemBlankWhileTheLibraryIsBusyFailsAtOnce()
    {
        const QString service = openImportedService({"Not In The Library", "Another"});
        const QString secondPlaceholder = itemId(1);
        m_services->select(0);
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->leaveBlank(service, secondPlaceholder));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(item(1)["kind"].toString(), QStringLiteral("placeholder"));
            QCOMPARE(m_services->selectedIndex(), 0);
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->leaveBlank(service, secondPlaceholder));
        QCOMPARE(item(1)["kind"].toString(), QStringLiteral("text"));
        QCOMPARE(m_services->selectedIndex(), 1);
    }

    // #130 round 3: leaveBlank checks the stored item's kind inside the transaction. If
    // another program turned the placeholder into populated text (or a song) while the
    // resolve menu was open, leaving it blank refuses with a report and the content survives.
    void leavingAnItemBlankRefusesWhenStoredItemIsNoLongerAPlaceholder()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        const QString service = openImportedService({"Not In The Library"});
        const QString placeholderId = itemId(0);
        QVERIFY(m_services->addHeader(service, "Welcome"));
        const QString headerId = itemId(1);
        const QString asset = importImage("Sunrise");
        QVERIFY(m_services->addMedia(service, asset, "Sunrise", -1));
        const QString mediaId = itemId(2);

        ServiceStore other(*m_songs->library());
        const QUuid serviceUuid = QUuid::fromString(service);
        const QUuid placeholderUuid = QUuid::fromString(placeholderId);

        // 1. Another program turns the placeholder into populated text, as can happen while Resolve is open.
        {
            Service onDisk = *other.load(serviceUuid);
            onDisk.items[0].kind = ServiceItem::Kind::Text;
            onDisk.items[0].body = QStringLiteral("Sermon notes written elsewhere");
            QVERIFY(other.save(onDisk).ok);
        }
        {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->leaveBlank(service, placeholderId));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("Nothing was changed"), qPrintable(m_services->report()));
        }
        {
            const Service stored = *other.load(serviceUuid);
            QCOMPARE(stored.items[0].id, placeholderUuid);
            QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Text);
            QCOMPARE(stored.items[0].body, QStringLiteral("Sermon notes written elsewhere"));
        }

        // 2. Another program turns the placeholder into a linked song on disk.
        const QUuid songUuid = QUuid::fromString(songs[0]);
        const QUuid arrUuid = QUuid::createUuid();
        {
            Service onDisk = *other.load(serviceUuid);
            onDisk.items[0].kind = ServiceItem::Kind::Song;
            onDisk.items[0].ref = songUuid;
            onDisk.items[0].arrangement = arrUuid;
            onDisk.items[0].body.clear();
            QVERIFY(other.save(onDisk).ok);
        }
        {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->leaveBlank(service, placeholderId));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("Nothing was changed"), qPrintable(m_services->report()));
        }
        {
            const Service stored = *other.load(serviceUuid);
            QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Song);
            QCOMPARE(stored.items[0].ref, songUuid);
            QCOMPARE(stored.items[0].arrangement, arrUuid);
        }

        // 3. Direct calls on Header and Media items also refuse with a report.
        for (const QString &id : {headerId, mediaId}) {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->leaveBlank(service, id));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("Nothing was changed"), qPrintable(m_services->report()));
        }
        {
            const Service stored = *other.load(serviceUuid);
            QCOMPARE(stored.items[1].kind, ServiceItem::Kind::Header);
            QCOMPARE(stored.items[2].kind, ServiceItem::Kind::Media);
            QCOMPARE(stored.items[2].ref, QUuid::fromString(asset));
        }
    }

    // #130 round 4. Resolve's suggestions, "Use library song", and "New song from pasted lyrics…" call
    // linkSong or linkPastedSong, which only resolve an unresolved placeholder. If another program links the item to
    // a song (with an arrangement and the Planning Center id) while Resolve or the paste
    // dialog stays open, confirming refuses with a report, the other program's link,
    // arrangement and Planning Center id survive, and for the paste case the newly saved
    // song is kept in the library and reported as kept.
    void linkingRefusesWhenAnotherProgramAlreadyLinkedThePlaceholder()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        const QUuid wrongId = QUuid::fromString(m_songs->selectedId());
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        const QUuid rightId = QUuid::fromString(m_songs->selectedId());
        // Give the right song an arrangement so we verify the arrangement survives untouched.
        QUuid rightArrId;
        {
            SongStore songs(*m_songs->library());
            Song right = *songs.load(rightId);
            Arrangement arr;
            arr.id = QUuid::createUuid();
            arr.name = QStringLiteral("Sunday");
            for (const Group &g : right.groups)
                arr.sequence << g.id;
            right.arrangements << arr;
            QVERIFY(songs.save(right).ok);
            rightArrId = arr.id;
        }
        QVERIFY(m_songs->createFromPaste("Selected Library Song", kLyrics));
        const QUuid libraryId = QUuid::fromString(m_songs->selectedId());

        const QString service = openImportedService({"Amazing Grace"});
        const QUuid serviceUuid = QUuid::fromString(service);
        const QString placeholderId = itemId(0);
        const QUuid placeholderUuid = QUuid::fromString(placeholderId);
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("placeholder"));
        const QVariantList suggestions = item(0)["suggestions"].toList();
        QCOMPARE(suggestions.size(), 2);
        QVERIFY(std::any_of(suggestions.cbegin(), suggestions.cend(), [&](const QVariant &s) {
            return s.toMap()["id"].toString() == wrongId.toString(QUuid::WithoutBraces);
        }));

        // Another program links the placeholder to the right song with its arrangement and PCO id.
        ServiceStore otherServices(*m_songs->library());
        SongStore otherSongs(*m_songs->library());
        auto externallyLink = [&](const QUuid &svcId, int index, const QString &pcoId) {
            Song right = *otherSongs.load(rightId);
            right.pcoSongId = pcoId;
            QVERIFY(otherSongs.updatePcoLink(right).ok);
            Service onDisk = *otherServices.load(svcId);
            onDisk.items[index].kind = ServiceItem::Kind::Song;
            onDisk.items[index].ref = rightId;
            onDisk.items[index].arrangement = rightArrId;
            onDisk.items[index].title = right.title;
            QVERIFY(otherServices.save(onDisk).ok);
        };
        externallyLink(serviceUuid, 0, QStringLiteral("p1"));

        // 1. Choosing the wrong suggestion refuses, and the other program's link, arrangement, and PCO id survive.
        {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->linkSong(service, placeholderId, wrongId.toString(QUuid::WithoutBraces)));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("Nothing was changed"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("already linked"), qPrintable(m_services->report()));
        }
        {
            const Service stored = *otherServices.load(serviceUuid);
            QCOMPARE(stored.items[0].id, placeholderUuid);
            QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Song);
            QCOMPARE(stored.items[0].ref, rightId);
            QCOMPARE(stored.items[0].arrangement, rightArrId);
            QCOMPARE(otherSongs.load(rightId)->pcoSongId, QStringLiteral("p1"));
            QVERIFY(otherSongs.load(wrongId)->pcoSongId.isEmpty());
        }

        // 2. "Use library song" (linkSong with the library's selected song) also refuses, and the other
        // program's link survives.
        {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->linkSong(service, placeholderId, libraryId.toString(QUuid::WithoutBraces)));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("Nothing was changed"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("already linked"), qPrintable(m_services->report()));
        }
        {
            const Service stored = *otherServices.load(serviceUuid);
            QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Song);
            QCOMPARE(stored.items[0].ref, rightId);
            QCOMPARE(stored.items[0].arrangement, rightArrId);
            QCOMPARE(otherSongs.load(rightId)->pcoSongId, QStringLiteral("p1"));
            QVERIFY(otherSongs.load(libraryId)->pcoSongId.isEmpty());
        }

        // 3. Another program links a fresh placeholder while the paste dialog is open. The dialog saves the
        // pasted song first. Linking the pasted song then refuses to overwrite the service, keeps the
        // pasted song in the library, and reports that it kept the song.
        const QString pasteService = openImportedService({"Unmatched Song"});
        const QUuid pasteServiceUuid = QUuid::fromString(pasteService);
        const QString pastePlaceholderId = itemId(0);
        const QUuid pastePlaceholderUuid = QUuid::fromString(pastePlaceholderId);
        externallyLink(pasteServiceUuid, 0, QStringLiteral("p1"));
        QVERIFY(m_songs->createFromPaste("Pasted Hymn", "Verse 1\nPasted lyrics that must not be lost\n"));

        {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->linkPastedSong(pasteService, pastePlaceholderId, m_songs->selectedId()));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("Nothing was changed"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("already linked"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("Pasted Hymn"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("kept in the song library"), qPrintable(m_services->report()));
        }
        {
            const Service stored = *otherServices.load(pasteServiceUuid);
            QCOMPARE(stored.items[0].id, pastePlaceholderUuid);
            QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Song);
            QCOMPARE(stored.items[0].ref, rightId);
            QCOMPARE(stored.items[0].arrangement, rightArrId);
            QCOMPARE(otherSongs.load(rightId)->pcoSongId, QStringLiteral("p1"));
            const QUuid pastedId = QUuid::fromString(m_songs->selectedId());
            QVERIFY(!pastedId.isNull() && pastedId != rightId);
            const std::optional<Song> pasted = otherSongs.load(pastedId);
            QVERIFY(pasted.has_value());
            QCOMPARE(pasted->title, QStringLiteral("Pasted Hymn"));
            QVERIFY(pasted->pcoSongId.isEmpty());
            QVERIFY(!pasted->groups.isEmpty());
            QCOMPARE(pasted->groups[0].slides.value(0), QStringLiteral("Pasted lyrics that must not be lost"));
        }

        // 4. Linking a pasted song after a different service opens also refuses without
        // touching either service and reports that the newly saved song was kept in the library.
        const QString thirdService = openImportedService({"Another Unmatched"});
        const QString thirdPlaceholderId = itemId(0);
        QVERIFY(m_services->createService("Different Service"));
        QVERIFY(m_songs->createFromPaste("Kept Across Switch", "Verse 1\nStill saved in the library\n"));

        {
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QVERIFY(!m_services->linkPastedSong(thirdService, thirdPlaceholderId, m_songs->selectedId()));
            QCOMPARE(reported.count(), 1);
            QVERIFY2(m_services->report().contains("different service"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("Kept Across Switch"), qPrintable(m_services->report()));
            QVERIFY2(m_services->report().contains("kept in the song library"), qPrintable(m_services->report()));
        }
        QCOMPARE(otherServices.load(QUuid::fromString(thirdService))->items[0].kind, ServiceItem::Kind::Placeholder);
        const std::optional<Song> kept = otherSongs.load(QUuid::fromString(m_songs->selectedId()));
        QVERIFY(kept.has_value());
        QCOMPARE(kept->title, QStringLiteral("Kept Across Switch"));
    }

    // Resolve's "Use library song" calls linkSong with the song selected in the library.
    void resolveUseLibrarySongLinksTheSelectedSong()
    {
        QVERIFY(m_songs->createFromPaste("Grace Alone", kLyrics));
        openImportedService({"Not In The Library"});
        QQuickWindow *window = loadOperatorWindow();
        QObject *resolveMenu = window->findChild<QObject *>("resolveMenu");
        QObject *useLibrary = menuEntry(window, "resolveMenu", "resolveUseLibrarySong");
        QVERIFY(resolveMenu && useLibrary);
        m_services->select(0);
        QVERIFY(QMetaObject::invokeMethod(resolveMenu, "open"));
        QTRY_VERIFY(resolveMenu->property("visible").toBool());
        QVERIFY(useLibrary->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(useLibrary, "triggered"));
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
        QCOMPARE(item(0)["title"].toString(), QStringLiteral("Grace Alone"));
    }

    // #131: moving an item reorders the service as stored, without waiting.
    void movingAnItemKeepsWhatAnotherProgramChanged()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        for (const char *title : {"A", "B", "C"})
            QVERIFY(m_services->addHeader(service, title));
        m_services->select(2);   // "C"
        ServiceStore other(*m_songs->library());
        Service changed = *other.load(QUuid::fromString(m_services->openId()));
        ServiceItem theirs;
        theirs.id = QUuid::createUuid();
        theirs.kind = ServiceItem::Kind::Header;
        theirs.title = QStringLiteral("Theirs");
        changed.items.prepend(theirs);
        QVERIFY(other.save(changed).ok);

        // Moving up: "C" lands before "A", keeping "Theirs", and stays selected.
        QVERIFY(m_services->moveItem(2, 0));
        QCOMPARE(titles(m_services->items()), (QStringList{"Theirs", "C", "A", "B"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QCOMPARE(m_services->selectedTitle(), QStringLiteral("C"));

        // Moving down: "C" lands after "B", keeping what another program appended, and
        // selection follows the other selected item by id.
        m_services->select(2);   // "A"
        changed = *other.load(QUuid::fromString(m_services->openId()));
        ServiceItem end;
        end.id = QUuid::createUuid();
        end.kind = ServiceItem::Kind::Header;
        end.title = QStringLiteral("End");
        changed.items.append(end);
        QVERIFY(other.save(changed).ok);

        QVERIFY(m_services->moveItem(1, 3));
        QCOMPARE(titles(m_services->items()), (QStringList{"Theirs", "A", "B", "C", "End"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QCOMPARE(m_services->selectedTitle(), QStringLiteral("A"));
        const Service stored = *other.load(QUuid::fromString(m_services->openId()));
        QCOMPARE(stored.items.size(), 5);
        QCOMPARE(stored.items[4].title, QStringLiteral("End"));

        // Destination item taken out by another program: moves without bringing it back.
        changed = stored;
        changed.items.removeAt(2);   // remove "B"
        QVERIFY(other.save(changed).ok);
        QVERIFY(m_services->moveItem(4, 2));   // "End" toward where "B" was
        QCOMPARE(titles(m_services->items()), (QStringList{"Theirs", "A", "End", "C"}));

        // Same downward: "Theirs" moves to "End"'s vacated slot between "A" and "C".
        changed = *other.load(QUuid::fromString(m_services->openId()));
        changed.items.removeAt(2);   // remove "End" -> ["Theirs", "A", "C"]
        QVERIFY(other.save(changed).ok);
        QVERIFY(m_services->moveItem(0, 2));   // "Theirs" down to where "End" was
        QCOMPARE(titles(m_services->items()), (QStringList{"A", "Theirs", "C"}));

        // Moving item taken out by another program: refuses, writes nothing, and says why.
        changed = *other.load(QUuid::fromString(m_services->openId()));
        changed.items.removeAt(1);   // remove "Theirs"
        QVERIFY(other.save(changed).ok);
        QSignalSpy reported(m_services, &ServiceList::reportChanged);
        QVERIFY(!m_services->moveItem(1, 0));
        QCOMPARE(other.load(QUuid::fromString(m_services->openId()))->items.size(), 2);
        QCOMPARE(reported.count(), 1);
        QVERIFY2(m_services->report().contains("no longer in the service"), qPrintable(m_services->report()));
    }

    void movingAnItemWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        QVERIFY(m_services->addHeader(service, "Offering"));
        m_services->select(0);
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->moveItem(0, 1));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(titles(m_services->items()), (QStringList{"Welcome", "Offering"}));
            QCOMPARE(m_services->selectedIndex(), 0);
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->moveItem(0, 1));
        QCOMPARE(titles(m_services->items()), (QStringList{"Offering", "Welcome"}));
        QCOMPARE(m_services->selectedIndex(), 1);
    }

    // #131: renaming the open service edits it as stored, without waiting.
    void renamingAServiceKeepsWhatAnotherProgramChanged()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        m_services->select(0);
        ServiceStore other(*m_songs->library());
        Service changed = *other.load(QUuid::fromString(m_services->openId()));
        ServiceItem theirs;
        theirs.id = QUuid::createUuid();
        theirs.kind = ServiceItem::Kind::Header;
        theirs.title = QStringLiteral("Theirs");
        changed.items.prepend(theirs);
        QVERIFY(other.save(changed).ok);

        QVERIFY(m_services->renameService(service, "Easter"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Easter"));
        QCOMPARE(titles(m_services->services()), QStringList{"Easter"});
        QCOMPARE(titles(m_services->items()), (QStringList{"Theirs", "Welcome"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QCOMPARE(m_services->selectedTitle(), QStringLiteral("Welcome"));
        const Service stored = *other.load(QUuid::fromString(m_services->openId()));
        QCOMPARE(stored.title, QStringLiteral("Easter"));
        QCOMPARE(stored.items.size(), 2);
        QCOMPARE(stored.items[0].title, QStringLiteral("Theirs"));
    }

    void renamingAServiceWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->renameService(service, "Easter"));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(m_services->openTitle(), QStringLiteral("Sunday"));
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->renameService(service, "Easter"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Easter"));
    }

    // #133: creating a service from the GUI thread never waits on another program's lock.
    void creatingAServiceWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString firstId = m_services->openId();
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QSignalSpy changed(m_services, &ServiceList::servicesChanged);
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->createService("Easter"));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(changed.count(), 0);
            QCOMPARE(m_services->services().size(), 1);
            QCOMPARE(m_services->openId(), firstId);
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->createService("Easter"));
        QCOMPARE(m_services->services().size(), 2);
        QCOMPARE(m_services->openTitle(), QStringLiteral("Easter"));
    }

    // #133: removing a service from the GUI thread never waits on another program's lock.
    void removingAServiceWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QSignalSpy changed(m_services, &ServiceList::servicesChanged);
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->removeService(service));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QCOMPARE(changed.count(), 0);
            QCOMPARE(m_services->openId(), service);
            QCOMPARE(m_services->services().size(), 1);
            QCOMPARE(titles(m_services->items()), QStringList{"Welcome"});
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->removeService(service));
        QVERIFY(m_services->openId().isEmpty());
        QVERIFY(m_services->services().isEmpty());
    }

    // #133 review: a reader holding a shared lock must also fail removeService at once and
    // report busy through busyReport (not wait for busy_timeout and surface raw driver text).
    void removingAServiceWhileAReaderHoldsASharedLockFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        {
            QSqlQuery mode(m_songs->library()->database());
            QVERIFY(mode.exec("PRAGMA journal_mode = DELETE") && mode.next());
            QCOMPARE(mode.value(0).toString().toLower(), QStringLiteral("delete"));
            mode.finish();

            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdReadLock());

            QSignalSpy changed(m_services, &ServiceList::servicesChanged);
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->removeService(service));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(m_services->report(),
                     QStringLiteral("The service wasn't deleted: the library is in use by another program. Try again."));
            QCOMPARE(changed.count(), 0);
            QCOMPARE(m_services->openId(), service);
            QCOMPARE(m_services->services().size(), 1);
            QCOMPARE(titles(m_services->items()), QStringList{"Welcome"});

            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->removeService(service));
        QVERIFY(m_services->openId().isEmpty());
        QVERIFY(m_services->services().isEmpty());
    }

    // Thermo: a drop below the last row appends, even after another program appended.
    void mediaAddedAtTheEndGoesBelowWhatAnotherProgramAdded()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        ServiceStore other(*m_songs->library());
        Service changed = *other.load(QUuid::fromString(m_services->openId()));
        ServiceItem theirs = changed.items[0];
        theirs.id = QUuid::createUuid();
        theirs.title = QStringLiteral("Theirs");
        changed.items << theirs;
        QVERIFY(other.save(changed).ok);

        QVERIFY(m_services->addMedia(service, QUuid::createUuid().toString(QUuid::WithoutBraces), "Countdown", 1));
        QCOMPARE(titles(m_services->items()), (QStringList{"Welcome", "Theirs", "Countdown"}));
        QCOMPARE(m_services->selectedIndex(), 2);
    }

    void tileClicksOnAServiceItemAreCommands()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, item(window, "serviceItem1"));
        click(window, serviceTile(window, 1, 2));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 2);
        QTRY_VERIFY(serviceTile(window, 1, 2)->property("isCurrent").toBool());
        click(window, serviceTile(window, 1, 0));   // the live item: goto_slide
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->itemIndex(), 1);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->itemIndex(), 0);
    }

    void itemsReorderByKeysAndByDrag()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, item(window, "serviceItem0"));
        QTest::keyClick(window, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(titles(m_services->items()), (QStringList{"Song 2", "Song 1", "Offering", "Song 3", "Song 4"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
        QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);   // already first
        QCOMPARE(titles(m_services->items()), (QStringList{"Song 1", "Song 2", "Offering", "Song 3", "Song 4"}));
        QCOMPARE(m_live->itemIndex(), -1);   // nothing went live

        // Drag Song 4 up onto Song 2's row.
        QQuickItem *from = item(window, "serviceItem4");
        QQuickItem *onto = item(window, "serviceItem1");
        const QPoint start = from->mapToScene(QPointF(from->width() / 2, from->height() / 2)).toPoint();
        const QPoint end = onto->mapToScene(QPointF(onto->width() / 2, onto->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(window, start + (end - start) * step / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QCOMPARE(titles(m_services->items()), (QStringList{"Song 1", "Song 4", "Song 2", "Offering", "Song 3"}));
    }

    void importsServiceExportsAndOpensThem()
    {
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(FIXTURES_DIR "/songs")));
        QVERIFY(waitForImport());
        const QVariantList songs = m_songs->songs();
        Service s;
        s.id = QUuid::createUuid();
        s.title = "Imported";
        s.items = {ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Song, "Amazing Grace",
                               QUuid::fromString(songs[0].toMap().value("id").toString()), {}, {}, {}, {}, {}, {}, {}},
                   ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Song, "Gone", QUuid::createUuid(), {}, {}, {}, {}, {}, {}, {}}};
        QDir folder(m_dir.filePath("exports"));
        QVERIFY(folder.mkpath("."));
        QFile f(folder.filePath("Imported.visualis-service.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(serviceToJson(s));
        f.close();
        QFile bad(folder.filePath("Broken.visualis-service.json"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{");
        bad.close();

        m_services->importServices(QUrl::fromLocalFile(folder.path()));
        QVERIFY(m_services->report().startsWith("Imported 1 services."));
        QVERIFY(m_services->report().contains("Broken"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Imported"));
        const QVariantList items = m_services->items();
        QCOMPARE(items[0].toMap().value("kind").toString(), QStringLiteral("song"));
        QCOMPARE(items[1].toMap().value("kind").toString(), QStringLiteral("placeholder"));   // not in this library
        m_services->importServices(QUrl::fromLocalFile(folder.path()));
        QVERIFY(m_services->report().contains("already in the library"));
        QCOMPARE(m_services->services().size(), 1);
    }

    // #133: importing services from the GUI thread never waits on another program's lock,
    // changes nothing for unsaved files, and names every file that couldn't be saved.
    void importingServicesWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Existing"));
        const QString existingId = m_services->openId();
        const Service existing = *ServiceStore(*m_songs->library()).load(QUuid::fromString(existingId));

        QDir folder(m_dir.filePath(QStringLiteral("exports-busy-%1").arg(++m_folders)));
        QVERIFY(folder.mkpath("."));
        const auto writeService = [&](const QString &name, const Service &s) {
            QFile f(folder.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(serviceToJson(s));
            f.close();
        };
        writeService("01-already.visualis-service.json", existing);

        Service first;
        first.id = QUuid::createUuid();
        first.title = "First";
        first.items = {ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Header, "Welcome", {}, {}, {}, {}, {}, {}, {}, {}},
                       ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Text, "Prayer", {}, {}, {}, "Amen", {}, {}, {}, {}}};
        writeService("02-first.visualis-service.json", first);

        Service second;
        second.id = QUuid::createUuid();
        second.title = "Second";
        second.items = {ServiceItem{QUuid::createUuid(), ServiceItem::Kind::Header, "Closing", {}, {}, {}, {}, {}, {}, {}, {}}};
        writeService("03-second.visualis-service.json", second);

        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QSignalSpy changed(m_services, &ServiceList::servicesChanged);
            QElapsedTimer t;
            t.start();
            m_services->importServices(QUrl::fromLocalFile(folder.path()));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            const QString report = m_services->report();
            QVERIFY2(report.startsWith("Imported 0 services."), qPrintable(report));
            QVERIFY2(report.contains("01-already.visualis-service.json") && report.contains("already in the library"),
                     qPrintable(report));
            QVERIFY2(report.contains("02-first.visualis-service.json"), qPrintable(report));
            QVERIFY2(report.contains("03-second.visualis-service.json"), qPrintable(report));
            QCOMPARE(report.count("in use by another program. Try again."), 2);
            QCOMPARE(changed.count(), 0);
            QCOMPARE(m_services->services().size(), 1);
            QCOMPARE(m_services->openId(), existingId);
            ServiceStore store(*m_songs->library());
            QVERIFY(!store.load(first.id).has_value());
            QVERIFY(!store.load(second.id).has_value());
            QSqlQuery itemsCount(m_songs->library()->database());
            QVERIFY(itemsCount.exec("SELECT COUNT(*) FROM service_item") && itemsCount.next());
            QCOMPARE(itemsCount.value(0).toInt(), 0);
            QVERIFY(other.releaseLock());
        }

        m_services->importServices(QUrl::fromLocalFile(folder.path()));
        QVERIFY2(m_services->report().startsWith("Imported 2 services."), qPrintable(m_services->report()));
        QCOMPARE(m_services->services().size(), 3);
        QCOMPARE(m_services->openTitle(), QStringLiteral("Second"));
        ServiceStore store(*m_songs->library());
        const std::optional<Service> savedFirst = store.load(first.id);
        QVERIFY(savedFirst.has_value());
        QCOMPARE(savedFirst->items.size(), 2);
        const std::optional<Service> savedSecond = store.load(second.id);
        QVERIFY(savedSecond.has_value());
        QCOMPARE(savedSecond->items.size(), 1);
    }

    // #133 review: a non-busy ServiceStore::save error already starts with "Couldn't save",
    // so importServices reports the file name plus saved.error once.
    void importingServicesDoesNotDuplicateSavePrefixOnStoreFailure()
    {
        QDir folder(m_dir.filePath(QStringLiteral("exports-fail-%1").arg(++m_folders)));
        QVERIFY(folder.mkpath("."));
        Service s;
        s.id = QUuid::createUuid();
        s.title = "Sunday";
        QFile f(folder.filePath("sunday.visualis-service.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(serviceToJson(s));
        f.close();

        QSqlQuery trigger(m_songs->library()->database());
        QVERIFY(trigger.exec("CREATE TEMP TRIGGER refuse_service_import BEFORE INSERT ON service "
                             "BEGIN SELECT RAISE(ABORT, 'disk refused'); END"));
        m_services->importServices(QUrl::fromLocalFile(folder.path()));
        const QString report = m_services->report();
        QVERIFY2(report.startsWith(QStringLiteral("Imported 0 services.\nsunday.visualis-service.json: "
                                                  "Couldn't save \"Sunday\": ")),
                 qPrintable(report));
        QVERIFY2(report.contains(QStringLiteral("disk refused")), qPrintable(report));
        QCOMPARE(report.count(QStringLiteral("Couldn't save")), 1);
        QVERIFY(m_services->services().isEmpty());
        QVERIFY(trigger.exec("DROP TRIGGER temp.refuse_service_import"));
    }

    // #133 review: when the import opens the last service and can't save the resume setting, the
    // report keeps the import summary (count and refused files) and adds the warning after it.
    void importingServicesKeepsTheSummaryWhenTheResumeSettingFails()
    {
        QDir folder(m_dir.filePath(QStringLiteral("exports-setting-%1").arg(++m_folders)));
        QVERIFY(folder.mkpath("."));
        const auto writeService = [&](const QString &name, const QString &title) {
            Service s;
            s.id = QUuid::createUuid();
            s.title = title;
            QFile f(folder.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(serviceToJson(s));
        };
        writeService("01-first.visualis-service.json", "First");
        writeService("02-second.visualis-service.json", "Second");
        writeService("03-third.visualis-service.json", "Third");

        // The first file saves; the others are refused; so is the resume setting.
        QSqlQuery trigger(m_songs->library()->database());
        QVERIFY(trigger.exec("CREATE TEMP TRIGGER refuse_later_services BEFORE INSERT ON service "
                             "WHEN NEW.title <> 'First' BEGIN SELECT RAISE(ABORT, 'disk refused'); END"));
        QVERIFY(trigger.exec("CREATE TEMP TRIGGER refuse_setting BEFORE INSERT ON setting "
                             "BEGIN SELECT RAISE(ABORT, 'setting refused'); END"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.lastService"));
        QSignalSpy reported(m_services, &ServiceList::reportChanged);
        m_services->importServices(QUrl::fromLocalFile(folder.path()));
        const QString report = m_services->report();
        QVERIFY2(report.startsWith(QStringLiteral("Imported 1 services.")), qPrintable(report));
        QVERIFY2(report.contains("02-second.visualis-service.json"), qPrintable(report));
        QVERIFY2(report.contains("03-third.visualis-service.json"), qPrintable(report));
        QVERIFY2(report.contains("Opened \"First\", but it won't reopen next time"), qPrintable(report));
        QVERIFY2(report.indexOf("03-third") < report.indexOf("won't reopen"), qPrintable(report));
        QCOMPARE(m_services->openTitle(), QStringLiteral("First"));
        QCOMPARE(reported.count(), 1);
        QVERIFY(trigger.exec("DROP TRIGGER temp.refuse_later_services"));
        QVERIFY(trigger.exec("DROP TRIGGER temp.refuse_setting"));
    }

    // #133: opening a service writes the last-open setting without waiting on a lock, leaves the
    // service open when that write fails, logs a warning, and tells the operator via the report.
    void openingAServiceWhileTheLibraryIsBusyDoesNotWait()
    {
        QVERIFY(m_services->createService("First"));
        const QString firstId = m_services->openId();
        QVERIFY(m_services->createService("Second"));
        const QString secondId = m_services->openId();
        QCOMPARE(m_services->openTitle(), QStringLiteral("Second"));
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.lastService"));
            QSignalSpy reported(m_services, &ServiceList::reportChanged);
            QElapsedTimer t;
            t.start();
            QVERIFY(m_services->openService(firstId));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(m_services->openId(), firstId);
            QCOMPARE(reported.count(), 1);
            QCOMPARE(m_services->report(),
                     QStringLiteral("Opened \"First\", but it won't reopen next time: "
                                    "the library is in use by another program."));
            QCOMPARE(m_songs->library()->setting("operator.lastService"), secondId);
            QVERIFY(other.releaseLock());
        }

        // A non-busy write error also keeps the service open and reports the store error instead
        // of claiming the library is busy.
        QSqlQuery trigger(m_songs->library()->database());
        QVERIFY(trigger.exec("CREATE TEMP TRIGGER refuse_setting BEFORE INSERT ON setting "
                             "BEGIN SELECT RAISE(ABORT, 'disk refused'); END"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting operator\\.lastService"));
        QVERIFY(m_services->openService(firstId));
        QCOMPARE(m_services->openId(), firstId);
        const QString report = m_services->report();
        QVERIFY2(report.startsWith(QStringLiteral("Opened \"First\", but it won't reopen next time: ")),
                 qPrintable(report));
        QVERIFY2(report.contains(QStringLiteral("disk refused")), qPrintable(report));
        QVERIFY2(!report.contains(QStringLiteral("in use by another program")), qPrintable(report));
        QVERIFY(trigger.exec("DROP TRIGGER temp.refuse_setting"));

        // Once writable again, opening updates the resume setting without setting an error report.
        QVERIFY(m_services->openService(firstId));
        QCOMPARE(m_songs->library()->setting("operator.lastService"), firstId);
    }

    // #69: imports run on a worker; the operator window keeps going.
    void aBigImportKeepsTheEventLoopRunningAndMatchesTheSynchronousOne()
    {
        const QString folder = writeSongFiles(1000);
        int ticks = 0;
        qint64 longestGap = 0;
        QElapsedTimer sinceTick;
        QTimer timer;
        timer.setInterval(10);
        connect(&timer, &QTimer::timeout, this, [&] {
            longestGap = qMax(longestGap, sinceTick.restart());
            ++ticks;
        });
        QElapsedTimer took;
        took.start();
        sinceTick.start();
        timer.start();
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));
        QVERIFY(m_songs->importing());
        QVERIFY(waitForImport());
        timer.stop();
        longestGap = qMax(longestGap, sinceTick.elapsed());
        qInfo() << "import took" << took.elapsed() << "ms;" << ticks << "ticks, longest gap" << longestGap << "ms";
        QVERIFY(!m_songs->importing());
        // On this thread the whole import would be one gap. A 10 ms timer late by more than a
        // few frames means the window and outputs would stutter.
        QVERIFY2(longestGap < kMaxStallMs, qPrintable(QString("the event loop stalled for %1 ms of a %2 ms import")
                                                           .arg(longestGap).arg(took.elapsed())));
        QVERIFY(ticks >= 5);

        // The same songs and report as importing on this thread.
        QTemporaryDir other;
        auto library = Library::open(other.path()).library;
        SongStore store(*library);
        const SongImportReport sync = importSongs(folder, store);
        QCOMPARE(m_songs->songs().size(), 1000);
        QStringList syncTitles;
        for (const SongSummary &s : store.list())
            syncTitles << s.title;
        QCOMPARE(titles(m_songs->songs()), syncTitles);
        QCOMPARE(m_songs->report(),
                 SongLibrary::importReport({{}, sync.imported, sync.skipped, sync.failed, sync.warnings}));
    }

    // #77: the operator's saves never wait on another connection's lock during an import,
    // because no other connection writes.
    void guiSavesKeepLandingDuringALongImport()
    {
        const QString folder = writeSongFiles(2000);
        qint64 longestGap = 0;
        QElapsedTimer sinceTick;
        QTimer timer;
        timer.setInterval(10);
        connect(&timer, &QTimer::timeout, this, [&] { longestGap = qMax(longestGap, sinceTick.restart()); });
        sinceTick.start();
        timer.start();
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));

        qint64 slowestSave = 0;
        int pasted = 0;
        bool onlyOneConnection = true;
        // Each saved batch signals progress; record how many batches were in at each paste.
        int batches = 0;
        connect(m_songs, &SongLibrary::importProgressChanged, this, [&] { ++batches; });
        QSet<int> batchesAtEachPaste;
        const QByteArray hung = QString("the import never finished in %1 s").arg(kImportHangMs / 1000).toUtf8();
        const QDeadlineTimer deadline(kImportHangMs);
        // When one file takes longer than the save budget, each tick saves only one file, so
        // unlimited pasting would slow the import to one file per paste. Under asan on loaded
        // E-cores, a paste took about 215 ms, and the import would have needed about ten minutes (#520).
        // On an idle Mac a Debug build makes about 60 pastes, so it doesn't reach the cap.
        constexpr int kMaxPastes = 100;
        while (m_songs->importing()) {
            QVERIFY2(!deadline.hasExpired(), hung.constData());
            onlyOneConnection = onlyOneConnection && QSqlDatabase::connectionNames().size() == 1;
            if (pasted < kMaxPastes) {
                batchesAtEachPaste.insert(batches);
                QElapsedTimer save;
                save.start();
                QVERIFY(m_songs->createFromPaste(QStringLiteral("Pasted %1").arg(pasted++), kLyrics));
                slowestSave = qMax(slowestSave, save.elapsed());
            }
            QTest::qWait(5);
        }
        timer.stop();
        longestGap = qMax(longestGap, sinceTick.elapsed());
        qInfo() << pasted << "saves during the import; slowest" << slowestSave << "ms; longest stall" << longestGap << "ms";
        QVERIFY2(onlyOneConnection, "the import opened a database connection of its own");
        // The operator's saves landed between the import's batches, not before or after it.
        batchesAtEachPaste.remove(0);
        QVERIFY2(batchesAtEachPaste.size() >= 3, qPrintable(QString("saves landed between only %1 of the import's batches")
                                                               .arg(batchesAtEachPaste.size())));
        QVERIFY2(slowestSave < kMaxSaveMs, qPrintable(QString("a save took %1 ms").arg(slowestSave)));
        QVERIFY2(longestGap < kMaxStallMs, qPrintable(QString("the event loop stalled for %1 ms").arg(longestGap)));
        QCOMPARE(m_songs->songs().size(), 2000 + pasted);
        QVERIFY(m_songs->report().startsWith("Imported 2000 songs."));
    }

    void oneImportAtATimeAndTheLibraryStaysWritable()
    {
        const QString folder = writeSongFiles(200);
        QSignalSpy busy(m_songs, &SongLibrary::importingChanged);
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));
        QVERIFY(!m_songs->importSongs(QUrl::fromLocalFile(folder)));
        QVERIFY(!m_songs->importProPresenter(QUrl::fromLocalFile(folder)));
        QVERIFY(m_songs->importProgress().startsWith("Importing"));
        // A save on the operator's connection waits its turn instead of failing.
        QVERIFY(m_songs->createFromPaste("Pasted Mid-Import", kLyrics));
        QVERIFY(waitForImport());
        QCOMPARE(m_songs->songs().size(), 201);
        QVERIFY(m_songs->report().startsWith("Imported 200 songs."));
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));   // free again
        QVERIFY(waitForImport());
    }

    // #77 review: when a batch's commit really fails, the import reports its songs failed,
    // keeps none of them, and leaves the library writable.
    void aBatchThatFailsToCommitIsReportedAndKeepsNothing()
    {
        const QString folder = writeSongFiles(3);
        Song breaks;
        breaks.title = "Breaks the Commit";
        breaks.groups = {Group{QUuid::createUuid(), "Breaks the commit", "", {"line"}}};
        QFile f(QDir(folder).filePath(songFileName(breaks.title)));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(songToJson(breaks));
        f.close();
        // A dangling default arrangement: the foreign key is deferred, so the save goes through
        // and the commit fails, as a full disk or I/O error would.
        QCOMPARE(QSqlDatabase::connectionNames().size(), 1);
        QSqlQuery trigger(QSqlDatabase::database(QSqlDatabase::connectionNames().first()));
        QVERIFY2(trigger.exec("CREATE TEMP TRIGGER breaks_commit AFTER INSERT ON song_group "
                              "WHEN NEW.label = 'Breaks the commit' BEGIN "
                              "UPDATE song SET default_arrangement = 'missing' WHERE id = NEW.song_id; END"),
                 qPrintable(trigger.lastError().text()));

        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));
        QVERIFY(waitForImport());
        const QString report = m_songs->report();
        QVERIFY2(report.contains(QStringLiteral("Couldn't read %1: ").arg(QFileInfo(f).fileName())), qPrintable(report));
        QVERIFY2(report.contains("FOREIGN KEY"), qPrintable(report));
        const QStringList kept = titles(m_songs->songs());
        QVERIFY(!kept.contains("Breaks the Commit"));
        // Whatever shared the failed batch is reported failed too; the rest is in and says so.
        QVERIFY2(report.startsWith(QStringLiteral("Imported %1 songs.").arg(kept.size())), qPrintable(report));
        QCOMPARE(report.count("Couldn't read "), 4 - kept.size());
        QVERIFY(m_songs->createFromPaste("After the Failure", kLyrics));
        QVERIFY(titles(m_songs->songs()).contains("After the Failure"));
    }

    // #83: a paste past a limit is refused, and the pane says why.
    void aPastePastALimitIsRefusedWithTheReason()
    {
        const QString line(songlimits::kCharactersPerSlide + 1, QChar('a'));
        QVERIFY(!m_songs->createFromPaste("Too Long", QStringLiteral("Verse 1\n") + line));
        QVERIFY2(m_songs->report().contains(
                     "too many characters in a slide of \"Verse 1\": 10,001; the limit is 10,000"),
                 qPrintable(m_songs->report()));
        QVERIFY(m_songs->songs().isEmpty());

        // In the window, the dialog stays open with the reason and what was typed.
        QQuickWindow *window = loadOperatorWindow();
        auto *dialog = window->findChild<QObject *>("libraryPasteDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        dialog->findChild<QObject *>("pasteTitle")->setProperty("text", "Too Long");
        dialog->findChild<QObject *>("pasteLyrics")->setProperty("text", QStringLiteral("Verse 1\n") + line);
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(dialog->findChild<QObject *>("pasteProblem")->property("text").toString().contains("too many characters"));
        QCOMPARE(dialog->findChild<QObject *>("pasteLyrics")->property("text").toString().size(), line.size() + 8);
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));   // Cancel closes it for good
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTest::qWait(300);
        QVERIFY(!dialog->property("visible").toBool());
    }

    // #133 / #138 review: pasting a new song never waits on another program's lock; it says
    // so, changes nothing, and the paste dialog keeps the lyrics so the operator can retry.
    void pastingASongWhileTheLibraryIsBusyFailsAtOnceAndKeepsText()
    {
        const QString lyrics = QStringLiteral("Verse 1\nPasted lyrics that must survive\n");
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QSignalSpy changed(m_songs, &SongLibrary::songsChanged);
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_songs->createFromPaste("Pasted Hymn", lyrics));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(m_songs->report(),
                     QStringLiteral("Couldn't save \"Pasted Hymn\": the library is in use by another program. Try again."));
            QCOMPARE(changed.count(), 0);
            QVERIFY(m_songs->songs().isEmpty());
            QVERIFY(m_songs->selectedId().isEmpty());
            QVERIFY(other.releaseLock());
        }

        // Through ServicePane's resolve paste dialog: a busy library keeps the dialog open with
        // the typed title and lyrics, links nothing, and lets the operator retry once free.
        const QString service = openImportedService({"Unmatched Song"});
        QQuickWindow *window = loadOperatorWindow();
        QObject *resolveMenu = window->findChild<QObject *>("resolveMenu");
        QObject *resolvePaste = menuEntry(window, "resolveMenu", "resolvePaste");
        QObject *pasteDialog = window->findChild<QObject *>("resolvePasteDialog");
        QVERIFY(resolveMenu && resolvePaste && pasteDialog);
        m_services->select(0);
        QVERIFY(QMetaObject::invokeMethod(resolveMenu, "open"));
        QTRY_VERIFY(resolveMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(resolvePaste, "triggered"));
        QTRY_VERIFY(pasteDialog->property("opened").toBool());

        QObject *pasteTitle = pasteDialog->findChild<QObject *>("pasteTitle");
        QObject *pasteLyrics = pasteDialog->findChild<QObject *>("pasteLyrics");
        QObject *pasteProblem = pasteDialog->findChild<QObject *>("pasteProblem");
        QVERIFY(pasteTitle && pasteLyrics && pasteProblem);
        pasteTitle->setProperty("text", QStringLiteral("Pasted Hymn"));
        pasteLyrics->setProperty("text", lyrics);

        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(QMetaObject::invokeMethod(pasteDialog, "accept"));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QTRY_VERIFY(pasteDialog->property("opened").toBool());
            QCOMPARE(pasteProblem->property("text").toString(),
                     QStringLiteral("Couldn't save \"Pasted Hymn\": the library is in use by another program. Try again."));
            QCOMPARE(pasteTitle->property("text").toString(), QStringLiteral("Pasted Hymn"));
            QCOMPARE(pasteLyrics->property("text").toString(), lyrics);
            QVERIFY(m_songs->songs().isEmpty());
            QCOMPARE(item(0)["kind"].toString(), QStringLiteral("placeholder"));
            QVERIFY(other.releaseLock());
        }

        // Retry without retyping: saves the song and links it into the service.
        QVERIFY(QMetaObject::invokeMethod(pasteDialog, "accept"));
        QTRY_VERIFY(!pasteDialog->property("visible").toBool());
        QCOMPARE(m_songs->songs().size(), 1);
        QCOMPARE(m_songs->selectedTitle(), QStringLiteral("Pasted Hymn"));
        QCOMPARE(m_services->openId(), service);
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
        QCOMPARE(item(0)["title"].toString(), QStringLiteral("Pasted Hymn"));
    }

    // #133 review: a non-busy store failure from SongStore::save already carries "Couldn't save",
    // so createFromPaste must not wrap it in a second "Couldn't save" prefix.
    void pastingASongDoesNotDuplicateSavePrefixOnStoreFailure()
    {
        QSqlQuery trigger(m_songs->library()->database());
        QVERIFY(trigger.exec("CREATE TEMP TRIGGER refuse_paste BEFORE INSERT ON song "
                             "BEGIN SELECT RAISE(ABORT, 'disk refused'); END"));
        QVERIFY(!m_songs->createFromPaste("Pasted Hymn", "Verse 1\nLine one\n"));
        const QString report = m_songs->report();
        QVERIFY2(report.startsWith(QStringLiteral("Couldn't save \"Pasted Hymn\": ")), qPrintable(report));
        QVERIFY2(report.contains(QStringLiteral("disk refused")), qPrintable(report));
        QCOMPARE(report.count(QStringLiteral("Couldn't save")), 1);
        QVERIFY(m_songs->songs().isEmpty());
        QVERIFY(trigger.exec("DROP TRIGGER temp.refuse_paste"));
    }

    // #83: an oversized file in a GUI import is skipped by the worker with its reason and
    // warnings; the valid one beside it imports.
    void anOversizedFileInAnImportIsSkippedAndTheRestImports()
    {
        const QString folder = m_dir.filePath(QStringLiteral("pro-%1").arg(++m_folders));
        QDir().mkpath(folder);
        QByteArray huge = pb::bytes(11, pb::arrangement("a", "A", {"g0", "missing-group"}));   // a warning
        for (int i = 0; i <= songlimits::kGroups; ++i) {
            huge += pb::bytes(12, pb::cueGroup(QString("g%1").arg(i), "Verse", {}, {QString("c%1").arg(i)}));
            huge += pb::bytes(13, pb::cue(QString("c%1").arg(i), "Sing"));
        }
        QByteArray valid = pb::bytes(12, pb::cueGroup("g", "Chorus", {}, {"c"}));
        valid += pb::bytes(13, pb::cue("c", "Sing"));
        for (const auto &[name, bytes] : {std::pair{"Huge.pro", huge}, std::pair{"Valid.pro", valid}}) {
            QFile f(QDir(folder).filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(bytes);
        }

        QVERIFY(m_songs->importProPresenter(QUrl::fromLocalFile(folder)));
        QVERIFY(waitForImport());
        const QString report = m_songs->report();
        QVERIFY2(report.startsWith("Imported 1 songs from ProPresenter.\n"
                                   "Skipped 1: too many groups: 501; the limit is 500:\n  Huge.pro\n"),
                 qPrintable(report));
        QVERIFY2(report.contains("\nHuge.pro: "), qPrintable(report));   // the parser's warning
        QCOMPARE(titles(m_songs->songs()), QStringList{"Valid"});
    }

    void openingAnotherLibraryStopsAnImportWithoutWaitingForIt()
    {
        const QString first = m_dir.filePath(QString::number(m_libraries));
        const QString folder = writeSongFiles(1000);
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));
        QTRY_VERIFY(!m_songs->songs().isEmpty());   // under way: a batch has been saved
        QElapsedTimer took;
        took.start();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY2(took.elapsed() < kMaxStallMs, qPrintable(QString("opening took %1 ms").arg(took.elapsed())));
        QVERIFY(m_songs->songs().isEmpty());   // the new library, at once
        QVERIFY(m_songs->importing());         // the old import is stopping...
        QCOMPARE(m_songs->importProgress(), QStringLiteral("Stopping the import…"));
        QVERIFY(!m_songs->importSongs(QUrl::fromLocalFile(folder)));

        QVERIFY(waitForImport());   // ...and says what it got through
        const QString report = m_songs->report();
        QVERIFY2(report.startsWith("The import was stopped after "), qPrintable(report));
        const int imported = QRegularExpression("Imported (\\d+) songs").match(report).captured(1).toInt();
        QVERIFY(imported > 0 && imported < 1000);
        QVERIFY(m_songs->songs().isEmpty());   // into the old library, not this one
        QVERIFY(m_songs->openLibrary(first));
        QCOMPARE(m_songs->songs().size(), imported);
    }

    void quittingMidImportWaitsOnlyBriefly()
    {
        const QString folder = writeSongFiles(1000);
        QVERIFY(m_songs->importSongs(QUrl::fromLocalFile(folder)));
        QTRY_VERIFY(m_songs->importProgress().contains(" of 1000"));
        QElapsedTimer took;
        took.start();
        m_engine.reset();   // the singletons go with the engine, as at quit
        m_songs = nullptr;
        QVERIFY2(took.elapsed() < 3500, qPrintable(QString("quitting took %1 ms").arg(took.elapsed())));
        QTest::qWait(50);   // nothing from the stopped worker arrives at a deleted object
    }

    // #55: an imported service whose songs the library doesn't have yet. Returns its id.
    QString openImportedService(const QStringList &songTitles, bool autoLink = false)
    {
        PcoPlanItems plan;
        for (int i = 0; i < songTitles.size(); ++i) {
            PcoItem it;
            it.id = QString::number(i + 1);
            it.type = PcoItemType::Song;
            it.title = songTitles[i];
            it.position = i + 1;
            it.song = PcoSong{"p" + it.id, songTitles[i], {}, "Traditional", "Public Domain"};
            it.arrangement = PcoArrangement{"a" + it.id, "Default", {"Intro", "Verse 1", "Chorus", "Bridge 2"}, 0, {}, 0};
            plan.items << it;
        }
        PcoPlan p;
        p.id = "70001";
        Service s = serviceFromPlan({"900", "Sunday"}, p, plan, QDateTime::currentDateTimeUtc()).service;
        if (autoLink) {
            SongStore songs(*m_songs->library());
            for (Song song : linkSongs(s, songs).songs)   // as PlanImporter does, with the service
                songs.save(song);
        }
        if (!ServiceStore(*m_songs->library()).save(s).ok)
            qFatal("couldn't save the imported service");
        const QString id = s.id.toString(QUuid::WithoutBraces);
        m_services->openAdded(id);
        return id;
    }

    QVariantMap item(int index) const { return m_services->items().value(index).toMap(); }
    QString itemId(int index) const { return item(index).value("id").toString(); }

    void anImportedSongIsResolvedByASuggestion()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));   // two: never picked for the operator
        const QString service = openImportedService({"Amazing Grace"});
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("placeholder"));
        QVERIFY(item(0)["songPlaceholder"].toBool());
        const QVariantList suggestions = item(0)["suggestions"].toList();
        QCOMPARE(suggestions.size(), 2);

        const QString chosen = suggestions[1].toMap()["id"].toString();
        QVERIFY(m_services->linkSong(service, itemId(0), chosen));
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
        QVERIFY(!item(0)["songPlaceholder"].toBool());
        QVERIFY(item(0)["hasSlides"].toBool());
        QCOMPARE(m_songs->loadSong(QUuid::fromString(chosen))->pcoSongId, QStringLiteral("p1"));   // next week: at once
        QVERIFY(m_services->report().contains("Bridge 2"));   // the gap in the song is pointed out
        QCOMPARE(m_services->selectedIndex(), 0);
    }

    // PR #123 review: linking saves the song, and an oversized style stored on it stays.
    void linkingKeepsAStoredOversizedStyle()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        const QString id = m_songs->selectedId();
        const Song song = *m_songs->loadSong(QUuid::fromString(id));
        QSqlQuery q(m_songs->library()->database());
        q.prepare("UPDATE song_group SET slide_overrides = ? WHERE id = ?");
        q.addBindValue(QStringLiteral("[{\"later\":\"%1\"}]").arg(QString(20 * 1024, 'x')));
        q.addBindValue(song.groups[1].id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());
        const QJsonObject big = m_songs->loadSong(song.id)->groups[1].slideOverride(0);
        QVERIFY(!big.isEmpty());

        const QString service = openImportedService({"Amazing Grace"});
        QVERIFY(m_services->linkSong(service, itemId(0), id));
        QCOMPARE(m_songs->loadSong(song.id)->pcoSongId, QStringLiteral("p1"));   // it saved
        QCOMPARE(m_songs->loadSong(song.id)->groups[1].slideOverride(0), big);
    }

    // #130 round 3: every refusal says why. Linking a song to an item whose stored kind
    // doesn't allow linking (e.g. a media item, or a placeholder another program turned into
    // text on disk) replaces any prior report with an explicit refusal and changes nothing.
    void linkingAnIncompatibleItemReportsWhy()
    {
        const QStringList ids = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addSong(ids[0]));
        QVERIFY(m_services->addMedia(service, QUuid::createUuid().toString(QUuid::WithoutBraces), "Countdown", 1));
        QVERIFY(!m_services->relinkSong(service, itemId(0), QUuid::createUuid().toString(QUuid::WithoutBraces)));
        const QString prior = m_services->report();
        QVERIFY2(prior.contains("no longer in the library"), qPrintable(prior));

        QSignalSpy changed(m_services, &ServiceList::reportChanged);
        QVERIFY(!m_services->linkSong(service, itemId(1), ids[0]));
        QCOMPARE(changed.count(), 1);
        QVERIFY(m_services->report() != prior);
        QVERIFY2(m_services->report().contains("can't be linked to a song"), qPrintable(m_services->report()));

        // Same under the lock when another program turns a placeholder into text on disk.
        const QString imported = openImportedService({"Amazing Grace"});
        const QString placeholderId = itemId(0);
        ServiceStore store(*m_songs->library());
        const QUuid importedUuid = QUuid::fromString(imported);
        {
            Service onDisk = *store.load(importedUuid);
            onDisk.items[0].kind = ServiceItem::Kind::Text;
            onDisk.items[0].body = QStringLiteral("Keep this text");
            QVERIFY(store.save(onDisk).ok);
        }
        QVERIFY(!m_services->removeItem(imported, QUuid::createUuid().toString(QUuid::WithoutBraces)));
        const QString priorImported = m_services->report();
        QVERIFY2(priorImported.contains("no longer in the service"), qPrintable(priorImported));
        changed.clear();
        QVERIFY(!m_services->linkSong(imported, placeholderId, ids[0]));
        QCOMPARE(changed.count(), 1);
        QVERIFY(m_services->report() != priorImported);
        QVERIFY2(m_services->report().contains("can't be linked to a song"), qPrintable(m_services->report()));
        const Service stored = *store.load(importedUuid);
        QCOMPARE(stored.items[0].kind, ServiceItem::Kind::Text);
        QCOMPARE(stored.items[0].body, QStringLiteral("Keep this text"));
    }

    // Thermo: relinking is all or nothing. If the chosen song can't take the Planning Center
    // id, the item stays on the old song, which keeps the id, so the link is never on no song.
    void relinkingThatCantSaveTheChosenSongKeepsTheOldLink()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        const QUuid wrong = QUuid::fromString(m_songs->selectedId());
        QVERIFY(m_songs->createFromPaste("Amazing Grace Hymn", kLyrics));
        const QUuid right = QUuid::fromString(m_songs->selectedId());
        const QString service = openImportedService({"Amazing Grace"}, true);
        QCOMPARE(m_songs->loadSong(wrong)->pcoSongId, QStringLiteral("p1"));
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec(QStringLiteral("CREATE TRIGGER refuse BEFORE UPDATE ON song WHEN NEW.id = '%1' "
                                      "BEGIN SELECT RAISE(ABORT, 'refused'); END")
                           .arg(right.toString(QUuid::WithoutBraces))));

        QVERIFY(!m_services->relinkSong(service, itemId(0), right.toString(QUuid::WithoutBraces)));
        QVERIFY2(m_services->report().contains("refused"), qPrintable(m_services->report()));
        m_services->select(0);
        QCOMPARE(m_services->selectedSongId(), wrong.toString(QUuid::WithoutBraces));
        const Service stored = *ServiceStore(*m_songs->library()).load(QUuid::fromString(m_services->openId()));
        QCOMPARE(stored.items[0].ref, wrong);
        QCOMPARE(m_songs->loadSong(wrong)->pcoSongId, QStringLiteral("p1"));   // still matches next week
        QVERIFY(m_songs->loadSong(right)->pcoSongId.isEmpty());
    }

    // Thermo: moving the link writes only the link, so a song the library would refuse to save
    // whole (here one over the slide limit) doesn't stop it.
    void relinkingAwayFromAnOversizedSongStillMovesTheLink()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        const QUuid wrong = QUuid::fromString(m_songs->selectedId());
        QVERIFY(m_songs->createFromPaste("Amazing Grace Hymn", kLyrics));
        const QUuid right = QUuid::fromString(m_songs->selectedId());
        const QString service = openImportedService({"Amazing Grace"}, true);
        QCOMPARE(m_songs->loadSong(wrong)->pcoSongId, QStringLiteral("p1"));
        QSqlQuery q(m_songs->library()->database());
        q.prepare("UPDATE song_group SET slides = ? WHERE id = ?");
        q.addBindValue(QStringLiteral("[\"%1\"]").arg(QString(songlimits::kCharactersPerSlide + 1, 'a')));
        q.addBindValue(m_songs->loadSong(wrong)->groups[0].id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec());

        QVERIFY(m_services->relinkSong(service, itemId(0), right.toString(QUuid::WithoutBraces)));
        QVERIFY(m_songs->loadSong(wrong)->pcoSongId.isEmpty());
        QCOMPARE(m_songs->loadSong(right)->pcoSongId, QStringLiteral("p1"));
    }

    // Review of #85: a wrong link by title doesn't stick. Relinking moves the Planning
    // Center id, so next week links the right song by id instead of asking again.
    void relinkingMovesThePlanningCenterId()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        const QUuid wrong = QUuid::fromString(m_songs->selectedId());
        QVERIFY(m_songs->createFromPaste("Amazing Grace Hymn", kLyrics));
        const QUuid right = QUuid::fromString(m_songs->selectedId());

        const QString service = openImportedService({"Amazing Grace"}, true);   // links to "Amazing Grace" by title
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
        QCOMPARE(m_songs->loadSong(wrong)->pcoSongId, QStringLiteral("p1"));

        QVERIFY(m_services->relinkSong(service, itemId(0), right.toString(QUuid::WithoutBraces)));
        QVERIFY(m_songs->loadSong(wrong)->pcoSongId.isEmpty());
        QCOMPARE(m_songs->loadSong(right)->pcoSongId, QStringLiteral("p1"));

        openImportedService({"Amazing Grace"}, true);   // next week's plan
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
        m_services->select(0);
        QCOMPARE(m_services->selectedSongId(), right.toString(QUuid::WithoutBraces));   // by id, not "confirm"
    }

    void anImportedSongIsLinkedToTheLibrarysSelectedSong()
    {
        QVERIFY(m_songs->createFromPaste("Grace Hymn", kLyrics));
        const QString id = m_songs->selectedId();
        const QString service = openImportedService({"Something Else Entirely"});
        QVERIFY(item(0)["suggestions"].toList().isEmpty());
        QVERIFY(m_services->linkSong(service, itemId(0), id));
        QCOMPARE(item(0)["title"].toString(), QStringLiteral("Grace Hymn"));
        // The link survives reopening the service.
        m_services->openService(m_services->openId());
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("song"));
    }

    void anImportedSongCanBeLeftBlank()
    {
        const QString service = openImportedService({"Not In The Library", "Another"});
        QVERIFY(m_services->leaveBlank(service, itemId(1)));
        QCOMPARE(item(1)["kind"].toString(), QStringLiteral("text"));
        QVERIFY(item(1)["hasSlides"].toBool());   // one blank slide to land on
        QVERIFY(!item(1)["songPlaceholder"].toBool());
        QCOMPARE(item(0)["kind"].toString(), QStringLiteral("placeholder"));
        QVERIFY(!m_services->linkSong(service, itemId(0), QUuid::createUuid().toString()));   // no such song
        QVERIFY(!m_services->linkSong(service, QUuid::createUuid().toString(QUuid::WithoutBraces), m_songs->selectedId()));
    }

    void aSongAddedAfterTheImportIsSuggested()
    {
        const QString service = openImportedService({"Amazing Grace"});
        QVERIFY(item(0)["suggestions"].toList().isEmpty());
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));   // pasted in from the library pane
        QTRY_COMPARE(item(0)["suggestions"].toList().size(), 1);
        QVERIFY(m_services->linkSong(service, itemId(0), m_songs->selectedId()));
    }

    void theResolveButtonShowsForAnUnlinkedSong()
    {
        QQuickWindow *window = loadOperatorWindow();
        const QString service = openImportedService({"Not In The Library"});
        m_services->addHeader(service, "Worship");   // after the song, selected
        auto *resolve = findItem(window->contentItem(), "resolvePlaceholder");
        QVERIFY(resolve);
        QVERIFY(!resolve->isVisible());
        m_services->select(0);
        QTRY_VERIFY(resolve->isVisible());
        QVERIFY(m_services->leaveBlank(service, itemId(0)));
        QTRY_VERIFY(!resolve->isVisible());
    }

    // #56: an item Planning Center took out stays, marked, and the service can be updated.
    void anItemRemovedInPlanningCenterIsMarked()
    {
        QQuickWindow *window = loadOperatorWindow();
        const QString id = openImportedService({"Example Song", "Gone Song"});
        ServiceStore store(*m_songs->library());
        Service s = *store.load(QUuid::fromString(id));
        s.items[1].pcoRemoved = true;
        QVERIFY(store.save(s).ok);
        m_services->openAdded(id);
        QVERIFY(m_services->openImported());
        QVERIFY(item(1)["pcoRemoved"].toBool());

        const auto marked = [&] {
            QQuickItem *row = findItem(window->contentItem(), "serviceItem1");
            if (!row)
                return false;
            for (QQuickItem *c : row->childItems()) {
                if (c->property("text").toString().endsWith("(removed in Planning Center)")
                    && c->property("font").value<QFont>().strikeOut())
                    return true;
            }
            return false;
        };
        QTRY_VERIFY(marked());
        auto *serviceMenu = window->findChild<QObject *>("serviceMenu");
        auto *update = window->findChild<QObject *>("reimportService");
        QVERIFY(serviceMenu && update);
        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(update->property("enabled").toBool());

        QVERIFY(m_services->createService("Local only"));
        QVERIFY(!m_services->openImported());
        QTRY_VERIFY(!serviceMenu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(serviceMenu, "open"));
        QTRY_VERIFY(serviceMenu->property("visible").toBool());
        QVERIFY(!update->property("enabled").toBool());
    }

    // #329: A section header's title is text, so it needs 4.5:1 contrast against its row, the WCAG AA
    // minimum for text. Its collapse chevron is the only sign that the header folds, so it needs 3:1,
    // the WCAG minimum for controls.
    void aSectionHeaderIsReadableOnItsRow()
    {
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(m_services->createService("Sunday"));
        const QString service = m_services->openId();
        QVERIFY(m_services->addHeader(service, "Welcome"));
        QVERIFY(m_services->addText(service, "", ""));
        QCOMPARE(m_services->selectedIndex(), 1);   // the header row is at rest, not selected

        QQuickItem *rowBg = item(window, "itemRowBackground0");
        QTRY_COMPARE(rowBg->property("color").value<QColor>(), rowBg->property("restColor").value<QColor>());
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QColor panel = theme->property("bgPanel").value<QColor>();
        const QColor title = item(window, "itemTitle0")->property("color").value<QColor>();
        const QColor chevron = item(window, "itemCollapseIcon0")->property("color").value<QColor>();
        // The title and chevron keep their colors when the row is hovered; only the fill changes.
        for (const QColor &fill : {rowBg->property("color").value<QColor>(), theme->property("bgSurfaceHover").value<QColor>()}) {
            const QColor background = over(fill, panel);
            QVERIFY2(contrastRatio(title, background) >= 4.5,
                     qPrintable(fill.name() + ": " + QString::number(contrastRatio(title, background))));
            QVERIFY2(contrastRatio(chevron, background) >= 3,
                     qPrintable(fill.name() + ": " + QString::number(contrastRatio(chevron, background))));
        }
    }

    // A header removed in Planning Center fades like any other removed item.
    void aSectionHeaderRemovedInPlanningCenterLooksLikeOtherRemovedItems()
    {
        QQuickWindow *window = loadOperatorWindow();
        QVERIFY(m_services->createService("Sunday"));
        const QString id = m_services->openId();
        QVERIFY(m_services->addHeader(id, "Welcome"));
        QVERIFY(m_services->addText(id, "", ""));
        ServiceStore store(*m_songs->library());
        Service s = *store.load(QUuid::fromString(id));
        s.items[0].pcoRemoved = true;
        s.items[1].pcoRemoved = true;
        QVERIFY(store.save(s).ok);
        QVERIFY(m_services->openAdded(id));
        QVERIFY(item(0)["pcoRemoved"].toBool());

        QTRY_VERIFY(item(window, "itemTitle0")->property("font").value<QFont>().strikeOut());
        QCOMPARE(item(window, "itemTitle0")->property("color").value<QColor>(),
                 item(window, "itemTitle1")->property("color").value<QColor>());
    }

    void importReportNamesSkippedFilesByReason()
    {
        SongLibrary::ImportSummary s{"from ProPresenter", {"A", "B"},
                                     {{"x.pro", "not a song"}, {"y.pro", "too large to be a song"}, {"z.pro", "not a song"}},
                                     {{"bad.pro", "truncated"}}, {}};
        QCOMPARE(SongLibrary::importReport(s),
                 QStringLiteral("Imported 2 songs from ProPresenter.\n"
                                "Skipped 2: not a song:\n  x.pro\n  z.pro\n"
                                "Skipped 1: too large to be a song:\n  y.pro\n"
                                "Couldn't read bad.pro: truncated"));
        s.stopped = true;
        s.filesDone = 5;
        s.filesTotal = 9;
        QVERIFY(SongLibrary::importReport(s).startsWith("The import was stopped after 5 of 9 files.\nImported 2 songs"));
        s.filesDone = 0;
        s.filesTotal = -1;   // stopped while the folder was still being listed
        QVERIFY(SongLibrary::importReport(s).startsWith("The import was stopped before its files were counted.\n"));
    }

    // #145, #162: the live output preview switches between Audience and a stage template, shows
    // an empty state when nothing is on-air, and never steals keyboard focus from Show Mode.
    void livePreviewSwitchesBetweenAudienceAndStage()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QQuickItem *audiencePreview = item(window, "audiencePreview");
        QQuickItem *stageLoader = item(window, "stagePreviewLoader");
        QQuickItem *clearOverlay = item(window, "outputClearOverlay");
        QQuickItem *liveBadge = item(window, "livePreviewBadge");
        QQuickItem *toggle = item(window, "previewModeToggle");

        QVERIFY(audiencePreview->isVisible());
        QVERIFY(!stageLoader->isVisible());
        QVERIFY(!stageLoader->property("active").toBool());
        QVERIFY(clearOverlay->isVisible());
        QVERIFY(!liveBadge->isVisible());

        // Going live hides the Output Clear overlay and lights the LIVE badge.
        QVERIFY(m_songs->createFromPaste("Amazing Grace", kLyrics));
        QVERIFY(m_songs->goLive(0));
        QTRY_VERIFY(!clearOverlay->isVisible());
        QTRY_VERIFY(liveBadge->isVisible());

        // Picking the Default stage template with the mouse activates the stage view.
        QVERIFY(pickWithMouse(window, toggle, "Default"));
        QTRY_VERIFY(!audiencePreview->isVisible());
        QTRY_VERIFY(stageLoader->isVisible());
        QTRY_VERIFY(stageLoader->property("active").toBool());
        QTRY_VERIFY(findItem(stageLoader, "stageText_current") != nullptr);

        // Keys still drive slides after picking.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->slideIndex(), 0);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);

        // Collapsing the right rail deactivates the stage view so its clock timer stops while hidden.
        QQuickItem *toggleRail = item(window, "toggleRightRail");
        click(window, toggleRail);
        QTRY_VERIFY(!stageLoader->property("active").toBool());
        click(window, toggleRail);
        QTRY_VERIFY(stageLoader->property("active").toBool());

        // Switching back to Audience restores the Audience preview and deactivates the stage view.
        QVERIFY(pickWithMouse(window, toggle, "Audience"));
        QTRY_VERIFY(audiencePreview->isVisible());
        QTRY_VERIFY(!stageLoader->property("active").toBool());
    }

    // The rail's picture of the audience has the audience's mask (#436), so the operator can see why part of
    // the screen is black. With nothing live, "Output Clear" is readable.
    void theRailShowsTheAudiencesMask()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *preview = item(window, "audiencePreview");
        auto *masks = m_engine->singletonInstance<OutputMasks *>("Visualis.Ui", "OutputMasks");
        masks->setShape("stage", OutputMasks::Ellipse);
        QVERIFY(!findItem(preview, "previewMask"));
        masks->setShape("audience", OutputMasks::Rectangle);
        masks->setSize("audience", OutputMasks::Left, 45);
        QVERIFY(findItem(preview, "previewMask"));

        QVERIFY(m_live->setBackground(BackgroundRef::solid("#ff0000"), {}));
        const auto colorAt = [&](double across) {
            const QImage shot = window->grabWindow();
            const QPointF p = preview->mapToScene(QPointF(preview->width() * across, preview->height() * 0.05));
            return shot.pixelColor((p * shot.devicePixelRatio()).toPoint());
        };
        QTRY_COMPARE(colorAt(0.6), QColor(Qt::red));
        QCOMPARE(colorAt(0.3), QColor(Qt::black));

        m_live->clearAll();
        QTRY_VERIFY(item(window, "outputClearOverlay")->isVisible());
        QTRY_VERIFY(!findItem(preview, "previewMask"));
    }

    // #577: under Black or Logo, the rail's badge and preview border stop saying LIVE. Without a cover,
    // they're lit when anything is on, such as a background with the text cleared.
    void theRailsLiveBadgeFollowsTheCover()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(m_live->pickBackground(sunrise));
        m_live->clearText();
        QQuickItem *badge = item(window, "livePreviewBadge");
        QQuickItem *border = item(window, "livePreviewBorder");
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const auto borderIs = [&](const char *token) {
            return border->property("border").value<QObject *>()->property("color").value<QColor>()
                   == theme->property(token).value<QColor>();
        };
        QTRY_VERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
        QVERIFY(borderIs("live"));

        QTest::keyClick(window, Qt::Key_Period);
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("BLACK"));
        QCOMPARE(badge->property("tone").toString(), QStringLiteral("neutral"));
        QVERIFY(borderIs("offScreen"));

        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(badge->property("text").toString(), QStringLiteral("LIVE"));
        QVERIFY(borderIs("live"));
        QVERIFY(item(window, "clearAllButton")->property("layerActive").toBool());

        // The cover shows with nothing under it too.
        m_live->clearAll();
        QVERIFY(!badge->isVisible());
        QVERIFY(borderIs("borderDefault"));
        QTest::keyClick(window, Qt::Key_Period);
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("BLACK"));
        QVERIFY(borderIs("offScreen"));
        QTest::keyClick(window, Qt::Key_Period);

        // Only the livestream shows this lower third.
        ServiceItem speaker;
        speaker.id = QUuid::createUuid();
        speaker.kind = ServiceItem::Kind::Text;
        speaker.body = "Jane Doe";
        speaker.overrides = {{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)},
                             {"lowerThirdRoute", "livestream"}};
        QVERIFY(m_live->show(liveItem(speaker, std::nullopt, templateSet({}), {})));
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("STREAM"));
        QCOMPARE(badge->property("tone").toString(), QStringLiteral("neutral"));
        QVERIFY(borderIs("offScreen"));
    }

    // #145: tactile layer clear pills reflect live layer state, clear/restore layers on
    // click, and keep focus off themselves so Space still drives slides.
    void layerClearButtonsClearAndRestoreWithoutStealingFocus()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(m_live->pickBackground(sunrise));

        QQuickItem *clearAll = item(window, "clearAllButton");
        QQuickItem *clearText = item(window, "clearTextButton");
        QQuickItem *clearBg = item(window, "clearBackgroundButton");

        QTRY_VERIFY(clearAll->property("layerActive").toBool());
        QTRY_VERIFY(clearText->property("layerActive").toBool());
        QTRY_VERIFY(clearBg->property("layerActive").toBool());
        QCOMPARE(clearBg->property("shortcutHint").toString(), QStringLiteral("B"));

        click(window, clearText);
        QTRY_VERIFY(m_live->textCleared());
        QVERIFY(!m_live->backgroundCleared());
        QTRY_VERIFY(!clearText->property("layerActive").toBool());
        QVERIFY(clearAll->property("layerActive").toBool());   // background is still live

        // Space still advances to the next slide (which also restores text).
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_live->textCleared());
        QTRY_VERIFY(clearText->property("layerActive").toBool());

        // Clicking Clear Bg clears the background; clicking again restores it (Show Bg, no B hint).
        click(window, clearBg);
        QTRY_VERIFY(m_live->backgroundCleared());
        QTRY_VERIFY(!clearBg->property("layerActive").toBool());
        QCOMPARE(clearBg->property("text").toString(), QStringLiteral("Show Bg"));
        QCOMPARE(clearBg->property("shortcutHint").toString(), QString());

        click(window, clearBg);
        QTRY_VERIFY(!m_live->backgroundCleared());
        QTRY_VERIFY(clearBg->property("layerActive").toBool());
        QCOMPARE(clearBg->property("text").toString(), QStringLiteral("Clear Bg"));
        QCOMPARE(clearBg->property("shortcutHint").toString(), QStringLiteral("B"));

        // Clear All clears both text and background.
        click(window, clearAll);
        QTRY_VERIFY(m_live->textCleared() && m_live->backgroundCleared());
        QTRY_VERIFY(!clearAll->property("layerActive").toBool());
        QTRY_VERIFY(item(window, "outputClearOverlay")->isVisible());

        // With no background loaded, Clear All must not switch the pill to "Show Bg".
        QVERIFY(m_live->pickBackground(""));
        click(window, clearAll);
        QTRY_VERIFY(m_live->backgroundCleared());
        QCOMPARE(clearBg->property("text").toString(), QStringLiteral("Clear Bg"));
        QCOMPARE(clearBg->property("shortcutHint").toString(), QStringLiteral("B"));
    }

    // #385: clicking Clear Lower Third in the right rail runs clear_lower_third and leaves lyrics up.
    void clearLowerThirdButtonRunsClearLowerThird()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *clearLt = item(window, "clearLowerThirdButton");
        QQuickItem *clearText = item(window, "clearTextButton");
        QVERIFY(clearLt && clearText);
        QVERIFY(!clearLt->property("layerActive").toBool());

        ServiceItem ltItem;
        ltItem.id = QUuid::createUuid();
        ltItem.kind = ServiceItem::Kind::Text;
        ltItem.title = QStringLiteral("Speaker");
        ltItem.body = QStringLiteral("Pastor Jane Doe");
        ltItem.overrides = QJsonObject{{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)}};
        QVERIFY(m_live->show(liveItem(ltItem, std::nullopt, templateSet({}), {}), 0));
        QTRY_VERIFY(clearLt->property("layerActive").toBool());
        QVERIFY(clearText->property("layerActive").toBool());

        click(window, clearLt);
        QTRY_VERIFY(m_live->lowerThirdCleared());
        QTRY_VERIFY(!clearLt->property("layerActive").toBool());
        QVERIFY(!m_live->textCleared());
        QVERIFY(clearText->property("layerActive").toBool());
    }

    // #361: the rail's play/pause button runs play_pause_background. The row appears only while a
    // video is showing. Videos don't decode offscreen, so the test shows the row over a still.
    void thePlayPauseButtonPausesTheBackground()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(m_live->pickBackground(sunrise));
        QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));   // drops the binding

        click(window, "backgroundPlayPause");
        QVERIFY(m_live->background().paused);
        click(window, "backgroundPlayPause");
        QVERIFY(!m_live->background().paused);
    }

    // #506: the transport's speaker button runs mute_background. The test runs over a still, as above.
    void theMuteButtonMutesTheBackground()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        auto *player = m_engine->singletonInstance<QObject *>("Visualis.Ui", "BackgroundPlayer");
        QVERIFY(m_live->pickBackground(sunrise));
        QTRY_COMPARE(player->property("showingId").toString(), sunrise);   // mute waits for it to show
        QVERIFY(QQmlProperty(item(window, "backgroundTransport"), "visible").write(true));   // drops the binding
        window->grabWindow();   // runs the layouts' polish, which places the transport's second row

        click(window, "backgroundMute");
        QCOMPARE(m_live->background().muted, std::optional(false));
        click(window, "backgroundMute");
        QCOMPARE(m_live->background().muted, std::optional(true));
    }

    // #361: the rail's Fade Out clears the background layer, and Fade In shows it again.
    void theFadeButtonClearsAndShowsTheBackground()
    {
        const QString sunrise = importImage("Sunrise");
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(m_live->pickBackground(sunrise));
        QQuickItem *fade = item(window, "backgroundFade");
        QCOMPARE(fade->property("text").toString(), QStringLiteral("Fade Out"));

        click(window, fade);
        QVERIFY(m_live->backgroundCleared());
        QTRY_COMPARE(fade->property("text").toString(), QStringLiteral("Fade In"));
        click(window, fade);
        QVERIFY(!m_live->backgroundCleared());
    }

    // #145: toggling the right rail collapses and restores it without stealing keyboard focus.
    // #261: the toolbar's displays button opens the Displays page in Settings.
    void rightRailTogglesAndDisplaysButtonOpensDisplaySettings()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *rail = item(window, "rightRail");
        QQuickItem *toggleBtn = item(window, "toggleRightRail");
        QQuickItem *displaysButton = item(window, "outputDisplaySettings");

        QVERIFY(rail->isVisible());
        click(window, toggleBtn);
        QTRY_VERIFY(!rail->isVisible());

        // Show Mode shortcuts still work after clicking toolbar buttons.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);

        click(window, toggleBtn);
        QTRY_VERIFY(rail->isVisible());
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 2);

        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(!settings->isVisible());
        click(window, displaysButton);
        QTRY_VERIFY(settings->isVisible());
        QTRY_VERIFY(findItem(settings->contentItem(), "displaysPane")->isVisible());
        QCOMPARE(m_live->slideIndex(), 2);   // the output is left alone
    }

    // #422: one click turns an output off. Its window stays up and shows black, so the display
    // never shows the desktop. A second click turns the output back on.
    void theToolbarTurnsAnOutputOffAndOn()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<QObject *>("Visualis.Ui", "OutputController");
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        QQuickItem *cover = findItem(audience->contentItem(), "outputOff");
        QVERIFY(cover);
        QQuickItem *pill = item(window, "audienceOutputToggle");
        QVERIFY(!cover->isVisible());
        QCOMPARE(pill->property("text").toString(), QStringLiteral("Audience"));

        click(window, pill);
        QTRY_COMPARE(outputs->property("turnedOff").toStringList(), QStringList{"audience"});
        QVERIFY(cover->isVisible());
        QCOMPARE(pill->property("text").toString(), QStringLiteral("Audience Off"));
        QCOMPARE(m_live->slideIndex(), 0);   // the live state is left alone

        click(window, pill);
        QTRY_VERIFY(outputs->property("turnedOff").toStringList().isEmpty());
        QVERIFY(!cover->isVisible());
        QCOMPARE(pill->property("text").toString(), QStringLiteral("Audience"));
    }

    // #422: Cmd+Shift+1 and Cmd+Shift+2 turn the audience and stage outputs off and on. The
    // live keys still change slides while an output is off.
    void keysTurnEachOutputOffAndOn()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<QObject *>("Visualis.Ui", "OutputController");
        const auto off = [&] {
            const QStringList roles = outputs->property("turnedOff").toStringList();
            return QSet<QString>(roles.cbegin(), roles.cend());
        };

        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(off(), QSet<QString>{"audience"});
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(off(), (QSet<QString>{"audience", "stage"}));
        QCOMPARE(m_live->slideIndex(), 0);

        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);

        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(off(), QSet<QString>{"stage"});
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(off().isEmpty());
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));   // not Cmd+1/Cmd+2
    }

    // #422: the Displays page in Settings says an output is off and can turn it back on.
    void displaySettingsShowAnOutputIsOff()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<QObject *>("Visualis.Ui", "OutputController");
        click(window, item(window, "outputDisplaySettings"));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QTRY_VERIFY(findItem(settings->contentItem(), "displaysPane")->isVisible());
        QQuickItem *note = findItem(settings->contentItem(), "stageOffNote");
        QQuickItem *button = findItem(settings->contentItem(), "stageOnOffButton");
        QVERIFY(note && button);
        QVERIFY(!note->isVisible());
        QCOMPARE(button->property("text").toString(), QStringLiteral("Turn Off"));

        click(window, item(window, "stageOutputToggle"));
        QTRY_VERIFY(note->isVisible());
        QCOMPARE(button->property("text").toString(), QStringLiteral("Turn On"));
        // Offscreen, the stage has no display, so nothing is showing black yet. The note
        // names no key: the output keys don't work while Settings is the active window.
        const QString noteText = note->property("text").toString();
        QVERIFY2(noteText.contains("no display yet") && !noteText.contains(u'\u2318'), qPrintable(noteText));
        auto *tip = window->findChild<QObject *>("stageOutputTip");
        QVERIFY(tip);
        QVERIFY2(tip->property("text").toString().contains("has no display yet"),
                 qPrintable(tip->property("text").toString()));

        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(outputs->property("turnedOff").toStringList().isEmpty());
        QVERIFY(!note->isVisible());
    }

    // #422: the Live Output preview keeps showing what's live, so its badge, not the preview,
    // tells the operator the audience display is off.
    void thePreviewSaysTheAudienceIsOff()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *badge = item(window, "previewDisplayBadge");
        QCOMPARE(badge->property("text").toString(), QStringLiteral("Display"));

        click(window, item(window, "stageOutputToggle"));
        QTest::qWait(50);   // nothing to wait for: the stage doesn't change the audience preview
        QCOMPARE(badge->property("text").toString(), QStringLiteral("Display"));

        click(window, item(window, "audienceOutputToggle"));
        QTRY_COMPARE(badge->property("text").toString(), QStringLiteral("Off"));
        QCOMPARE(badge->property("tone").toString(), QStringLiteral("warning"));
    }

    // #422: setting a role that isn't an output does nothing. Setting an output to the state it
    // already has changes nothing, so no change signal reaches the outputs and pills.
    void turningOffAnUnknownRoleChangesNothing()
    {
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        QSignalSpy changed(outputs, &OutputController::turnedOffChanged);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("no output .*preview"));
        outputs->toggle("preview");
        QVERIFY(outputs->turnedOff().isEmpty());
        QCOMPARE(changed.count(), 0);
    }

    void settingTheSameStateAgainSaysNothing()
    {
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        QSignalSpy changed(outputs, &OutputController::turnedOffChanged);
        outputs->setTurnedOff("stage", false);
        QCOMPARE(changed.count(), 0);
        outputs->setTurnedOff("stage", true);
        outputs->setTurnedOff("stage", true);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(outputs->turnedOff(), QStringList{"stage"});
    }

    // #422: off lasts only for the session, so a relaunch after a crash turns every output back on.
    // Nothing is saved today. This test fails if someone adds persistence later.
    void outputsAreBackOnAfterARelaunch()
    {
        loadOperatorWindow();   // so state saved from QML would count too
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        outputs->toggle("audience");
        outputs->toggle("stage");
        QCOMPARE(outputs->turnedOff().size(), 2);
        m_engine.reset();
        QVERIFY(initHarness());
        loadOperatorWindow();
        outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        QVERIFY(outputs->turnedOff().isEmpty());
    }

    // #261: an output whose chosen display can't be used says so in the banners, which offer
    // Settings → Displays: the rail no longer shows each output's status.
    void anOutputWaitingForItsDisplayShowsABanner()
    {
        QSettings().setValue("outputs/audience", "a display that isn't connected");
        const auto forget = qScopeGuard([] { QSettings().remove("outputs/audience"); });
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "outputsWaiting");
        QTRY_VERIFY(banner->isVisible());
        // Stage was never given a display: nothing to warn about.
        QCOMPARE(banner->property("text").toString(), QStringLiteral("Audience isn't showing: its display isn't connected."));

        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(findItem(banner, "outputsWaitingDisplays"), "clicked"));
        QTRY_VERIFY(settings->isVisible());
        QTRY_VERIFY(findItem(settings->contentItem(), "displaysPane")->isVisible());
    }

    void bothOutputsWaitingAreEachNamed()
    {
        QSettings().setValue("outputs/audience", "a display that isn't connected");
        QSettings().setValue("outputs/stage", "another display that isn't connected");
        const auto forget = qScopeGuard([] {
            QSettings().remove("outputs/audience");
            QSettings().remove("outputs/stage");
        });
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "outputsWaiting");
        QTRY_VERIFY(banner->isVisible());
        QCOMPARE(banner->property("text").toString(),
                 QStringLiteral("Audience isn't showing: its display isn't connected. Stage isn't showing: its display isn't connected."));
    }

    // Settings stays where the operator put it while it's up on their screen; hidden, it comes
    // back over the operator window, since a hotplug may have left it under an output.
    void settingsStaysWhereItWasPut()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        const auto bringToFront = [&] {
            QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, QString())));
        };
        const auto centred = [&] {
            return QPoint(window->x() + (window->width() - settings->width()) / 2,
                          window->y() + (window->height() - settings->height()) / 2);
        };
        bringToFront();
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(settings->position(), centred());

        const QPoint moved = centred() + QPoint(7, 9);
        settings->setPosition(moved);
        click(window, item(window, "outputDisplaySettings"));
        QTRY_VERIFY(findItem(settings->contentItem(), "displaysPane")->isVisible());
        QCOMPARE(settings->position(), moved);

        settings->close();
        QTRY_VERIFY(!settings->isVisible());
        bringToFront();
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(settings->position(), centred());
    }

    // An output that was never given a display, with none free, isn't a warning: a laptop on
    // its own has no display for the outputs.
    void noBannerWithoutAChosenDisplay()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *banner = item(window, "outputsWaiting");
        QTest::qWait(50);   // nothing to wait for: show that it doesn't appear
        QVERIFY2(!banner->isVisible(), qPrintable(banner->property("text").toString()));
    }

    // #145: dialogs opened from OutputSettings (e.g. BackgroundPicker) set dialogOpen on
    // Main so Show Mode shortcuts—including Esc—don't fire while a dialog is up.
    void outputSettingsDialogBlocksShowModeShortcuts()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *picker = window->findChild<QObject *>("backgroundPicker");
        QVERIFY(picker);

        QVERIFY(!window->property("dialogOpen").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "open"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QTRY_VERIFY(window->property("dialogOpen").toBool());

        QTest::keyClick(window, Qt::Key_Space);
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_C);
        QTest::keyClick(window, Qt::Key_B);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_live->textCleared());
        QVERIFY(!m_live->backgroundCleared());

        // Even Esc belongs to the dialog rather than clearing the live output.
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!m_live->textCleared());
        QVERIFY(!m_live->backgroundCleared());

        QVERIFY(QMetaObject::invokeMethod(picker, "close"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTRY_VERIFY(!window->property("dialogOpen").toBool());

        // Once closed, shortcuts resume immediately.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #280: a dialog built on VDialog blocks Main's output keys with no extra code, so a dialog
    // added later can't leave that code out. The test creates this one, and Main never references it.
    void anyNewDialogTakesTheKeysFromTheOutput()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "VDialog { title: 'Added later' }\n",
                          QUrl("qrc:/tst_operator/addedlater.qml"));
        std::unique_ptr<QObject> dialog(component.beginCreate(m_engine->rootContext()));
        QVERIFY2(dialog, qPrintable(component.errorString()));
        dialog->setParent(window->contentItem());
        dialog->setProperty("parent", QVariant::fromValue<QObject *>(window->contentItem()));
        component.completeCreate();

        QVERIFY(window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "open"));
        QTRY_VERIFY(!window->property("keysEnabled").toBool());

        QTest::keyClick(window, Qt::Key_Space);
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_live->textCleared());
        QVERIFY(!m_live->backgroundCleared());

        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "close"));
        QTRY_VERIFY(window->property("keysEnabled").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);

        // Destroy the dialog while it's open. The output keys must work again rather than stay blocked.
        QVERIFY(QMetaObject::invokeMethod(dialog.get(), "open"));
        QTRY_VERIFY(!window->property("keysEnabled").toBool());
        dialog.reset();
        QTRY_VERIFY(window->property("keysEnabled").toBool());
    }

    // #260: Settings… (⌘,) opens the Settings window, with a Planning Center and a Bibles tab;
    // Displays and General follow (#261).
    void settingsOpensWithPlanningCenterAndBiblesTabs()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(settings);
        QVERIFY(!settings->isVisible());

        auto *action = window->findChild<QObject *>("settingsAction");
        QVERIFY(action);
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(settings->isVisible());

        QQuickItem *tabs = item(settings, "settingsTabs");
        QCOMPARE(tabs->property("model").toStringList(), QStringList({"Planning Center", "Bibles", "Displays", "MIDI", "Mappings", "Groups", "Labels", "General", "Backup"}));
        QQuickItem *pco = findItem(settings->contentItem(), "planningCenterPane");
        QQuickItem *bibles = findItem(settings->contentItem(), "biblesPane");
        QVERIFY(pco && bibles);
        QVERIFY(pco->isVisible());
        QVERIFY(!bibles->isVisible());
        // The settings themselves, not a button that opens them.
        QVERIFY(findItem(pco, "pcoAppId"));
        // Picking the Bibles tab shows its page.
        QVERIFY(QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 1)));
        QTRY_VERIFY(bibles->isVisible());
        QVERIFY(!pco->isVisible());
        QVERIFY(findItem(bibles, "defaultTranslationChoice"));

        // Opening and closing it leaves the output alone (plan 5.2).
        settings->close();
        QTRY_VERIFY(!settings->isVisible());
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(m_live->hasSlide());
    }

    // #261: what's set up once per room is in Settings; the rail keeps what's used in a service.
    void displaysAndStillScalingAreInSettingsNotTheRail()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        for (const char *name : {"audienceDisplayChoice", "stageDisplayChoice", "stageTemplateChoice", "backgroundFillMode"})
            QVERIFY2(!findItem(window->contentItem(), name), name);
        for (const char *name : {"chooseBackground", "templatesButton"})
            QVERIFY2(findItem(window->contentItem(), name), name);

        QQuickItem *displays = findItem(settings->contentItem(), "displaysPane");
        QQuickItem *general = findItem(settings->contentItem(), "generalPane");
        QVERIFY(displays && general);
        for (const char *name : {"audienceDisplayChoice", "stageDisplayChoice", "stageTemplateChoice"})
            QVERIFY2(findItem(displays, name), name);
        QVERIFY(findItem(general, "backgroundFillMode"));
    }

    // The MIDI pane in Settings lists the MIDI inputs (#380), and ticking one makes Visualis
    // listen to it. Its cue log (#383) lists each message with what it did.
    void settingsMidiPicksAnInput()
    {
        FakeMidiBackend *backend = nullptr;
        MidiInputs::setQmlBackendFactory([&backend] {
            auto fake = std::make_unique<FakeMidiBackend>(QList<MidiInputInfo>{{"virtual", "Visualis", true}, {"source:USB MIDI", "USB MIDI", false}});
            backend = fake.get();
            return fake;
        });
        const auto restore = qScopeGuard([] { MidiInputs::setQmlBackendFactory(nullptr); });
        QQuickWindow *window = liveOperatorWindow();
        auto *midi = m_engine->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs");
        QVERIFY(midi);
        midi->start();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "MIDI")));
        QQuickItem *pane = findItem(settings->contentItem(), "midiPane");
        QVERIFY(pane);
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(settings));

        QQuickItem *usb = findItem(pane, "midiInput:source:USB MIDI");
        QVERIFY(usb);
        QVERIFY(!usb->property("checked").toBool());
        QTRY_VERIFY(usb->height() > 0);
        click(settings, usb);
        QTRY_VERIFY(midi->inputs().at(1).chosen);
        QTRY_VERIFY(findItem(pane, "midiInput:source:USB MIDI")->property("checked").toBool());

        // Pressing Space on a focused box toggles it and leaves the focus there, so the next Tab
        // or Space starts from that box.
        QQuickItem *box = findItem(pane, "midiInput:source:USB MIDI");
        box->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(box->hasActiveFocus());
        QTest::keyClick(settings, Qt::Key_Space);
        QTRY_VERIFY(!midi->inputs().at(1).chosen);
        QQuickItem *focused = settings->activeFocusItem();
        QVERIFY(focused);
        QCOMPARE(focused->objectName(), "midiInput:source:USB MIDI");
        QVERIFY(!focused->property("checked").toBool());

        visualis::MidiMessage note;
        note.data1 = 64;
        note.data2 = 100;
        backend->send("virtual", note);
        QQuickItem *result = nullptr;
        QTRY_VERIFY((result = findItem(pane, "midiCueResult")));
        QCOMPARE(result->property("text").toString(), "Unmapped");
    }

    // The MIDI light (#383) in the toolbar flashes when a message arrives. Clicking it turns MIDI
    // off and on (#384). When MIDI is off, the light is amber and says "MIDI Off".
    void theMidiLightFlashesAndTurnsMidiOff()
    {
        FakeMidiBackend *backend = nullptr;
        MidiInputs::setQmlBackendFactory([&backend] {
            auto fake = std::make_unique<FakeMidiBackend>(QList<MidiInputInfo>{{"virtual", "Visualis", true}});
            backend = fake.get();
            return fake;
        });
        const auto restore = qScopeGuard([] { MidiInputs::setQmlBackendFactory(nullptr); });
        QQuickWindow *window = liveOperatorWindow();
        m_engine->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs")->start();
        QVERIFY(backend);
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QColor success = theme->property("success").value<QColor>();
        QQuickItem *dot = item(window, "midiActivityLightDot");
        QVERIFY(dot->property("color").value<QColor>() != success);

        visualis::MidiMessage note;
        note.data1 = 64;
        note.data2 = 100;
        backend->send("virtual", note);
        QCOMPARE(dot->property("color").value<QColor>(), success);

        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        const auto turnOn = qScopeGuard([mappings] { mappings->setMidiEnabled(true); });   // saved per computer
        QQuickItem *light = item(window, "midiActivityLight");
        click(window, light);
        QVERIFY(!mappings->midiEnabled());
        QCOMPARE(light->property("text").toString(), "MIDI Off");
        QCOMPARE(dot->property("color").value<QColor>(), theme->property("warning").value<QColor>());
        click(window, light);
        QVERIFY(mappings->midiEnabled());
        QCOMPARE(light->property("text").toString(), "MIDI");
    }

    // When CoreMIDI fails to start, the MIDI light stays in the toolbar as a warning, so the
    // operator sees that cues can't arrive. Where there's no MIDI backend at all it's hidden.
    void theMidiLightWarnsWhenMidiCantStart()
    {
        MidiInputs::setQmlBackendFactory([] {
            auto fake = std::make_unique<FakeMidiBackend>();
            fake->setUnavailable("MIDI couldn't start (CoreMIDI error -50). Restart Visualis to try again.");
            return fake;
        });
        const auto restore = qScopeGuard([] { MidiInputs::setQmlBackendFactory(nullptr); });
        QQuickWindow *window = liveOperatorWindow();
        m_engine->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs")->start();
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QQuickItem *light = item(window, "midiActivityLight");
        QVERIFY(light->isVisible());
        QCOMPARE(item(window, "midiActivityLightDot")->property("color").value<QColor>(),
                 theme->property("warning").value<QColor>());
    }

    // #381: File > Key Mappings… opens Settings at the Mappings pane. There a key row takes the
    // next key pressed, and the buttons and the profile choice reach InputMappings.
    void keyMappingsEditsTheProfileInUse()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
        QTRY_VERIFY(settings->isVisible());
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QVERIFY(pane);
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(settings));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *stack = pane->parentItem();
        QTRY_VERIFY(stack->mapToScene(QPointF(0, stack->height())).y() <= settings->height());

        // The first row is Right. Click it, then press N. A modifier pressed alone waits for the key.
        QQuickItem *key = findItem(pane, "mappingKey0");
        QVERIFY(key);
        QCOMPARE(key->property("text").toString(), "Right");
        click(settings, key);
        QCOMPARE(key->property("text").toString(), "Press a key…");
        QTest::keyClick(settings, Qt::Key_Shift);
        QTest::keyClick(settings, Qt::Key_N);
        QCOMPARE(mappings->activeProfile().mappings[0].key, "N");
        QCOMPARE(key->property("text").toString(), "N");
        // The keys pressed after that type nothing and change nothing.
        QTest::keyClick(settings, Qt::Key_M);
        QCOMPARE(mappings->activeProfile().mappings[0].key, "N");

        const int before = mappings->rowCount();
        click(settings, findItem(pane, "addMidiMapping"));
        QCOMPARE(mappings->rowCount(), before + 1);
        QVERIFY(mappings->activeProfile().mappings.last().isMidi());

        click(settings, findItem(pane, "addMappingProfile"));
        QCOMPARE(mappings->profileNames().size(), 2);
        QCOMPARE(findItem(pane, "mappingProfileChoice")->property("currentIndex").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "mappingProfileChoice"), "activated", Q_ARG(int, 0)));
        QCOMPARE(mappings->activeIndex(), 0);

        click(settings, findItem(pane, "duplicateMappingProfile"));
        QCOMPARE(mappings->profileNames().last(), "Default Copy");
        QCOMPARE(mappings->activeIndex(), 2);
        auto *rename = pane->findChild<QObject *>("renameProfileDialog");
        click(settings, findItem(pane, "renameMappingProfile"));
        QTRY_VERIFY(rename->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(rename, "chosen", Q_ARG(QString, "Rehearsal"), Q_ARG(QString, QString())));
        QCOMPARE(mappings->profileNames().last(), "Rehearsal");
        QVERIFY(QMetaObject::invokeMethod(rename, "reject"));
        auto *remove = pane->findChild<QObject *>("deleteProfileDialog");
        click(settings, findItem(pane, "deleteMappingProfile"));
        QTRY_VERIFY(remove->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(remove, "accept"));
        QCOMPARE(mappings->profileNames(), (QStringList{"Default", "New Profile"}));
        settings->close();
    }

    // Delete in Settings removes the mapping row that was clicked, on its blank space or on its key
    // (#557).
    void theDeleteKeyRemovesTheMappingClicked()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *stack = pane->parentItem();
        QTRY_VERIFY(stack->mapToScene(QPointF(0, stack->height())).y() <= settings->height());
        const auto keyOf = [&](int row) { return mappings->activeProfile().mappings.value(row).key; };
        const int rows = mappings->rowCount();
        const QString second = keyOf(1);
        const QString third = keyOf(2);
        const auto firstKeyAt = [&] { return findItem(pane, "mappingKey0")->mapToScene(QPointF()); };
        const QPointF top = firstKeyAt();

        QQuickItem *row = findItem(pane, "mappingRow1");
        QVERIFY(row);
        QTest::mouseClick(settings, Qt::LeftButton, {}, row->mapToScene(QPointF(3, row->height() / 2)).toPoint());
        QTest::keyClick(settings, Qt::Key_Delete);
        QCOMPARE(mappings->rowCount(), rows - 1);
        QCOMPARE(keyOf(1), third);
        QVERIFY(second != third);
        QTest::keyClick(settings, Qt::Key_Delete);
        QCOMPARE(mappings->rowCount(), rows - 1);

        // The key button is waiting for a key, and Delete can't be that key.
        click(settings, findItem(pane, "mappingKey0"));
        QTest::keyClick(settings, Qt::Key_Backspace);
        QCOMPARE(mappings->rowCount(), rows - 2);
        QCOMPARE(keyOf(0), third);
        // The rows move up when the list is next laid out. Until then a click can hit the wrong one.
        QTRY_VERIFY(!findItem(pane, "mappingRow-1") && firstKeyAt() == top);

        // Once it has its key, Backspace to correct that key must not remove the mapping.
        click(settings, findItem(pane, "mappingKey0"));
        QTest::keyClick(settings, Qt::Key_J);
        QCOMPARE(keyOf(0), QStringLiteral("J"));
        QTest::keyClick(settings, Qt::Key_Backspace);
        QCOMPARE(mappings->rowCount(), rows - 2);
        settings->close();
    }

    // #381: each control on a mapping row reaches InputMappings. InputMappings' own tests cover
    // what each edit does.
    void mappingRowControlsEditTheirRow()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(settings));
        QQuickItem *stack = pane->parentItem();
        QTRY_VERIFY(stack->mapToScene(QPointF(0, stack->height())).y() <= settings->height());
        const auto row = [&](int r) { return mappings->activeProfile().mappings.value(r); };
        const auto control = [&](const QString &name, int r) { return findItem(pane, name + QString::number(r)); };
        const auto activate = [&](const QString &name, int r, int index) {
            QVERIFY(QMetaObject::invokeMethod(control(name, r), "activated", Q_ARG(int, index)));
        };

        click(settings, findItem(pane, "addKeyMapping"));
        const int key = mappings->rowCount() - 1;
        QVERIFY(!row(key).isMidi());
        QTRY_VERIFY(control("mappingCommand", key));
        activate("mappingCommand", key, int(commandNames().indexOf("goto_slide")));
        QCOMPARE(row(key).command, "goto_slide");
        QVERIFY(QMetaObject::invokeMethod(control("mappingArgument", key), "valueEdited", Q_ARG(double, 3)));
        QCOMPARE(row(key).argument, QVariant(2));   // shown counting from 1
        activate("mappingCommand", key, int(commandNames().indexOf("goto_group")));
        QQuickItem *group = control("mappingGroupKey", key);
        group->setProperty("text", "c");
        QVERIFY(QMetaObject::invokeMethod(group, "editingFinished"));
        QCOMPARE(row(key).argument, QVariant("C"));

        click(settings, findItem(pane, "addMidiMapping"));
        const int midi = mappings->rowCount() - 1;
        QTRY_VERIFY(control("mappingSource", midi));
        activate("mappingChannel", midi, 3);
        QCOMPARE(row(midi).channel, 3);
        QVERIFY(QMetaObject::invokeMethod(control("mappingNumber", midi), "valueEdited", Q_ARG(double, 70)));
        QCOMPARE(row(midi).number, 70);
        activate("mappingCommand", midi, int(commandNames().indexOf("goto_item")));
        QCOMPARE(row(midi).command, "goto_item");
        activate("mappingPass", midi, 2);
        QCOMPARE(row(midi).pass, Mapping::Pass::ItemAndSlide);
        activate("mappingCountFrom", midi, 1);
        QCOMPARE(row(midi).countFrom, 1);
        activate("mappingSource", midi, 2);
        QCOMPARE(row(midi).source, Mapping::Source::ControlChange);

        QVERIFY(QMetaObject::invokeMethod(control("mappingRemove", midi), "clicked"));
        QCOMPARE(mappings->rowCount(), midi);
        settings->close();
    }

    // A slide's hot key row (#532) names its slide and has no number to edit, since the slide's
    // menu in Show sets it.
    void aSlideHotKeyRowNamesItsSlide()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(mappings->setSlideHotKey(m_live->songId(), m_live->slideKey(), "1"));
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        const QString r = QString::number(mappings->rowCount() - 1);
        QQuickItem *slide = nullptr;
        QTRY_VERIFY((slide = findItem(pane, "mappingSlide" + r)));
        QTRY_VERIFY(slide->isVisible());
        QVERIFY(slide->property("text").toString().startsWith("Amazing Grace: "));
        QVERIFY(!findItem(pane, "mappingArgument" + r)->isVisible());
        QCOMPARE(findItem(pane, "mappingKey" + r)->property("text").toString(), "1");
        QQuickItem *command = findItem(pane, "mappingCommand" + r);
        QCOMPARE(command->property("currentText").toString(), "Go to Song Slide");
        QCOMPARE(command->property("count").toInt(), commandNames().size());

        // Other rows don't offer Go to Song Slide either, since Settings can't pick a slide.
        click(settings, findItem(pane, "addKeyMapping"));
        const QString added = QString::number(mappings->rowCount() - 1);
        QQuickItem *other = nullptr;
        QTRY_VERIFY((other = findItem(pane, "mappingCommand" + added)));
        QCOMPARE(other->property("count").toInt(), commandNames().size() - 1);
        QCOMPARE(other->property("currentText").toString(), "Next Slide");
        settings->close();
    }

    // #610. The pane says that the keys it shows are the defaults, and why an edit is refused.
    void theMappingsPaneSaysWhenTheProfilesCantBeRead()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        QQuickItem *problem = findItem(pane, "mappingReadProblem");
        QVERIFY(problem && !problem->isVisible());

        QVERIFY(m_songs->library()->setSetting("input_mappings", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        mappings->reload();
        QTRY_VERIFY(problem->isVisible());
        QVERIFY2(problem->property("text").toString().contains("default keys, not yours"), qPrintable(problem->property("text").toString()));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "addKeyMapping"), "clicked"));
        QVERIFY(findItem(pane, "mappingReport")->property("text").toString().contains("can't be changed"));
        QCOMPARE(m_songs->library()->setting("input_mappings"), "{oops");
    }

    // #610. A retry can replace the default rows with the operator's own while a dialog is open or a field has
    // the focus. The edit was meant for the old rows, so it isn't made to the new ones.
    void anEditIsDroppedWhenTheMappingsAreReplaced()
    {
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        while (mappings->rowCount() > 0)
            QVERIFY(mappings->removeRow(0));
        for (int row = 0; row < 3; ++row)
            QVERIFY(mappings->setRow(mappings->addMidiRow(), {{"command", "goto_slide"}, {"argument", 4 + row}}));
        const MappingProfiles own = mappings->profiles();
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowActive(settings));

        QPointer<QQuickItem> number;
        QTRY_VERIFY((number = findItem(pane, "mappingNumber0")));
        QQuickItem *input = findItem(number, "valueInput");
        input->forceActiveFocus();
        QTRY_VERIFY(input->hasActiveFocus());
        for (int i = 0; i < 2; ++i)
            QTest::keyClick(settings, Qt::Key_9);
        QCOMPARE(input->property("text").toString(), "99");
        auto *rename = pane->findChild<QObject *>("renameProfileDialog");
        mappings->reload();   // the rows are replaced, as when a retry brings them back
        QTRY_VERIFY(!number);
        QCOMPARE(mappings->profiles(), own);
        QCOMPARE(mappings->report(), QString());

        for (QObject *dialog : {rename, pane->findChild<QObject *>("deleteProfileDialog"),
                                pane->findChild<QObject *>("mappingBackgroundPicker")}) {
            QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
            QTRY_VERIFY(dialog->property("opened").toBool());
            mappings->reload();
            QTRY_VERIFY(!dialog->property("visible").toBool());
        }
        QCOMPARE(mappings->profiles(), own);

        // The new rows take edits.
        QTRY_VERIFY((number = findItem(pane, "mappingNumber0")));
        QVERIFY(QMetaObject::invokeMethod(number, "valueEdited", Q_ARG(double, 99)));
        QCOMPARE(mappings->activeProfile().mappings[0].number, 99);
    }

    // #382: Learn on a MIDI row calls InputMappings::learn, and the next cue fills in the row.
    // A second click, Escape, another tab or closing Settings ends learn mode.
    void learnFillsAMidiRowFromTheNextCue()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(settings));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *stack = pane->parentItem();
        QTRY_VERIFY(stack->mapToScene(QPointF(0, stack->height())).y() <= settings->height());

        click(settings, findItem(pane, "addMidiMapping"));
        const int row = mappings->rowCount() - 1;
        QQuickItem *learn = nullptr;
        QTRY_VERIFY((learn = findItem(pane, "mappingLearn" + QString::number(row))));
        QTRY_VERIFY(learn->isVisible());
        click(settings, learn);
        QCOMPARE(mappings->learningRow(), row);
        // While learn mode waits, the pane shows a hint, and an edit refused meanwhile still shows its reason.
        QQuickItem *report = findItem(pane, "mappingReport");
        QVERIFY(report->isVisible());
        QVERIFY(report->property("text").toString().contains("Send the cue"));
        QVERIFY(!mappings->setRow(0, {{"key", mappings->activeProfile().mappings[1].key}}));
        QVERIFY(report->isVisible());
        QVERIFY2(report->property("text").toString().contains("already"), qPrintable(report->property("text").toString()));
        QCOMPARE(mappings->learningRow(), row);
        visualis::MidiMessage cue;
        cue.kind = visualis::MidiMessage::Kind::ProgramChange;
        cue.channel = 6;
        cue.data1 = 21;
        mappings->handleMidi(cue);
        QCOMPARE(mappings->activeProfile().mappings[row].source, Mapping::Source::ProgramChange);
        QCOMPARE(mappings->learningRow(), -1);

        click(settings, learn);
        QCOMPARE(mappings->learningRow(), row);
        click(settings, learn);
        QCOMPARE(mappings->learningRow(), -1);

        click(settings, learn);
        QTest::keyClick(settings, Qt::Key_Escape);
        QCOMPARE(mappings->learningRow(), -1);
        QVERIFY(settings->isVisible());   // Escape ended learn mode only

        click(settings, learn);
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "MIDI")));
        QTRY_COMPARE(mappings->learningRow(), -1);

        // Going back to the operator window ends it, so a Learn left behind it can't take a live cue.
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QTRY_VERIFY(learn->isVisible());
        click(settings, learn);
        QCOMPARE(mappings->learningRow(), row);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_COMPARE(mappings->learningRow(), -1);
        QVERIFY(settings->isVisible());
        settings->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(settings));

        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QTRY_VERIFY(learn->isVisible());
        click(settings, learn);
        QCOMPARE(mappings->learningRow(), row);
        settings->close();
        QTRY_COMPARE(mappings->learningRow(), -1);
    }

    // #610. The pane says that the groups it shows are the built-in ones, and why an edit is refused.
    void theGroupsPaneSaysWhenTheListCantBeRead()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Groups")));
        QQuickItem *pane = findItem(settings->contentItem(), "groupsPane");
        QTRY_VERIFY(pane->isVisible());
        QQuickItem *problem = findItem(pane, "groupListReadProblem");
        QVERIFY(problem && !problem->isVisible());

        QVERIFY(m_songs->library()->setSetting("group_list", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read"));
        m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary")->reload();
        QTRY_VERIFY(problem->isVisible());
        QVERIFY(problem->property("text").toString().contains("built-in groups, not yours"));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "addGroupPreset"), "clicked"));
        QVERIFY(findItem(pane, "groupListReport")->property("text").toString().contains("can't be changed"));
        QCOMPARE(m_songs->library()->setting("group_list"), "{oops");
    }

    // #612. "Start Over…" shows only for a damaged list. It asks first, and Return cancels.
    void startOverReplacesADamagedList_data()
    {
        QTest::addColumn<QString>("tab");
        QTest::addColumn<QString>("paneName");
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("replaced");
        QTest::newRow("mappings") << "Mappings" << "mappingsPane" << "input_mappings" << "all mapping profiles";
        QTest::newRow("groups") << "Groups" << "groupsPane" << "group_list" << "the whole group list";
    }
    void startOverReplacesADamagedList()
    {
        QFETCH(QString, tab);
        QFETCH(QString, paneName);
        QFETCH(QString, key);
        QFETCH(QString, replaced);
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, tab)));
        QQuickItem *pane = findItem(settings->contentItem(), paneName);
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *button = findItem(pane, "startOver");
        QVERIFY(button && !button->isVisible());
        const auto reload = [&] {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
            key == "group_list" ? groups->reload() : mappings->reload();
        };

        UnreadableTable settingTable(m_songs->library()->database(), "setting");
        QVERIFY(settingTable.hide());
        reload();   // a failed read
        QVERIFY(!button->isVisible());
        QVERIFY(settingTable.restore());
        QVERIFY(m_songs->library()->setSetting(key, "{oops").ok());
        reload();
        QTRY_VERIFY(button->isVisible());
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        const auto snapshot = [&](const QString &name) {
            if (dir.isEmpty())
                return;
            QTest::qWait(300);
            settings->grabWindow().save(dir + "/start-over-" + name + "-" + QTest::currentDataTag() + ".png");
        };
        snapshot("pane");

        auto *dialog = pane->findChild<QObject *>("startOverDialog");
        settings->grabWindow();   // lays out the callout, so that the click finds the button
        click(settings, button);
        QTRY_VERIFY(dialog->property("opened").toBool());
        const QString message = dialog->property("message").toString();
        QVERIFY2(message.contains(replaced) && message.contains("backup"), qPrintable(message));
        snapshot("dialog");
        QTest::keyClick(settings, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(m_songs->library()->setting(key), "{oops");

        click(settings, button);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!button->isVisible());
        QVERIFY(m_songs->library()->setting(key) != "{oops");
        QVERIFY(key == "group_list" ? groups->remove(0) : mappings->removeRow(0));
    }

    // #614. A dialog left open in Settings doesn't block the output keys once the operator is back in the
    // operator window. The app cancels its own dialogs, and nothing they ask about happens. The system's
    // folder picker stays open, and the output keys still work.
    void aDialogLeftOpenInSettingsDoesntStopTheKeys_data()
    {
        QTest::addColumn<QString>("tab");
        QTest::addColumn<QString>("paneName");
        QTest::addColumn<QString>("button");
        QTest::addColumn<QString>("dialogName");
        QTest::addColumn<bool>("closes");
        QTest::newRow("question") << "Mappings" << "mappingsPane" << "deleteMappingProfile" << "deleteProfileDialog" << true;
        QTest::newRow("name") << "Mappings" << "mappingsPane" << "renameMappingProfile" << "renameProfileDialog" << true;
        QTest::newRow("start over") << "Groups" << "groupsPane" << "startOver" << "startOverDialog" << true;
        QTest::newRow("background picker") << "General" << "generalPane" << "chooseLogo" << "logoPicker" << true;
        QTest::newRow("folder picker") << "General" << "generalPane" << "addSearchFolder" << "searchFolderDialog" << false;
    }
    void aDialogLeftOpenInSettingsDoesntStopTheKeys()
    {
        QFETCH(QString, tab);
        QFETCH(QString, paneName);
        QFETCH(QString, button);
        QFETCH(QString, dialogName);
        QFETCH(bool, closes);
        QQuickWindow *window = serviceOperatorWindow();
        auto *mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        mappings->addProfile();   // the last profile can't be deleted
        const QStringList profiles = mappings->profileNames();
        // Start Over shows only for a damaged list.
        QVERIFY(m_songs->library()->setSetting("group_list", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary")->reload();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, tab)));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *pane = findItem(settings->contentItem(), paneName);
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, button), "clicked"));
        auto *dialog = pane->findChild<QObject *>(dialogName);
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());

        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(liveKeysWork(window));
        QCOMPARE(dialog->property("visible").toBool(), !closes);
        QCOMPARE(mappings->profileNames(), profiles);
        QCOMPARE(m_songs->library()->setting("group_list"), "{oops");
    }

    // #614. Going back to the operator window cancels the restore question.
    void theRestoreQuestionDoesntStopTheKeys()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QTemporaryDir folder;
        const QString path = backUpTo(folder.path());
        auto *restore = m_engine->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *dialog = settings->findChild<QObject *>("restoreConfirm");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Backup")));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QVERIFY(restore->inspect(path));
        QTRY_VERIFY(dialog->property("visible").toBool());

        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(liveKeysWork(window));
        QVERIFY(!dialog->property("visible").toBool());
        QCOMPARE(restore->confirmation(), QString());
        QVERIFY(!restore->running());
    }

    // #614. If the operator leaves the Backup tab before the pane has read the backup, the pane doesn't ask.
    // It says that nothing was restored.
    void aBackupReadAfterTheOperatorLeftIsntAskedAbout_data()
    {
        QTest::addColumn<QString>("tab");
        QTest::addColumn<bool>("goBack");
        QTest::newRow("another tab") << "Groups" << false;
        QTest::newRow("another window") << "Backup" << true;
    }
    void aBackupReadAfterTheOperatorLeftIsntAskedAbout()
    {
        QFETCH(QString, tab);
        QFETCH(bool, goBack);
        QQuickWindow *window = serviceOperatorWindow();
        QTemporaryDir folder;
        const QString path = backUpTo(folder.path());
        auto *restore = m_engine->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, tab)));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        if (goBack) {
            window->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(window));
        }
        QVERIFY(restore->inspect(path));
        QTRY_VERIFY(!restore->running());

        QVERIFY(!settings->findChild<QObject *>("restoreConfirm")->property("visible").toBool());
        QVERIFY(!dialogOpen(window));
        QCOMPARE(restore->confirmation(), QString());
        const QString report = findItem(settings->contentItem(), "restoreReport")->property("text").toString();
        QVERIFY2(report.contains("Nothing was restored"), qPrintable(report));
    }

    // #610. The church's own list replaces the built-in one while the color dialog is open or a field has the
    // focus. The edit was meant for the built-in list, so it isn't made to the church's own.
    void anEditOfTheBuiltInGroupsIsntMadeToTheChurchsOwn()
    {
        auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(groups->remove(0));
        const GroupList own = groups->groups();
        QSqlDatabase db = m_songs->library()->database();
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Groups")));
        QQuickItem *pane = findItem(settings->contentItem(), "groupsPane");
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(QTest::qWaitForWindowActive(settings));
        const auto standIn = [&] {
            UnreadableTable settingTable(db, "setting");
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("group list couldn't be read"));
            const bool hidden = settingTable.hide();
            groups->reload();
            return hidden && settingTable.restore() && groups->groups() == builtInGroups();
        };

        for (const auto &[name, typed] : {std::pair("groupPresetName0", "Typed"), std::pair("groupPresetKey0", "Q")}) {
            QVERIFY(standIn());
            QPointer<QQuickItem> field;
            QTRY_VERIFY((field = findItem(pane, name)) && field->isVisible());
            field->forceActiveFocus();
            QTRY_VERIFY(field->hasActiveFocus());
            QVERIFY(QMetaObject::invokeMethod(field, "selectAll"));
            for (const char *c = typed; *c; ++c)
                QTest::keyClick(settings, *c);
            QCOMPARE(field->property("text").toString(), typed);
            groups->reload();
            QTRY_VERIFY(!field);
            QCOMPARE(groups->groups(), own);
            QCOMPARE(groups->report(), QString());
        }

        QVERIFY(standIn());
        auto *dialog = pane->findChild<QObject *>("groupColorDialog");
        QQuickItem *swatch = nullptr;
        QTRY_VERIFY((swatch = findItem(pane, "groupPresetColor0")));
        QVERIFY(QMetaObject::invokeMethod(swatch, "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        groups->reload();
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(groups->groups(), own);
    }

    // The Groups pane in Settings edits the name, color, and hot key of each group in the
    // church's group list (#429).
    void settingsGroupsEditsTheGroupList()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Groups")));
        QQuickItem *pane = findItem(settings->contentItem(), "groupsPane");
        QVERIFY(pane);
        QTRY_VERIFY(pane->isVisible());
        // Until the window is exposed, its content is laid out at implicit sizes taller than the
        // window, so a click on Add Group would land outside it.
        QVERIFY(QTest::qWaitForWindowExposed(settings));
        QQuickItem *stack = pane->parentItem();
        QTRY_VERIFY(stack->mapToScene(QPointF(0, stack->height())).y() <= settings->height());

        QQuickItem *name = findItem(pane, "groupPresetName0");
        QQuickItem *key = findItem(pane, "groupPresetKey0");
        QVERIFY(name && key);
        QCOMPARE(name->property("text").toString(), "Verse");
        QCOMPARE(key->property("text").toString(), "V");
        name->setProperty("text", "Strophe");
        QVERIFY(QMetaObject::invokeMethod(name, "editingFinished"));
        QCOMPARE(groups->groups().first().name, "Strophe");
        // The row's fields stay, so pressing Tab from the name to the key keeps the key field.
        QCOMPARE(findItem(pane, "groupPresetKey0"), key);
        key->setProperty("text", "s");
        QVERIFY(QMetaObject::invokeMethod(key, "editingFinished"));
        QCOMPARE(groups->groups().first().hotKey, "S");
        // The fields show what was saved, also after an edit that changes nothing.
        key->setProperty("text", "s");
        QVERIFY(QMetaObject::invokeMethod(key, "editingFinished"));
        QCOMPARE(key->property("text").toString(), "S");
        name->setProperty("text", " Strophe ");
        QVERIFY(QMetaObject::invokeMethod(name, "editingFinished"));
        QCOMPARE(name->property("text").toString(), "Strophe");

        // A refused edit restores the field and shows the reason.
        name = findItem(pane, "groupPresetName0");
        name->setProperty("text", "Chorus");
        QVERIFY(QMetaObject::invokeMethod(name, "editingFinished"));
        QCOMPARE(name->property("text").toString(), "Strophe");
        QVERIFY(findItem(pane, "groupListReport")->property("text").toString().contains("Chorus"));

        // OK on the color dialog of an entry with no color, without choosing one, keeps no color.
        QVERIFY(groups->setColor(0, ""));
        auto *dialog = pane->findChild<QObject *>("groupColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "groupPresetColor0"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(groups->groups().first().color, "");
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "groupPresetColor0"), "clicked"));
        dialog->setProperty("selectedColor", QColor("#336699"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(groups->groups().first().color, "#336699");

        const int before = int(groups->groups().size());
        click(settings, findItem(pane, "addGroupPreset"));
        QCOMPARE(groups->groups().size(), before + 1);
        QTRY_VERIFY(findItem(pane, "groupPresetRemove" + QString::number(before)));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "groupPresetRemove" + QString::number(before)), "clicked"));
        QCOMPARE(groups->groups().size(), before);
        settings->close();
    }

    // A color dialog left open on the Groups page closes when another library opens, so OK can't color a
    // group in that library (#405).
    void settingsGroupsCancelsItsColorDialogWhenAnotherLibraryOpens()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Groups")));
        QVERIFY(QTest::qWaitForWindowActive(settings));   // the operator window becoming active also cancels it
        QQuickItem *pane = findItem(settings->contentItem(), "groupsPane");
        QTRY_VERIFY(findItem(pane, "groupPresetColor0"));
        auto *dialog = pane->findChild<QObject *>("groupColorDialog");
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "groupPresetColor0"), "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        settings->close();
    }

    // The Labels pane in Settings edits the list of slide labels (#405). tst_slidelabels covers the edits.
    void settingsLabelsEditsTheSlideLabels()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *labels = m_engine->singletonInstance<SlideLabels *>("Visualis.Ui", "SlideLabels");
        const auto names = [labels] {
            QStringList out;
            for (const SlideLabel &label : labels->labels())
                out << label.name;
            return out;
        };
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Labels")));
        QQuickItem *pane = findItem(settings->contentItem(), "slideLabelsPane");
        QVERIFY(pane);
        QTRY_VERIFY(pane->isVisible());
        QTRY_VERIFY(findItem(pane, "slideLabelName3"));

        QQuickItem *name = findItem(pane, "slideLabelName2");
        QQuickItem *next = findItem(pane, "slideLabelName3");
        name->setProperty("text", "Again");
        QVERIFY(QMetaObject::invokeMethod(name, "editingFinished"));
        QCOMPARE(names(), (QStringList{"Blank Slide", "Instrumental", "Again", "Spoken Word"}));
        QCOMPARE(findItem(pane, "slideLabelName3"), next);   // so Tab keeps the field it moved to
        // When a name is refused, the field shows the old name again and the pane shows the reason.
        name->setProperty("text", "Spoken Word");
        QVERIFY(QMetaObject::invokeMethod(name, "editingFinished"));
        QCOMPARE(name->property("text").toString(), "Again");
        QVERIFY(findItem(pane, "slideLabelListReport")->property("text").toString().contains("Spoken Word"));

        // Clicking OK in the color dialog without choosing a color leaves a label without a color.
        auto *dialog = pane->findChild<QObject *>("slideLabelColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelColor0"), "clicked"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(labels->labels().first().color, "");
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelColor0"), "clicked"));
        dialog->setProperty("selectedColor", QColor("#336699"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(labels->labels().first().color, "#336699");
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelClearColor0"), "clicked"));
        QCOMPARE(labels->labels().first().color, "");

        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelDown0"), "clicked"));
        QCOMPARE(names(), (QStringList{"Instrumental", "Blank Slide", "Again", "Spoken Word"}));
        QTRY_VERIFY(findItem(pane, "slideLabelUp1"));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelUp1"), "clicked"));
        QCOMPARE(names(), (QStringList{"Blank Slide", "Instrumental", "Again", "Spoken Word"}));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "addSlideLabel"), "clicked"));
        QCOMPARE(names().last(), "New Label");
        QTRY_VERIFY(findItem(pane, "slideLabelRemove4"));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelRemove4"), "clicked"));
        QCOMPARE(names().size(), 4);
        settings->close();
    }

    // Clicking a row's trash button leaves the focus in its name field (#405). The row must go without
    // reporting the name that was being typed as a change to a label that isn't in the list.
    void settingsDeletesARowWhileItsNameIsTyped_data()
    {
        QTest::addColumn<QString>("page");
        QTest::addColumn<QString>("pane");
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("trash");
        QTest::addColumn<QString>("report");
        QTest::addColumn<QString>("typed");
        for (const QString typed : {"Solo", "", "Instrumental"}) {
            QTest::addRow("label '%s'", qPrintable(typed)) << "Labels" << "slideLabelsPane" << "slideLabelName2"
                << "slideLabelRemove2" << "slideLabelListReport" << typed;
        }
        for (const QString typed : {"Strophe", "", "Verse"}) {
            QTest::addRow("group '%s'", qPrintable(typed)) << "Groups" << "groupsPane" << "groupPresetName2"
                << "groupPresetRemove2" << "groupListReport" << typed;
        }
    }

    void settingsDeletesARowWhileItsNameIsTyped()
    {
        QFETCH(QString, page);
        QFETCH(QString, pane);
        QFETCH(QString, field);
        QFETCH(QString, trash);
        QFETCH(QString, report);
        QFETCH(QString, typed);
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, page)));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *paneItem = findItem(settings->contentItem(), pane);
        QTRY_VERIFY(findItem(paneItem, trash));
        QQuickItem *stack = paneItem->parentItem();
        QTRY_VERIFY(stack->mapToScene(QPointF(0, stack->height())).y() <= settings->height());

        const auto *labels = m_engine->singletonInstance<SlideLabels *>("Visualis.Ui", "SlideLabels");
        const auto *groups = m_engine->singletonInstance<GroupLibrary *>("Visualis.Ui", "GroupLibrary");
        const auto count = [&] { return page == "Labels" ? labels->labels().size() : groups->groups().size(); };
        const qsizetype rows = count();
        QQuickItem *name = findItem(paneItem, field);
        click(settings, name);
        QTRY_VERIFY(name->hasActiveFocus());
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        if (typed.isEmpty())
            QTest::keyClick(settings, Qt::Key_Backspace);
        for (const QChar ch : typed)
            QTest::keyClick(settings, ch.toLatin1());
        QCOMPARE(name->property("text").toString(), typed);
        click(settings, findItem(paneItem, trash));

        QTRY_COMPARE(count(), rows - 1);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);   // the removed row goes
        QCOMPARE(findItem(paneItem, report)->property("text").toString(), "");
        settings->close();
    }

    // Two libraries share the built-in labels' ids, so the page keeps their rows when another library opens.
    // Each field must then show that library's name, and never save the first library's name into it (#405).
    void settingsLabelsFollowTheOpenLibrary()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *labels = m_engine->singletonInstance<SlideLabels *>("Visualis.Ui", "SlideLabels");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Labels")));
        QVERIFY(QTest::qWaitForWindowActive(settings));   // the operator window becoming active also cancels it
        QQuickItem *pane = findItem(settings->contentItem(), "slideLabelsPane");
        QTRY_VERIFY(findItem(pane, "slideLabelName2"));
        const auto field = [&] { return findItem(pane, "slideLabelName2"); };
        const auto swatch = [&] { return findItem(pane, "slideLabelColor2")->property("color").value<QColor>(); };
        field()->setProperty("text", "Again");
        QVERIFY(QMetaObject::invokeMethod(field(), "editingFinished"));
        QCOMPARE(labels->labels()[2].name, "Again");
        const QString id = labels->labels()[2].id.toString();
        QVERIFY(labels->setColor(id, "#336699"));
        QCOMPARE(swatch(), QColor("#336699"));
        auto *dialog = pane->findChild<QObject *>("slideLabelColorDialog");
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "slideLabelColor2"), "clicked"));
        QTRY_VERIFY(dialog->property("visible").toBool());

        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QCOMPARE(field()->property("text").toString(), "Repeat");
        QCOMPARE(swatch(), QColor(Qt::transparent));
        QTRY_VERIFY(!dialog->property("visible").toBool());   // it was choosing for the other library
        QVERIFY(QMetaObject::invokeMethod(field(), "editingFinished"));
        QCOMPARE(labels->labels(), builtInSlideLabels());
        QVERIFY(m_songs->library()->setting(savedSlideLabels().setting).isEmpty());

        // The field must also show a name that changes in the open library, such as by an import.
        QVERIFY(labels->setName(id, "Once more"));
        QCOMPARE(field()->property("text").toString(), "Once more");
        settings->close();
    }

    // #261: the identical-displays banner offers Settings → Displays, where they're fixed. No
    // test can connect identical displays, so the hidden button is clicked as it is.
    void theIdenticalDisplaysBannerOpensDisplaySettings()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(!settings->isVisible());
        QQuickItem *button = findItem(window->contentItem(), "openDisplaySettings");
        QVERIFY(button);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(settings->isVisible());
        QQuickItem *displays = findItem(settings->contentItem(), "displaysPane");
        QTRY_VERIFY(displays->isVisible());
        QVERIFY(displays->isEnabled());
        QVERIFY(!findItem(settings->contentItem(), "planningCenterPane")->isVisible());
        QCOMPARE(m_live->slideIndex(), 0);   // the output is left alone (plan 5.2)
    }

    // The service's keys don't fire from Settings either: Return takes nothing live, Alt+Down moves
    // nothing.
    void serviceKeysDontFireWhileSettingsHasFocus()
    {
        QQuickWindow *window = serviceOperatorWindow();
        const QVariantList items = m_services->items();

        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("settingsAction"), "trigger"));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QTRY_VERIFY(!window->property("keysWindowActive").toBool());
        settings->contentItem()->forceActiveFocus();   // out of the App ID field, which would take Return
        QTest::keyClick(settings, Qt::Key_Return);
        QTest::keyClick(settings, Qt::Key_Down, Qt::AltModifier);
        QVERIFY(!m_live->hasSlide());
        QCOMPARE(m_services->items(), items);
    }

    // On macOS a colour picker is a panel the operator can leave open (#442). Going back to the
    // operator window cancels the picker, so it doesn't keep blocking the output keys.
    void goingBackToTheOperatorWindowCancelsAColorPicker()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Groups")));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *pane = findItem(settings->contentItem(), "groupsPane");
        QVERIFY(pane);
        QTRY_VERIFY(pane->isVisible());
        auto *dialog = pane->findChild<QObject *>("groupColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "groupPresetColor0"), "clicked"));
        QTRY_VERIFY(window->property("dialogOpen").toBool());

        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Close Window (⌘W) closes Settings, never the operator window: that would quit mid-service.
    void closeWindowOnlyClosesSettings()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QObject *close = window->findChild<QObject *>("closeWindowAction");
        QVERIFY(close);
        QVERIFY(!close->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
        QTest::qWait(50);   // nothing to wait for: show that it doesn't close
        QVERIFY(window->isVisible());

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("settingsAction"), "trigger"));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QTRY_VERIFY(close->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
        QTRY_VERIFY(!settings->isVisible());
        QVERIFY(window->isVisible());
    }

    // #267 review: a token typed but not signed in with isn't there when Settings opens again.
    void reopeningSettingsEmptiesThePlanningCenterFields()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QObject *open = window->findChild<QObject *>("settingsAction");
        QVERIFY(QMetaObject::invokeMethod(open, "trigger"));
        QTRY_VERIFY(settings->isVisible());
        QQuickItem *appId = item(settings, "pcoAppId");
        QQuickItem *secret = item(settings, "pcoSecret");
        appId->setProperty("text", "an app id");
        secret->setProperty("text", "a secret");

        settings->close();
        QTRY_VERIFY(!settings->isVisible());
        QVERIFY(QMetaObject::invokeMethod(open, "trigger"));
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(appId->property("text").toString(), QString());
        QCOMPARE(secret->property("text").toString(), QString());

        // Picking a tab, even the one in front, keeps what's typed: only opening Settings empties it.
        appId->setProperty("text", "an app id");
        QQuickItem *tabs = item(settings, "settingsTabs");
        QVERIFY(QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 0)));
        QVERIFY(QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 1)));
        QVERIFY(QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 0)));
        QCOMPARE(appId->property("text").toString(), QStringLiteral("an app id"));

        // A field on a tab that's no longer in front doesn't keep the keys: typing or Return
        // there would act where no one can see it.
        QVERIFY(QTest::qWaitForWindowActive(settings));
        appId->forceActiveFocus();
        QVERIFY(appId->hasActiveFocus());
        QVERIFY(QMetaObject::invokeMethod(tabs, "activated", Q_ARG(int, 1)));
        QTRY_VERIFY(!appId->hasActiveFocus());
    }

    // Until the saved sign-in has been read, Settings says it's checking. It doesn't offer a
    // signed-in operator the sign-in form (#284). After the read, Settings shows the account.
    void settingsSaysItsCheckingTheSignIn()
    {
        HeldSignInCheck check;
        QQuickWindow *window = liveOperatorWindow();
        auto *pco = m_engine->singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter");
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
        QVERIFY(check.saveSignIn());
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("settingsAction"), "trigger"));
        QTRY_VERIFY(settings->isVisible());
        QQuickItem *checking = item(settings, "pcoChecking");
        QQuickItem *appId = item(settings, "pcoAppId");
        QQuickItem *signOut = item(settings, "pcoSignOut");
        QTRY_VERIFY(checking->isVisible());
        QVERIFY(!appId->isVisible());
        QVERIFY(!item(settings, "pcoSignIn")->isVisible());
        QVERIFY(!signOut->isVisible());

        check.release();
        QTRY_VERIFY(signOut->isVisible());
        QVERIFY(!checking->isVisible());
        QVERIFY(!appId->isVisible());
        settings->close();
    }

    // When the check finds no sign-in, Settings shows the form with the App ID field ready for
    // typing, the same as opening Settings while signed out.
    void settingsShowsTheSignInFormOnceTheCheckFindsNone()
    {
        HeldSignInCheck check;
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("settingsAction"), "trigger"));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        QQuickItem *checking = item(settings, "pcoChecking");
        QQuickItem *appId = item(settings, "pcoAppId");
        QTRY_VERIFY(checking->isVisible());
        QVERIFY(!appId->isVisible());

        check.release();
        QTRY_VERIFY(appId->hasActiveFocus());
        QVERIFY(!checking->isVisible());
        settings->close();
    }

    // #267 review: what hides on signing in or out gives up the keys. Before, Secret kept focus
    // after signing in with Return, so typing went into a field no one could see; Sign out kept
    // it after signing out, so Space signed out again.
    void signingInAndOutTakesTheKeysFromWhatHides()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *pco = m_engine->singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter");
        if (!CredentialStore::isSupported())
            QSKIP("no Keychain on this system");
        visualis::testing::FakePlanningCenter server;
        server.onBody("/services/v2/", R"({"data":{"type":"Organization","id":"1","attributes":{"name":"Test Church"}}})");
        pco->setBaseUrl(server.url());
        const auto signOut = signOutAtEnd(pco);

        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("settingsAction"), "trigger"));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        item(settings, "pcoAppId")->setProperty("text", "an app id");
        QQuickItem *secret = item(settings, "pcoSecret");
        secret->setProperty("text", "a secret");
        secret->forceActiveFocus();
        QTest::keyClick(settings, Qt::Key_Return);
        QTRY_VERIFY2_WITH_TIMEOUT(pco->signedIn(), qPrintable(pco->status()), 10000);

        QTRY_VERIFY(!secret->hasActiveFocus());
        QVERIFY(!secret->isEnabled());
        QVERIFY(!item(settings, "pcoAppId")->isEnabled());
        QTest::keyClick(settings, Qt::Key_A);
        QCOMPARE(secret->property("text").toString(), QString());
        // Signed in with both fields still filled, as when the Keychain load at startup signs in:
        // the hidden Sign in stays off, so Space there can't replace the saved token.
        secret->setProperty("text", "a secret");
        QVERIFY(!item(settings, "pcoSignIn")->isEnabled());

        QQuickItem *signOutButton = item(settings, "pcoSignOut");
        signOutButton->forceActiveFocus();
        QVERIFY(signOutButton->hasActiveFocus());
        QVERIFY(QMetaObject::invokeMethod(signOutButton, "clicked"));
        QTRY_VERIFY(!pco->signedIn());
        QTRY_VERIFY(!signOutButton->hasActiveFocus());
        QVERIFY(!signOutButton->isEnabled());
    }

    // #260: the live keys are application-wide, but not while the Settings window is in front:
    // typing there mustn't change the output. Back in the operator window they work again.
    void liveKeysDontFireWhileSettingsHasFocus()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("settingsAction"), "trigger"));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        const QString liveItem = m_live->songId();
        QTRY_VERIFY(!window->property("keysEnabled").toBool());
        // Settings opens on Planning Center, enabled, with App ID ready to type in.
        QTRY_VERIFY(item(settings, "pcoAppId")->hasActiveFocus());
        QVERIFY(findItem(settings->contentItem(), "planningCenterPane")->isEnabled());
        settings->contentItem()->forceActiveFocus();   // out of the App ID field, which would take the keys

        for (Qt::Key key : {Qt::Key_Space, Qt::Key_Right, Qt::Key_PageDown, Qt::Key_C, Qt::Key_B, Qt::Key_Escape})
            QTest::keyClick(settings, key);
        QTest::keyClick(settings, Qt::Key_C, Qt::ShiftModifier);   // the next Chorus
        // The keys with gates of their own: choose a mode, search.
        QTest::keyClick(settings, Qt::Key_2, Qt::ControlModifier);
        QTest::keyClick(settings, Qt::Key_F, Qt::ControlModifier);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->songId(), liveItem);
        QVERIFY(!m_live->textCleared());
        QVERIFY(!m_live->backgroundCleared());
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QVERIFY(!window->property("editingText").toBool());   // the toolbar search didn't take focus

        // Still open, but behind: the operator window's keys drive the output again.
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(settings->isVisible());
        QTRY_VERIFY(window->property("keysEnabled").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #145: live safety banners (background failure alerts) remain visible in the top strip
    // even when the right rail is collapsed. (Its servicePicker check is tst_sidebar's now.)
    void safetyBannersStayVisibleWhenRightRailCollapsed()
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QVERIFY(media);
        const QString broken = importImage("MissingBg");
        QVERIFY(QFile::remove(checkMedia(media->snapshot(), QUuid::fromString(broken)).path));

        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Collapse the right rail, then trigger a missing-background failure.
        QQuickItem *rail = item(window, "rightRail");
        click(window, item(window, "toggleRightRail"));
        QTRY_VERIFY(!rail->isVisible());

        QVERIFY(!m_live->pickBackground(broken));
        QQuickItem *alert = window->findChild<QQuickItem *>("backgroundAlert");
        QVERIFY(alert);
        QTRY_VERIFY(alert->isVisible());
        QVERIFY2(alert->property("text").toString().contains("MissingBg.png"),
                 qPrintable(alert->property("text").toString()));
    }

private:
    // Triggers the menu item `action`, which opens `folderDialog`, and picks `folder` there.
    static void pickFolder(QQuickWindow *window, const QByteArray &action, const QByteArray &folderDialog, const QString &folder)
    {
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(action), "trigger"));
        QObject *dialog = window->findChild<QObject *>(folderDialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->setProperty("selectedFolder", QUrl::fromLocalFile(folder)));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        // Offscreen, the folder dialog is a window that can keep the focus after it's hidden.
        window->requestActivate();
    }
    static void startLibraryExport(QQuickWindow *window, const QString &folder)
    {
        pickFolder(window, "exportLibraryAction", "exportLibraryFolderDialog", folder);
    }

    // Backs up the open library to `folder` and returns the backup's path.
    QString backUpTo(const QString &folder)
    {
        auto *backup = m_engine->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup");
        if (!backup->setFolder(QUrl::fromLocalFile(folder)) || !QTest::qWaitFor([backup] { return backup->canBackUp(); })
            || !backup->backUpNow() || !QTest::qWaitFor([backup] { return !backup->running() && !backup->backups().isEmpty(); }))
            qFatal("the test library wasn't backed up");
        return backup->backups().first().toMap().value("path").toString();
    }

    using OperatorHarness::item;   // beside item(int) above

    bool waitForImport()
    {
        if (!m_songs->importing())
            return true;
        QSignalSpy finished(m_songs, &SongLibrary::importFinished);
        if (finished.wait(kImportHangMs))
            return true;
        qWarning("the import never finished in %d s", kImportHangMs / 1000);
        return false;
    }

    // `count` synthetic songs as Visualis exports, in their own folder.
    QString writeSongFiles(int count)
    {
        const QString folder = m_dir.filePath(QStringLiteral("songs-%1").arg(++m_folders));
        QDir().mkpath(folder);
        for (int i = 0; i < count; ++i) {
            Song s;
            s.title = QStringLiteral("Synthetic %1").arg(i, 4, 10, QChar('0'));
            s.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"line one\nline two", "line three"}},
                        Group{QUuid::createUuid(), "Chorus", "", {"chorus"}}};
            QFile f(QDir(folder).filePath(songFileName(s.title)));
            if (!f.open(QIODevice::WriteOnly))
                qFatal("can't write a song file");
            f.write(songToJson(s));
        }
        return folder;
    }

    // Imports a one-color image as `title`; returns its asset id. Each call uses a new color,
    // because the media library dedups by content.
    QString importImage(const QString &title)
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(QColor::fromHsv((media->assets().size() * 47) % 360, 255, 255));
        const QString file = in.filePath(title + ".png");
        if (!image.save(file))
            qFatal("couldn't write the test image");
        QSignalSpy finished(media, &MediaLibrary::importFinished);
        if (!media->importFiles({QUrl::fromLocalFile(file)}) || !finished.wait(10'000))
            qFatal("the test image didn't import");
        for (const QVariant &a : media->assets())
            if (a.toMap().value("name").toString() == title + ".png")
                return a.toMap().value("id").toString();
        qFatal("no imported asset %s", qPrintable(title));
    }

    // Wall-clock bounds loose enough for a slow CI runner; they catch a wait on the 5 s busy
    // timeout. The measured numbers are in
    // docs/benchmarks/2026-11-22-import-gui-latency.md; the checks that the worker never
    // writes and that saves interleave with an import are the exact ones.
    // Under asan on a loaded Mac, the GUI thread once went unscheduled for 1.3 s during an import (#520).
    // The tripled bounds stay under the 5 s busy timeout.
    static constexpr qint64 kMaxStallMs = timingBudget(1000);
    static constexpr qint64 kMaxSaveMs = timingBudget(1000);
    // This check only catches an import that never finishes. It does not measure import time.
    // Under AddressSanitizer on a loaded Mac, a 2,000-song import took more than 60 seconds (#321).
    // The 240-second limit per wait leaves time for setup within QtTest's 300-second per-function watchdog.
    // If the watchdog fired first, it would kill the whole test binary instead of failing this check.
    static constexpr int kImportHangMs = 240'000;
    int m_folders = 0;
};

QTEST_MAIN(OperatorTest)
#include "tst_operator.moc"
