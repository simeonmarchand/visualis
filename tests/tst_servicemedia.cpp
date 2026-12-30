#include "library/medialibrary.h"
#include "live/livestate.h"
#include "service/servicestore.h"
#include "template/overrides.h"

#include <QElapsedTimer>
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

    QTemporaryDir m_outside;

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // The item shows the file and keeps its title, place, planned length and Planning Center link. Nothing
    // goes live by itself.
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

    // Every refusal leaves the item as it was and says why.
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

    // Changing or clearing the file of the item on screen leaves the screen alone. The new file shows when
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

        // One import at a time.
        QVERIFY(!m_services->importIntoItem(service, itemId(Countdown), outsideImage("Slide.png")));
        QVERIFY2(m_services->report().contains("another import"), qPrintable(m_services->report()));

        QVERIFY(finished.wait(10'000));
        QVERIFY2(m_services->report().startsWith("\"Welcome\" wasn't given \"Broken.png\": "), qPrintable(m_services->report()));
        QVERIFY(!m_services->reportInProgress());
        QCOMPARE(stored(service, Welcome), before);

        // An item that can't take a file starts no import.
        QVERIFY(!m_services->importIntoItem(service, itemId(Song), outsideImage("Slide.png")));
        QVERIFY(!media()->importing());
        QVERIFY2(m_services->report().contains("can't show a file"), qPrintable(m_services->report()));
    }

    // Opening another library ends the import. The progress line goes too, and the message can be closed.
    void openingAnotherLibraryDuringTheImportEndsIt()
    {
        const QString service = openPlan();
        std::atomic_bool release = false;
        media()->setWorkerPause([&release] {
            QDeadlineTimer deadline(20'000);
            while (!release && !deadline.hasExpired())
                QThread::msleep(5);
        });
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

    // The menu's two items, on the item it opened for.
    void theMenuGivesAndClearsAFile()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QQuickWindow *window = activeOperatorWindow();
        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *choose = window->findChild<QObject *>("chooseItemMedia");
        auto *clear = window->findChild<QObject *>("clearItemMedia");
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

    // An empty media item says that it needs a file, in the sidebar and in Show, until it has one.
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

    // The question comes first while the item's file is on screen, and Cancel changes nothing.
    void theLiveItemsFileChangesOnlyAfterAsking()
    {
        const QString file = importStill("Loop.png");
        const QString service = openPlan();
        QVERIFY(m_services->fillWithMedia(service, itemId(Welcome), file));
        QVERIFY(m_services->goLive(Welcome));
        QQuickWindow *window = activeOperatorWindow();
        auto *menu = window->findChild<QObject *>("itemMenu");
        auto *clear = window->findChild<QObject *>("clearItemMedia");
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

    // A media tile dropped on the middle of an item gives it the file. Near the row's edge it still goes in
    // as an item of its own, and so it does on an item that can't take a file.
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
