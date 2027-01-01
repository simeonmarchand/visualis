#include "background/backgroundplayer.h"
#include "library/medialibrary.h"
#include "live/livestate.h"
#include "live/preservicecheckqml.h"
#include "media/mediastore.h"
#include "service/servicestore.h"
#include "template/overrides.h"

#include <QElapsedTimer>
#include <QSemaphore>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "operatorharness.h"
#include "otherprogram.h"
#include "reimportplans.h"
#include "testbuild.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;
using namespace visualis::testing;
using Kind = ServiceItem::Kind;

// Giving a plan's empty media item, or a plain item such as "Welcome", a file from the media library or
// from Finder (#622).
class ServiceMediaTest : public OperatorHarness
{
    Q_OBJECT

    // The items of the plan that openPlan() opens.
    enum { Countdown, Welcome, Song, Header };

    // Opens an imported service with an empty media item, a plain item, a song waiting for lyrics and a header.
    QString openPlan()
    {
        Service plan = local({plain("1", "Countdown", PcoItemType::Media), plain("2", "Welcome"),
                              song("3", "Amazing Grace"), plain("4", "Worship", PcoItemType::Header)});
        overrides::setOwnPlannedSeconds(plan.items[Welcome].overrides, 90);
        if (!ServiceStore(*m_songs->library()).save(plan).ok
            || !m_services->openService(plan.id.toString(QUuid::WithoutBraces)))
            qFatal("couldn't open the test plan");
        return m_services->openId();
    }

    QString itemId(int index) const { return itemField(index, "id"); }
    bool flag(int index, const char *field) const { return m_services->items().value(index).toMap().value(field).toBool(); }

    ServiceItem stored(const QString &service, int index) const
    {
        return ServiceStore(*m_songs->library()).load(QUuid::fromString(service))->items.value(index);
    }

    // Writes a synthetic image outside the library and returns its URL.
    QUrl outsideImage(const QString &fileName)
    {
        const QString path = m_outside.filePath(fileName);
        writeImage(path, Qt::darkCyan);
        return QUrl::fromLocalFile(path);
    }

    // Drops `file` from Finder on the middle of service item `index`.
    static bool dropOnItem(QQuickWindow *window, int index, const QUrl &file)
    {
        QQuickItem *row = item(window, QStringLiteral("serviceItem%1").arg(index));
        return dropFile(window, row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint(), file);
    }

    // Holds the next import before it finishes, until `release` is true.
    void holdImport(const std::atomic_bool &release)
    {
        media()->setWorkerPause([&release] {
            QDeadlineTimer deadline(20'000);
            while (!release && !deadline.hasExpired())
                QThread::msleep(5);
        });
    }

    QTemporaryDir m_outside;

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // The item shows the file and keeps its title, position, planned length and Planning Center link. Nothing
    // goes live unless the operator takes it live.
    void anItemIsGivenAFile()
    {
        const QString file = importStill("Loop.png"), other = importStill("Other.png", Qt::red);
        const QString service = openPlan();
        for (const int index : {int(Countdown), int(Welcome)}) {
            ServiceItem expected = stored(service, index);
            expected.kind = Kind::Media;
            for (const QString &asset : {file, other}) {   // the second changes the choice
                QVERIFY2(m_services->fillWithMedia(service, itemId(index), asset), qPrintable(m_services->report()));
                expected.ref = QUuid::fromString(asset);
                QCOMPARE(stored(service, index), expected);
            }
            QVERIFY(flag(index, "hasSlides"));
        }
        QCOMPARE(m_services->report(), QString());
        QVERIFY(!m_live->hasSlide());
        QVERIFY(m_services->goLive(Welcome));
        QCOMPARE(m_live->backgroundId(), other);
    }

    void theRowsSayWhatCanTakeAFileAndWhatNeedsOne()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        const auto flags = [&](const char *field) {
            QList<bool> out;
            for (int i = 0; i < m_services->items().size(); ++i)
                out << flag(i, field);
            return out;
        };
        QCOMPARE(flags("canTakeMedia"), (QList<bool>{true, true, false, false}));
        QCOMPARE(flags("needsFile"), (QList<bool>{true, false, false, false}));   // "Welcome" is fine without one
        QCOMPARE(flags("canClearMedia"), (QList<bool>{false, false, false, false}));
        QVERIFY(m_services->fillWithMedia(service, itemId(Countdown), file));
        QCOMPARE(flags("canTakeMedia"), (QList<bool>{true, true, false, false}));
        QCOMPARE(flags("needsFile"), (QList<bool>{false, false, false, false}));
        QCOMPARE(flags("canClearMedia"), (QList<bool>{true, false, false, false}));
    }

    void clearingTheFileGivesBackThePlansItem()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        for (const int index : {int(Countdown), int(Welcome)}) {
            const ServiceItem planned = stored(service, index);
            QVERIFY(!m_services->clearItemMedia(service, itemId(index)));   // no file yet
            QVERIFY2(m_services->report().contains("no file"), qPrintable(m_services->report()));
            QVERIFY(m_services->fillWithMedia(service, itemId(index), file));
            QVERIFY(m_services->clearItemMedia(service, itemId(index)));
            QCOMPARE(stored(service, index), planned);
        }
    }

    // Every refusal leaves the item unchanged and gives the reason.
    void anItemThatCantTakeTheFileStaysAsItWas()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        const QList<ServiceItem> before = ServiceStore(*m_songs->library()).load(QUuid::fromString(service))->items;
        const auto refuses = [&](const QString &item, const QString &asset, const QString &why) {
            m_services->clearReport();
            const bool filled = m_services->fillWithMedia(service, item, asset);
            if (filled || !m_services->report().contains(why))
                qWarning() << filled << m_services->report();
            return !filled && m_services->report().contains(why);
        };
        QVERIFY(refuses(itemId(Song), file, "can't show a file"));
        QVERIFY(refuses(itemId(Header), file, "can't show a file"));
        QVERIFY(refuses(itemId(Welcome), QUuid::createUuid().toString(QUuid::WithoutBraces), "isn't in the library"));
        QVERIFY(refuses(itemId(Welcome), "", "isn't in the library"));
        QVERIFY(refuses(itemId(Welcome), "#ff0000", "isn't in the library"));
        QVERIFY(refuses(QUuid::createUuid().toString(QUuid::WithoutBraces), file, "no longer in the service"));
        QCOMPARE(ServiceStore(*m_songs->library()).load(QUuid::fromString(service))->items, before);
    }

    void givingAFileWhileTheLibraryIsBusyFailsAtOnce()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_services->fillWithMedia(service, itemId(Welcome), file));
        QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QVERIFY(other.releaseLock());
        QCOMPARE(stored(service, Welcome).kind, Kind::Placeholder);
        QVERIFY(m_services->fillWithMedia(service, itemId(Welcome), file));
        QCOMPARE(m_services->report(), QString());
    }

    // Changing or clearing the file of the item on screen doesn't change the screen. The new file shows when
    // the operator takes the item live again.
    void theScreenStaysWhenTheLiveItemsFileChanges()
    {
        const QString file = importStill("Loop.png"), other = importStill("Other.png", Qt::red);
        const QString service = openPlan();
        QVERIFY(m_services->fillWithMedia(service, itemId(Countdown), file));
        QVERIFY(m_services->goLive(Countdown));
        QVERIFY(m_services->fillWithMedia(service, itemId(Countdown), other));
        QCOMPARE(m_live->backgroundId(), file);
        QVERIFY(m_services->goLive(Countdown));
        QCOMPARE(m_live->backgroundId(), other);
        QVERIFY(m_services->clearItemMedia(service, itemId(Countdown)));
        QCOMPARE(m_live->backgroundId(), other);
        QVERIFY(m_live->hasSlide());
        QVERIFY2(m_live->heldBack().contains("has no file"), qPrintable(m_live->heldBack()));
    }

    // A file from outside the library is imported first. The item gets it even if the operator opened
    // another service during the import.
    void aFileFromOutsideIsImportedAndGiven()
    {
        const QString service = openPlan();
        const QString welcome = itemId(Welcome);
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_services->importIntoItem(service, welcome, outsideImage("Slide.png")));
        QVERIFY(m_services->reportInProgress());
        QVERIFY(m_services->createService("Elsewhere"));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(media()->assets().size(), 1);
        QCOMPARE(stored(service, Welcome).ref.toString(QUuid::WithoutBraces),
                 media()->assets()[0].toMap().value("id").toString());
        QCOMPARE(stored(service, Welcome).title, QStringLiteral("Welcome"));
        QCOMPARE(m_services->report(), QString());

        // The same file again is already in the library, and the item still gets it.
        QVERIFY(m_services->openService(service));
        QVERIFY(m_services->importIntoItem(service, itemId(Countdown), outsideImage("Slide.png")));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(media()->assets().size(), 1);
        QCOMPARE(stored(service, Countdown).ref, stored(service, Welcome).ref);
    }

    void anImportThatFailsLeavesTheItemAsItWas()
    {
        const QString service = openPlan();
        const ServiceItem before = stored(service, Welcome);
        const QString path = m_outside.filePath("Broken.png");
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly) && broken.write("not an image") > 0);
        broken.close();
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_services->importIntoItem(service, itemId(Welcome), QUrl::fromLocalFile(path)));

        // Only one import runs at a time.
        QVERIFY(!m_services->importIntoItem(service, itemId(Countdown), outsideImage("Slide.png")));
        QVERIFY2(m_services->report().contains("another import"), qPrintable(m_services->report()));

        QVERIFY(finished.wait(10'000));
        QVERIFY2(m_services->report().startsWith("\"Welcome\" wasn't given \"Broken.png\": "), qPrintable(m_services->report()));
        QVERIFY(!m_services->reportInProgress());
        QCOMPARE(stored(service, Welcome), before);

        // Dropping a file on an item that can't take one starts no import.
        QVERIFY(!m_services->importIntoItem(service, itemId(Song), outsideImage("Slide.png")));
        QVERIFY(!media()->importing());
        QVERIFY2(m_services->report().contains("can't show a file"), qPrintable(m_services->report()));
    }

    // #635. The message says why the import failed. What the operator typed during the import still shows.
    void anImportThatFailsKeepsTheTypedReference()
    {
        const QString service = openPlan();
        const QString path = m_outside.filePath("Broken.png");
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly) && broken.write("not an image") > 0);
        broken.close();
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_services->importIntoItem(service, itemId(Welcome), QUrl::fromLocalFile(path)));
        m_services->reportUnsavedReference(m_services->openId(), "", "Romans 8:28", "John 3:16");
        const QString typed = m_services->unsavedReferences();
        QVERIFY2(typed.contains("\"John 3:16\""), qPrintable(typed));
        QVERIFY(finished.wait(10'000));
        QVERIFY2(m_services->report().startsWith("\"Welcome\" wasn't given \"Broken.png\": "), qPrintable(m_services->report()));
        QCOMPARE(m_services->unsavedReferences(), typed);
    }

    // The import ends after the operator chose another file for the item, or took it live. Their choice stays,
    // and the message says where the new file is.
    void aSlowImportDoesntReplaceANewerChoice()
    {
        const QString chosen = importStill("Loop.png"), old = importStill("Other.png", Qt::red);
        const QString service = openPlan();
        QVERIFY(m_services->fillWithMedia(service, itemId(Welcome), old));
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        const auto importDuring = [&](int index, const QString &fileName, const QColor &colour, const std::function<void()> &meanwhile) {
            std::atomic_bool release = false;
            holdImport(release);
            const QString path = m_outside.filePath(fileName);
            writeImage(path, colour);
            const bool started = m_services->importIntoItem(service, itemId(index), QUrl::fromLocalFile(path));
            meanwhile();
            release = true;
            return started && finished.wait(10'000);
        };
        const auto shows = [&](int index) { return stored(service, index).ref.toString(QUuid::WithoutBraces); };

        QVERIFY(importDuring(Countdown, "Slow.png", Qt::green, [&] { m_services->fillWithMedia(service, itemId(Countdown), chosen); }));
        QCOMPARE(shows(Countdown), chosen);
        QVERIFY2(m_services->report().contains("changed during the import")
                     && m_services->report().contains("is in the library"),
                 qPrintable(m_services->report()));

        QVERIFY(importDuring(Welcome, "Slower.png", Qt::yellow, [&] { m_services->goLive(Welcome); }));
        QCOMPARE(shows(Welcome), old);
        QVERIFY2(m_services->report().contains("went live during the import")
                     && m_services->report().contains("is in the library"),
                 qPrintable(m_services->report()));
        QCOMPARE(media()->assets().size(), 4);

        // An item that was already live at the drop gets the file, because the operator was asked then.
        QVERIFY(importDuring(Welcome, "Slowest.png", Qt::magenta, [] {}));
        QVERIFY(shows(Welcome) != old);
        QCOMPARE(m_live->backgroundId(), old);

        // An item removed during the import: the message still says which item, and where the file is.
        const QString countdown = itemId(Countdown);
        QVERIFY(importDuring(Countdown, "Last.png", Qt::cyan, [&] { m_services->removeItem(service, countdown); }));
        QCOMPARE(m_services->report(), QStringLiteral("\"Countdown\" wasn't given \"Last.png\": the item is no longer in the "
                                                      "service. The file is in the library."));
    }

    // Opening another library ends the import. The progress line disappears, and the operator can close the
    // message.
    void openingAnotherLibraryDuringTheImportEndsIt()
    {
        const QString service = openPlan();
        std::atomic_bool release = false;
        holdImport(release);
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(m_services->importIntoItem(service, itemId(Welcome), outsideImage("Slide.png")));
        QVERIFY(m_services->reportInProgress());
        const bool opened = m_songs->openLibrary(m_dir.filePath("another"));
        release = true;
        QVERIFY(opened);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10'000);
        QVERIFY2(!m_services->reportInProgress(), qPrintable(m_services->report()));
        QVERIFY2(m_services->report().contains("another library was opened"), qPrintable(m_services->report()));
        m_services->clearReport();
        QCOMPARE(m_services->report(), QString());
        QCOMPARE(media()->assets().size(), 0);
    }

    // Only the message line says what Check media found in a service that isn't open (#631). An import's progress
    // line goes away by itself, so the result may replace it.
    void aCheckThatEndsDuringAnImportShowsItsResult()
    {
        const QString still = importStill("Sunrise.png");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addMedia(easter, still, "Sunrise", -1));
        const QString service = openPlan();
        QTRY_VERIFY(!m_services->preflightChecking());
        const auto gate = std::make_shared<QSemaphore>();
        m_services->setMediaDecode([gate](const QString &, MediaAsset::Kind) { gate->acquire(); return QString(); });
        std::atomic_bool release = false;
        holdImport(release);
        QSignalSpy finished(media(), &MediaLibrary::importFinished);

        QVERIFY(m_services->runPreflight(easter));
        const bool started = m_services->importIntoItem(service, itemId(Welcome), outsideImage("Slide.png"));
        const QString progress = m_services->report();
        gate->release(10);
        const QString found = "Checked the media in \"Easter Sunday\": nothing is missing or damaged.";
        const bool shown = QTest::qWaitFor([&] { return m_services->report() == found; });
        release = true;   // before any check that can end the test
        QVERIFY(started);
        QVERIFY2(progress.startsWith("Importing"), qPrintable(progress));
        QVERIFY2(shown, qPrintable(m_services->report()));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10'000);
        QCOMPARE(m_services->report(), found);
    }

    // The menu's two media entries act on the item that the menu opened for.
    void theMenuGivesAndClearsAFile()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QQuickWindow *window = activeOperatorWindow();
        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *choose = menuEntry(window, "itemMenu", "chooseItemMedia");
        auto *clear = menuEntry(window, "itemMenu", "clearItemMedia");
        auto *picker = window->findChild<QObject *>("itemMediaPicker");
        QVERIFY(menu && choose && clear && picker);
        m_services->select(Welcome);
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(choose->property("enabled").toBool());
        QVERIFY(!clear->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(choose, "triggered"));
        QTRY_VERIFY(picker->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, file)));
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("media"));
        QCOMPARE(stored(service, Welcome).ref.toString(QUuid::WithoutBraces), file);

        // The menu reads its item when it opens.
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(clear->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(clear, "triggered"));
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("placeholder"));
    }

    // Until an empty media item has a file, the sidebar and Show both say that it needs one.
    void anEmptyMediaItemSaysItNeedsAFile()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QQuickWindow *window = activeOperatorWindow();
        const auto title = [&](int index) { return item(window, QStringLiteral("itemTitle%1").arg(index))->property("text").toString(); };
        const auto badge = [&](int index) { return item(window, QStringLiteral("gridHeaderNeedsFile%1").arg(index))->isVisible(); };
        QCOMPARE(title(Countdown), QStringLiteral("Countdown (needs a file)"));
        QTRY_VERIFY(badge(Countdown));
        QCOMPARE(title(Welcome), QStringLiteral("Welcome"));
        QVERIFY(!badge(Welcome));
        QVERIFY(m_services->fillWithMedia(service, itemId(Countdown), file));
        QTRY_COMPARE(title(Countdown), QStringLiteral("Countdown"));
        QTRY_VERIFY(!badge(Countdown));
    }

    // The pre-service check names the plan's songs and media items that still show nothing (#623). Leaving the
    // song blank clears the song's line. Giving the media item a file clears the media item's line.
    void thePreserviceCheckNamesWhatThePlanStillNeeds()
    {
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        QVERIFY(check);
        const auto says = [check](const QString &text) {
            const QVariantList lines = check->lines();
            return std::any_of(lines.cbegin(), lines.cend(), [&](const QVariant &l) {
                return l.toMap().value("status") == "problem" && l.toMap().value("text").toString() == text;
            });
        };
        const QString noSong = "1 song isn't in the library, so it shows nothing: \"Amazing Grace\".";
        const QString noFile = "1 media item has no file, so it shows nothing: \"Countdown\".";
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QTRY_VERIFY(says(noSong));
        QVERIFY(says(noFile));
        const int problems = check->problems();

        QVERIFY(m_services->leaveBlank(service, itemId(Song)));
        QTRY_VERIFY(!says(noSong));
        QVERIFY(m_services->fillWithMedia(service, itemId(Countdown), file));
        QTRY_VERIFY(!says(noFile));
        QCOMPARE(check->problems(), problems - 2);

        // The live item still shows the file on screen, but the service's item has no file.
        QVERIFY(m_services->goLive(Countdown));
        QVERIFY(m_services->clearItemMedia(service, itemId(Countdown)));
        QTRY_VERIFY(says(noFile));
    }

    // Planning Center can mark an item as a song but have no song details for it. The operator resolves it like
    // any other song that isn't in the library, and the check then updates (#623).
    void aPlannedSongWithNoDetailsIsResolvedLikeAnyOther()
    {
        const auto songLines = [check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck")] {
            QStringList found;
            for (const QVariant &l : check->lines()) {
                if (const QString text = l.toMap().value("text").toString(); text.contains("in the library"))
                    found << text;
            }
            return found;
        };
        const QStringList songs = makeSongs({"Amazing Grace"});
        Service plan = local({plain("1", "Special music", PcoItemType::Song), plain("2", "Response", PcoItemType::Song)});
        QVERIFY(ServiceStore(*m_songs->library()).save(plan).ok);
        QVERIFY(m_services->openService(plan.id.toString(QUuid::WithoutBraces)));
        const QString service = m_services->openId();
        QTRY_COMPARE(songLines(), QStringList{"2 songs aren't in the library, so they show nothing: \"Special music\" and "
                                              "\"Response\"."});
        QVERIFY(flag(0, "songPlaceholder"));
        QQuickWindow *window = activeOperatorWindow();
        QCOMPARE(item(window, "itemTitle0")->property("text").toString(), QStringLiteral("Special music (song not in library)"));
        m_services->select(0);
        QTRY_VERIFY(item(window, "resolvePlaceholder")->isVisible());

        QVERIFY(m_services->linkSong(service, itemId(0), songs[0]));
        QCOMPARE(itemField(0, "kind"), QStringLiteral("song"));
        QTRY_COMPARE(songLines(), QStringList{"1 song isn't in the library, so it shows nothing: \"Response\"."});
        QVERIFY(m_services->leaveBlank(service, itemId(1)));
        QTRY_COMPARE(songLines(), QStringList());
        QVERIFY(!flag(1, "songPlaceholder"));
    }

    // A re-import keeps an item that left the plan and marks it as removed. Nobody will use it, so the check doesn't
    // ask for its song or file. Its row still has the Resolve menu.
    void theCheckLeavesOutItemsRemovedInPlanningCenter()
    {
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        const auto showNothing = [check] {
            QStringList found;
            for (const QVariant &l : check->lines()) {
                if (const QString text = l.toMap().value("text").toString(); text.contains("nothing: "))
                    found << text;
            }
            return found;
        };
        Service plan = local({plain("1", "Countdown", PcoItemType::Media), song("2", "Amazing Grace"), song("3", "Doxology")});
        plan.items[0].pcoRemoved = true;
        plan.items[1].pcoRemoved = true;
        QVERIFY(ServiceStore(*m_songs->library()).save(plan).ok);
        QVERIFY(m_services->openService(plan.id.toString(QUuid::WithoutBraces)));
        QTRY_COMPARE(showNothing(), QStringList{"1 song isn't in the library, so it shows nothing: \"Doxology\"."});
        QVERIFY(flag(0, "needsFile"));
        QVERIFY(flag(1, "songPlaceholder"));
    }

    // The check names a linked song that shows no words, and updates when the song is edited (#633). It leaves
    // out a song that was removed in Planning Center.
    void thePreserviceCheckNamesSongsWithNoLyrics()
    {
        const auto lyricsLines = [check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck")] {
            QStringList found;
            for (const QVariant &l : check->lines()) {
                if (const QString text = l.toMap().value("text").toString(); text.contains("no lyrics"))
                    found << text;
            }
            return found;
        };
        const QStringList doxology{"1 song has no lyrics to show: \"Doxology\"."};
        visualis::Song blank;
        blank.title = "Doxology";
        blank.groups = {Group{QUuid::createUuid(), "Verse 1", {}, {QString()}}};
        QVERIFY(m_songs->saveSong(blank).ok);
        Service plan = local({song("1", "Doxology"), song("2", "Gloria Patri"), song("3", "Amazing Grace")});
        for (ServiceItem &linked : plan.items) {
            linked.kind = Kind::Song;
            linked.ref = blank.id;
        }
        plan.items[1].pcoRemoved = true;
        plan.items[2].ref = QUuid::fromString(makeSongs({"Amazing Grace"}).first());
        QVERIFY(ServiceStore(*m_songs->library()).save(plan).ok);
        QVERIFY(m_services->openService(plan.id.toString(QUuid::WithoutBraces)));
        QTRY_COMPARE(lyricsLines(), doxology);

        blank.groups[0].slides = {"Praise God"};
        QVERIFY(m_songs->saveSong(blank).ok);
        QTRY_COMPARE(lyricsLines(), QStringList());
        blank.groups[0].fitSlideOverrides();
        overrides::setSlideEnabled(blank.groups[0].slideOverrides[0], false);
        QVERIFY(m_songs->saveSong(blank).ok);
        QTRY_COMPARE(lyricsLines(), doxology);
    }

    // Opening the live service again keeps the live item's own copy. If its song is then deleted, the songs line
    // names it. After a template change renders the copy again, the preflight's summary counts it instead (#528).
    // In both cases the check reports one problem.
    void aKeptLiveSongDeletedFromTheLibraryIsCountedOnce()
    {
        auto *check = m_engine->singletonInstance<PreserviceCheck *>("Visualis.Ui", "PreserviceCheck");
        const QStringList songs = makeSongs({"Amazing Grace"});
        const QString service = openPlan();
        QVERIFY(m_services->linkSong(service, itemId(Song), songs[0]));
        QVERIFY(m_services->fillWithMedia(service, itemId(Countdown), importStill("Loop.png")));
        QVERIFY(m_services->goLive(Song));
        QVERIFY(m_services->openService(service));
        QTRY_VERIFY(!m_services->preflightChecking());
        const int problems = check->problems();
        QVERIFY(m_songs->removeSong(songs[0]));
        QVERIFY(m_services->addHeader(service, "Offering"));   // loads the service again, without the song
        QCOMPARE(itemField(Song, "kind"), QStringLiteral("placeholder"));
        QCOMPARE(m_services->preflightSummary(), QString());
        QTRY_VERIFY(!m_services->preflightChecking());
        QTRY_COMPARE(check->problems(), problems + 1);
        emit m_songs->templatesChanged();
        QCOMPARE(m_services->preflightSummary(),
                 QStringLiteral("1 item shows nothing: its song or presentation isn't in the library."));
        QTRY_VERIFY(!m_services->preflightChecking());
        QTRY_COMPARE(check->problems(), problems + 1);
    }

    // While the item's file is on screen, the app asks before changing it. Cancel changes nothing.
    void theLiveItemsFileChangesOnlyAfterAsking()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QVERIFY(m_services->fillWithMedia(service, itemId(Welcome), file));
        QVERIFY(m_services->goLive(Welcome));
        QQuickWindow *window = activeOperatorWindow();
        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *clear = menuEntry(window, "itemMenu", "clearItemMedia");
        auto *dialog = window->findChild<QObject *>("itemMediaDialog");
        QVERIFY(menu && clear && dialog);
        const auto askToClear = [&] {
            m_services->select(Welcome);
            return QMetaObject::invokeMethod(menu, "open") && QMetaObject::invokeMethod(clear, "triggered");
        };
        QVERIFY(askToClear());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("media"));

        QVERIFY(askToClear());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("placeholder"));
        QCOMPARE(m_live->backgroundId(), file);   // still on screen
    }

    // Clear missing media makes the same change, so it asks the same question.
    void clearingTheLiveItemsMissingFileAsksToo()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QVERIFY(m_services->fillWithMedia(service, itemId(Welcome), file));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(m_services->goLive(Welcome));
        // The file goes missing while it's up. One that was missing before never goes up.
        auto *player = m_engine->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer");
        QTRY_COMPARE_WITH_TIMEOUT(player->showing().mediaAsset(), QUuid::fromString(file), 5000);
        const Library &library = *m_songs->library();
        QVERIFY(QFile::remove(library.mediaPath() + u'/' + MediaStore(*m_songs->library()).load(QUuid::fromString(file))->file));
        QVERIFY(m_services->runPreflight(service));
        QTRY_VERIFY(flag(Welcome, "canRelink"));
        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *clear = menuEntry(window, "itemMenu", "removeMissingMedia");
        auto *dialog = window->findChild<QObject *>("itemMediaDialog");
        QVERIFY(menu && clear && dialog);
        m_services->select(Welcome);
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QCOMPARE(clear->property("text").toString(), QStringLiteral("Clear missing media"));
        QVERIFY(QMetaObject::invokeMethod(clear, "triggered"));
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("media"));   // not yet
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("placeholder"));
    }

    void aFileFromFinderIsDroppedOnAnItem()
    {
        const QString service = openPlan();
        QQuickWindow *window = activeOperatorWindow();
        QSignalSpy finished(media(), &MediaLibrary::importFinished);
        QVERIFY(!dropOnItem(window, Song, outsideImage("Slide.png")));
        QVERIFY(!media()->importing());
        QVERIFY(dropOnItem(window, Welcome, outsideImage("Slide.png")));
        QVERIFY(finished.wait(10'000));
        QCOMPARE(m_services->items().size(), 4);
        QCOMPARE(itemField(Welcome, "kind"), QStringLiteral("media"));
        QVERIFY(!stored(service, Welcome).ref.isNull());
    }

    // A media tile dropped on the middle of an item gives the item its file. Near the row's edge, the tile still
    // goes in as a separate item. It also does that when dropped on an item that can't take a file.
    void aMediaTileIsDroppedOnAnItem()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QQuickWindow *window = activeOperatorWindow();
        const auto dropAt = [&](int index, qreal y) {
            QQuickItem *row = item(window, QStringLiteral("serviceItem%1").arg(index));
            dragMediaTile(window, row->mapToScene(QPointF(row->width() / 2, row->height() * y)).toPoint());
        };
        dropAt(Countdown, 0.5);
        QTRY_COMPARE(stored(service, Countdown).ref.toString(QUuid::WithoutBraces), file);
        QCOMPARE(m_services->items().size(), 4);
        dropAt(Song, 0.6);
        QTRY_COMPARE(m_services->items().size(), 5);
        dropAt(Countdown, 0.95);
        QTRY_COMPARE(m_services->items().size(), 6);
        QCOMPARE(itemField(1, "title"), QStringLiteral("Loop"));
        QCOMPARE(itemField(2, "title"), QStringLiteral("Welcome"));
    }
};

QTEST_MAIN(ServiceMediaTest)
#include "tst_servicemedia.moc"
