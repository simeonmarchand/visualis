#include "library/medialibrary.h"
#include "live/itemtiming.h"
#include "live/livestate.h"
#include "service/servicestore.h"
#include "song/slidelist.h"
#include "template/overrides.h"

#include <QElapsedTimer>
#include <QImage>
#include <QJSValue>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "contrast.h"
#include "operatorharness.h"
#include "otherprogram.h"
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

} // namespace

// Service-level edits from a sidebar row's menu (#466). Rename, Default background, Delete,
// Check media and a Planning Center re-import act on the row's service, whether or not it
// is open. They leave the open service and the pane's contents unchanged.
class ServiceEditsTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Every failed createService says why, because the New Service dialog shows the report (#558). A
    // service that saved but didn't open says it was created, so the operator doesn't make a second one.
    void aFailedNewServiceSaysWhy()
    {
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER gone AFTER INSERT ON service BEGIN DELETE FROM service WHERE id = NEW.id; END"));
        QVERIFY(!m_services->createService("Easter"));
        QVERIFY2(m_services->report().contains("\"Easter\" was created"), qPrintable(m_services->report()));
        QVERIFY(q.exec("DROP TRIGGER gone"));

        QVERIFY(!m_songs->openLibrary(QString()));
        QVERIFY(!m_services->createService("Easter"));
        QVERIFY2(m_services->report().contains("wasn't created"), qPrintable(m_services->report()));
    }

    // Renaming, setting the default background and deleting a service that isn't open
    // change its stored copy.
    void serviceEditsActOnAServiceThatIsntOpen()
    {
        const QString asset = importImage("Sunrise");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addHeader(christmas, "Welcome"));
        QTRY_VERIFY(!m_services->preflightChecking());
        QSignalSpy viewChanged(m_services, &ServiceList::serviceChanged);
        ServiceStore store(*m_songs->library());
        const auto row = [this](const QString &id) {
            for (const QVariant &s : m_services->services())
                if (s.toMap().value("id").toString() == id)
                    return s.toMap();
            return QVariantMap();
        };

        QVERIFY(m_services->renameService(easter, "Easter Morning"));
        QVERIFY(m_services->setServiceBackground(easter, asset));
        QCOMPARE(store.load(QUuid::fromString(easter))->title, QStringLiteral("Easter Morning"));
        QCOMPARE(store.load(QUuid::fromString(easter))->defaultBackground.mediaAsset(), QUuid::fromString(asset));
        // The row holds the data its menu needs.
        QCOMPARE(row(easter).value("title").toString(), QStringLiteral("Easter Morning"));
        QCOMPARE(row(easter).value("backgroundId").toString(), asset);
        QCOMPARE(row(easter).value("imported").toBool(), false);
        QCOMPARE(row(christmas).value("backgroundId").toString(), QString());

        QVERIFY(m_services->removeServiceBackground(easter));
        QVERIFY(store.load(QUuid::fromString(easter))->defaultBackground.isNull());
        QCOMPARE(row(easter).value("backgroundId").toString(), QString());

        QVERIFY(m_services->removeService(easter));
        QVERIFY(!store.load(QUuid::fromString(easter)).has_value());
        QCOMPARE(titles(m_services->services()), QStringList{"Christmas"});

        // The open service is unchanged, both on screen and in storage.
        QCOMPARE(viewChanged.count(), 0);
        QCOMPARE(m_services->openId(), christmas);
        QCOMPARE(m_services->openTitle(), QStringLiteral("Christmas"));
        QCOMPARE(titles(m_services->items()), QStringList{"Welcome"});
        QCOMPARE(m_services->serviceBackgroundId(), QString());
        const Service stored = *store.load(QUuid::fromString(christmas));
        QCOMPARE(stored.title, QStringLiteral("Christmas"));
        QCOMPARE(stored.items.size(), 1);
        QVERIFY(stored.defaultBackground.isNull());
    }

    // Another program deleted the service while its row's menu was up. The edit reports the
    // missing service and changes nothing.
    void serviceEditsOfAServiceThatsGoneChangeNothing()
    {
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QTRY_VERIFY(!m_services->preflightChecking());
        const QString gone = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QSignalSpy listChanged(m_services, &ServiceList::servicesChanged);

        QVERIFY(!m_services->renameService(gone, "Christmas"));
        QVERIFY2(m_services->report().contains("gone from the library"), qPrintable(m_services->report()));
        QVERIFY(!m_services->setServiceBackground(gone, importImage("Sunrise")));
        QVERIFY2(m_services->report().contains("gone from the library"), qPrintable(m_services->report()));
        QVERIFY(!m_services->removeService(gone));
        QVERIFY2(m_services->report().contains("no longer in the library"), qPrintable(m_services->report()));
        QVERIFY(!m_services->runPreflight(gone));
        QVERIFY2(m_services->report().contains("gone from the library"), qPrintable(m_services->report()));

        QCOMPARE(listChanged.count(), 0);
        QCOMPARE(titles(m_services->services()), QStringList{"Easter Sunday"});
        QCOMPARE(m_services->openId(), easter);
    }

    // An edit of a service that isn't open never waits on another program's lock either.
    void editingAServiceThatIsntOpenWhileTheLibraryIsBusyFailsAtOnce()
    {
        const QString asset = importImage("Sunrise");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        QTRY_VERIFY(!m_services->preflightChecking());
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->renameService(easter, "Easter Morning"));
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QVERIFY(!m_services->setServiceBackground(easter, asset));
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QVERIFY(!m_services->removeService(easter));
            QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(other.releaseLock());
        }
        const std::optional<Service> stored = ServiceStore(*m_songs->library()).load(QUuid::fromString(easter));
        QVERIFY(stored.has_value());
        QCOMPARE(stored->title, QStringLiteral("Easter Sunday"));
        QVERIFY(stored->defaultBackground.isNull());
        QCOMPARE(titles(m_services->services()), (QStringList{"Christmas", "Easter Sunday"}));
    }

    // The live service need not be open. Its new default background fills an empty layer on
    // the next slide. Deleting the service stops Next at the end of the live item.
    void editingTheLiveServiceWhileAnotherIsOpenReachesLiveState()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        const QString asset = importImage("Sunrise");
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0));
        QVERIFY(m_services->createService("Christmas"));
        QCOMPARE(m_live->serviceIdString(), easter);

        QVERIFY(m_live->pickBackground(""));
        QVERIFY(m_services->setServiceBackground(easter, asset));
        QCOMPARE(m_live->slideIndex(), 0);   // what's live doesn't move
        QVERIFY(m_live->next());
        QCOMPARE(m_live->backgroundId(), asset);

        QVERIFY(m_services->removeService(easter));
        QVERIFY(m_live->serviceIdString().isEmpty());
        QCOMPARE(m_services->openTitle(), QStringLiteral("Christmas"));
    }

    // Another program changed the live item, and the operator reopened the live service, so
    // the live item stays as it's shown (#176). Renaming that service from its row while
    // another is open keeps it so; LiveState takes in only the stored order.
    void editingTheLiveServiceWhileAnotherIsOpenKeepsTheLiveItemAsShown()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addHeader(easter, "Welcome"));
        QVERIFY(m_services->goLive(0));
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();

        ServiceStore store(*m_songs->library());
        Service changed = *store.load(QUuid::fromString(easter));
        changed.items[0].title = QStringLiteral("Changed elsewhere");
        changed.items.move(0, 1);
        QVERIFY(store.save(changed).ok);
        QVERIFY(m_services->openService(easter));   // the live item stays as it's shown
        QVERIFY(m_services->openService(christmas));

        QVERIFY(m_services->renameService(easter, "Easter Morning"));
        QCOMPARE(m_live->item().source->title, QStringLiteral("Amazing Grace"));
        QCOMPARE(m_live->serviceItems().size(), 2);
        QCOMPARE(m_live->serviceItems()[0].source->title, QStringLiteral("Welcome"));
        QCOMPARE(m_live->serviceItems()[1].source->title, QStringLiteral("Amazing Grace"));
    }

    // A re-import saved into a service that isn't open re-lists that service and keeps the
    // open one in view. If that service is live, LiveState loads its stored items. ServiceList
    // reloads and opens the open service, or a service the operator asked to see.
    void aReimportedServiceOpensOnlyWhenOpenOrAskedFor()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->goLive(0));
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->addHeader(christmas, "Welcome"));
        QSignalSpy viewChanged(m_services, &ServiceList::serviceChanged);

        // Saves a re-import the same way another part of the app does.
        ServiceStore store(*m_songs->library());
        Service updated = *store.load(QUuid::fromString(easter));
        updated.title = QStringLiteral("Easter (updated)");
        ServiceItem header;
        header.kind = ServiceItem::Kind::Header;
        header.title = QStringLiteral("Announcements");
        updated.items << header;
        QVERIFY(store.save(updated).ok);
        m_services->serviceReimported(easter, false);
        QCOMPARE(titles(m_services->services()), (QStringList{"Christmas", "Easter (updated)"}));
        QCOMPARE(m_live->serviceItems().size(), 2);
        QCOMPARE(m_live->serviceIdString(), easter);
        QCOMPARE(viewChanged.count(), 0);
        QCOMPARE(m_services->openId(), christmas);

        Service christmasUpdated = *store.load(QUuid::fromString(christmas));
        christmasUpdated.items.clear();
        QVERIFY(store.save(christmasUpdated).ok);
        m_services->serviceReimported(christmas, false);
        QCOMPARE(m_services->openId(), christmas);
        QVERIFY(m_services->items().isEmpty());

        m_services->serviceReimported(easter, true);
        QCOMPARE(m_services->openId(), easter);
        QCOMPARE(titles(m_services->items()), (QStringList{"Amazing Grace", "Announcements"}));
    }

    // The totals (#409) follow the service's items and the media library. A deleted video's
    // length is no longer known. A media library change that leaves every length the same
    // doesn't rebuild the list.
    void totalsFollowTheServiceAndTheMediaLibrary()
    {
        const QString still = importImage("Still");
        const QString unused = importImage("Unused");
        const QString clip = importFile(QStringLiteral(FIXTURES_DIR "/media/h264-320x180-30fps-2s.mp4"));
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QCOMPARE(m_services->totals(), QString());   // no service open
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QCOMPARE(m_services->totals(), QStringLiteral("0 items"));
        QVERIFY(m_services->addMedia(sunday, clip, "Clip", -1));
        QCOMPARE(m_services->totals(), QStringLiteral("1 item · 0:02 of media"));
        QVERIFY(m_services->addHeader(sunday, "Offering"));
        QVERIFY(m_services->addMedia(sunday, still, "Still", -1));
        QCOMPARE(m_services->totals(), QStringLiteral("2 items · 0:02 of media"));
        QCOMPARE(durations(), (QStringList{"0:02", "", ""}));
        // A media item's tile also shows the media's length (#407).
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("background").toMap().value("duration").toString(), QStringLiteral("0:02"));
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("background").toMap().value("kind").toString(), QStringLiteral("video"));
        QCOMPARE(m_services->slidesFor(2).value(0).toMap().value("background").toMap().value("duration").toString(), QString());
        QTRY_VERIFY(!m_services->preflightChecking());

        QSignalSpy viewChanged(m_services, &ServiceList::serviceChanged);
        QVERIFY(media->removeAsset(unused));
        QTRY_VERIFY(!m_services->preflightChecking());
        QCOMPARE(viewChanged.count(), 0);

        QVERIFY(media->removeAsset(clip));
        QVERIFY(viewChanged.count() > 0);
        QCOMPARE(m_services->totals(), QStringLiteral("2 items · media length unknown"));
        QCOMPARE(durations(), (QStringList{"", "", ""}));
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("background").toMap().value("duration").toString(), QString());
        QCOMPARE(m_services->slidesFor(0).value(0).toMap().value("background").toMap().value("kind").toString(), QString());

        QVERIFY(m_services->removeItem(sunday, m_services->items().value(0).toMap().value("id").toString()));
        QCOMPARE(m_services->totals(), QStringLiteral("1 item"));
    }

    // ServiceList saves a header's color (#412) with the service, and the header's row shows it.
    // Only a header has a color, and ServiceList accepts only a valid color. A refused edit
    // reports the reason and changes nothing.
    void aHeadersColorIsSavedAndShown()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        QVERIFY(m_services->addText(sunday, "Welcome", ""));
        const QString header = itemId(0), text = itemId(1);
        ServiceStore store(*m_songs->library());
        const auto storedColor = [&] { return store.load(QUuid::fromString(sunday))->items[0].color; };

        QVERIFY(m_services->setHeaderColor(sunday, header, "#4a90e2"));
        QCOMPARE(storedColor(), QStringLiteral("#4A90E2"));
        QCOMPARE(m_services->items().value(0).toMap().value("color").toString(), QStringLiteral("#4A90E2"));

        QVERIFY(!m_services->setHeaderColor(sunday, header, "blue"));
        QVERIFY2(m_services->report().contains("isn't a color"), qPrintable(m_services->report()));
        QVERIFY(!m_services->setHeaderColor(sunday, text, "#E05263"));
        QVERIFY2(m_services->report().contains("isn't a header"), qPrintable(m_services->report()));
        QCOMPARE(storedColor(), QStringLiteral("#4A90E2"));
        QCOMPARE(store.load(QUuid::fromString(sunday))->items[1].color, QString());

        QVERIFY(m_services->setHeaderColor(sunday, header, ""));
        QCOMPARE(storedColor(), QString());
        QCOMPARE(m_services->items().value(0).toMap().value("color").toString(), QString());
    }

    // Rename in the header settings menu renames the header (#412). ServiceList trims the title.
    // It refuses an empty title or an item that isn't a header.
    void aHeaderIsRenamed()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        QVERIFY(m_services->addText(sunday, "Welcome", ""));
        ServiceStore store(*m_songs->library());

        QVERIFY(m_services->renameHeader(sunday, itemId(0), "  Praise  "));
        QCOMPARE(store.load(QUuid::fromString(sunday))->items[0].title, QStringLiteral("Praise"));
        QCOMPARE(titles(m_services->items()), (QStringList{"Praise", "Welcome"}));

        QVERIFY(!m_services->renameHeader(sunday, itemId(0), "   "));
        QVERIFY(!m_services->renameHeader(sunday, itemId(1), "Hello"));
        QVERIFY2(m_services->report().contains("isn't a header"), qPrintable(m_services->report()));
        QCOMPARE(titles(m_services->items()), (QStringList{"Praise", "Welcome"}));
    }

    // A change to a header's color or title saves at once or not at all. If another program holds
    // the library, the setter reports it and leaves the header unchanged.
    void changingAHeaderWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        const QString header = itemId(0);
        QVERIFY(m_services->setHeaderColor(sunday, header, "#27AE60"));
        QTRY_VERIFY(!m_services->preflightChecking());
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->setHeaderColor(sunday, header, "#9B51E0"));
            QVERIFY2(m_services->report().contains("color wasn't changed")
                         && m_services->report().contains("in use by another program"),
                     qPrintable(m_services->report()));
            QVERIFY(!m_services->renameHeader(sunday, header, "Praise"));
            QVERIFY2(m_services->report().contains("wasn't renamed")
                         && m_services->report().contains("in use by another program"),
                     qPrintable(m_services->report()));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(other.releaseLock());
        }
        const ServiceItem stored = ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday))->items[0];
        QCOMPARE(stored.color, QStringLiteral("#27AE60"));
        QCOMPARE(stored.title, QStringLiteral("Worship"));
        QCOMPARE(m_services->items().value(0).toMap().value("color").toString(), QStringLiteral("#27AE60"));
        QCOMPARE(titles(m_services->items()), QStringList{"Worship"});
    }

    // Editing a text item updates its title and body in storage, in items(), and on the live
    // output when the item is live (#507). Empty titles fall back to "Text" or "Blank", matching
    // addText. Non-text items and closed services are refused.
    void aTextItemIsEditedAndUpdatesLiveOutput()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Welcome"));
        QVERIFY(m_services->addText(sunday, "Announcements", "Potluck Sunday"));
        QVERIFY(m_services->goLive(1));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Announcements"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Potluck Sunday"));
        ServiceStore store(*m_songs->library());
        const auto storedText = [&] { return store.load(QUuid::fromString(sunday))->items[1]; };

        QVERIFY(m_services->editText(sunday, itemId(1), "  Fellowship  ", "  Potluck at noon\nGym  "));
        QCOMPARE(storedText().title, QStringLiteral("Fellowship"));
        QCOMPARE(storedText().body, QStringLiteral("Potluck at noon\nGym"));
        QCOMPARE(m_services->items().value(1).toMap().value("title").toString(), QStringLiteral("Fellowship"));
        QCOMPARE(m_services->items().value(1).toMap().value("body").toString(), QStringLiteral("Potluck at noon\nGym"));
        QCOMPARE(m_live->songTitle(), QStringLiteral("Fellowship"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Potluck at noon\nGym"));

        // Empty title defaults to "Text" when body is non-empty, and "Blank" when body is empty.
        QVERIFY(m_services->editText(sunday, itemId(1), "   ", "Come join us"));
        QCOMPARE(storedText().title, QStringLiteral("Text"));
        QCOMPARE(storedText().body, QStringLiteral("Come join us"));
        QCOMPARE(m_live->currentText(), QStringLiteral("Come join us"));

        QVERIFY(m_services->editText(sunday, itemId(1), "", "   "));
        QCOMPARE(storedText().title, QStringLiteral("Blank"));
        QCOMPARE(storedText().body, QString());
        QCOMPARE(m_live->currentText(), QString());

        // Non-text items and closed services are refused.
        QVERIFY(!m_services->editText(sunday, itemId(0), "Changed", "Body"));
        QVERIFY2(m_services->report().contains("isn't a text item"), qPrintable(m_services->report()));
        QCOMPARE(store.load(QUuid::fromString(sunday))->items[0].title, QStringLiteral("Welcome"));

        const QString closed = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVERIFY(!m_services->editText(closed, itemId(1), "Other", "Text"));
        QCOMPARE(storedText().title, QStringLiteral("Blank"));
    }

    // Editing a text item saves at once or not at all when another program holds the library.
    void editingATextItemWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Announcements", "Potluck Sunday"));
        const QString text = itemId(0);
        QTRY_VERIFY(!m_services->preflightChecking());
        {
            OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            QVERIFY(!m_services->editText(sunday, text, "Changed", "New body"));
            QVERIFY2(m_services->report().contains("wasn't saved")
                         && m_services->report().contains("in use by another program"),
                     qPrintable(m_services->report()));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(other.releaseLock());
        }
        const ServiceItem stored = ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday))->items[0];
        QCOMPARE(stored.title, QStringLiteral("Announcements"));
        QCOMPARE(stored.body, QStringLiteral("Potluck Sunday"));
        QCOMPARE(m_services->items().value(0).toMap().value("title").toString(), QStringLiteral("Announcements"));
        QCOMPARE(m_services->items().value(0).toMap().value("body").toString(), QStringLiteral("Potluck Sunday"));
    }

    // In Show, the gear button on a header opens the header settings menu (#412). Choosing a color,
    // Rename or Remove calls ServiceList for the header the menu opened for. Only a header has the
    // gear button.
    void theHeadersGearOpensItsSettings()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        QVERIFY(m_services->addText(sunday, "Welcome", "Hello"));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(item(window, "gridHeaderSettings0")->isVisible());
        QVERIFY(!item(window, "gridHeaderSettings1")->isVisible());
        ServiceStore store(*m_songs->library());
        const auto stored = [&] { return store.load(QUuid::fromString(sunday))->items[0]; };
        auto *menu = window->findChild<QObject *>("headerMenu");
        QVERIFY(menu);

        click(window, "gridHeaderSettings0");
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("headerColorBlue"), "triggered"));
        QCOMPARE(stored().color, QStringLiteral("#4A90E2"));

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("headerRename"), "triggered"));
        auto *dialog = window->findChild<QObject *>("headerNameDialog");
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->findChild<QObject *>("nameField")->property("text").toString(), QStringLiteral("Worship"));
        dialog->findChild<QObject *>("nameField")->setProperty("text", "Praise");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(stored().title, QStringLiteral("Praise"));

        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("headerRemove"), "triggered"));
        QCOMPARE(titles(m_services->items()), QStringList{"Welcome"});

        // The menu acts on the service it opened for, so it closes when another service opens.
        QVERIFY(m_services->addHeader(sunday, "Offering"));
        click(window, "gridHeaderSettings1");
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("serviceId").toString(), sunday);
        QVERIFY(m_services->createService("Christmas"));
        QTRY_VERIFY(!menu->property("visible").toBool());
    }

    // A header's title has a contrast of 4.5:1 or more on every color in the menu.
    void aHeadersTitleIsReadableOnEachColor()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        QQuickWindow *window = activeOperatorWindow();
        click(window, "gridHeaderSettings0");
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        const QVariantList palette = theme->property("headerColors").value<QJSValue>().toVariant().toList();
        QVERIFY(!palette.isEmpty());
        int colors = 0;
        for (const QVariant &entry : palette) {
            const QString name = entry.toMap().value("name").toString();
            QObject *choice = window->findChild<QObject *>("headerColor" + name);
            QVERIFY2(choice, qPrintable(name));
            QVERIFY(QMetaObject::invokeMethod(choice, "triggered"));
            const QColor fill = choice->property("swatch").value<QColor>();
            QTRY_COMPARE(item(window, "gridHeaderFill0")->property("color").value<QColor>(), fill);
            QVERIFY(item(window, "gridHeaderFill0")->isVisible());
            const QColor text = item(window, "gridHeaderTitle0")->property("color").value<QColor>();
            QVERIFY2(contrastRatio(text, fill) >= 4.5,
                     qPrintable(QStringLiteral("%1: %2").arg(name).arg(contrastRatio(text, fill))));
            ++colors;
        }
        QCOMPARE(colors, palette.size());
    }

    // Smoke tests for both text-item edit entry points (#507): Show mode's Edit… header button
    // and the service item menu's Edit text… entry each open a pre-filled dialog that saves
    // through ServiceList::editText.
    void aTextItemCanBeEditedFromShowAndTheServiceMenu()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Announcements", "Potluck Sunday"));
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        QQuickWindow *window = activeOperatorWindow();
        ServiceStore store(*m_songs->library());
        const auto stored = [&] { return store.load(QUuid::fromString(sunday))->items[0]; };

        // Entry point 1: Show mode's Edit… button on a text item header.
        QVERIFY(item(window, "gridEdit0")->isVisible());
        QVERIFY(!item(window, "gridEdit1")->isVisible());
        click(window, "gridEdit0");
        QObject *gridDialog = window->findChild<QObject *>("textEditDialog");
        QVERIFY(gridDialog);
        QTRY_VERIFY(gridDialog->property("visible").toBool());
        QCOMPARE(gridDialog->findChild<QObject *>("nameField")->property("text").toString(),
                 QStringLiteral("Announcements"));
        QCOMPARE(gridDialog->findChild<QObject *>("bodyField")->property("text").toString(),
                 QStringLiteral("Potluck Sunday"));
        gridDialog->findChild<QObject *>("nameField")->setProperty("text", "Fellowship");
        gridDialog->findChild<QObject *>("bodyField")->setProperty("text", "Noon in gym");
        QVERIFY(QMetaObject::invokeMethod(gridDialog, "accept"));
        QTRY_VERIFY(!gridDialog->property("visible").toBool());
        QCOMPARE(stored().title, QStringLiteral("Fellowship"));
        QCOMPARE(stored().body, QStringLiteral("Noon in gym"));

        // Entry point 2: Service item context menu's Edit text… item.
        QObject *menu = window->findChild<QObject *>("itemMenu");
        QObject *editEntry = window->findChild<QObject *>("editTextItem");
        QVERIFY(menu && editEntry);

        m_services->select(1);   // header: disabled
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(!editEntry->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        m_services->select(0);   // text item: enabled and pre-filled
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(editEntry->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(editEntry, "triggered"));
        QObject *menuDialog = window->findChild<QObject *>("serviceNameDialog");
        QVERIFY(menuDialog);
        QTRY_VERIFY(menuDialog->property("visible").toBool());
        QCOMPARE(menuDialog->findChild<QObject *>("nameField")->property("text").toString(),
                 QStringLiteral("Fellowship"));
        QCOMPARE(menuDialog->findChild<QObject *>("bodyField")->property("text").toString(),
                 QStringLiteral("Noon in gym"));
        menuDialog->findChild<QObject *>("nameField")->setProperty("text", "Welcome");
        menuDialog->findChild<QObject *>("bodyField")->setProperty("text", "Glad you're here");
        QVERIFY(QMetaObject::invokeMethod(menuDialog, "accept"));
        QTRY_VERIFY(!menuDialog->property("visible").toBool());
        QCOMPARE(stored().title, QStringLiteral("Welcome"));
        QCOMPARE(stored().body, QStringLiteral("Glad you're here"));
    }

    // #387: setItemLowerThirdRoute overrides a lower-third item's output route, refreshes live
    // state when live, and ServicePane's Show on submenu reaches it.
    void lowerThirdItemRouteOverrideAndMenuSmoke()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Speaker", "Pastor Jane Doe"));
        QVERIFY(m_services->addHeader(sunday, "Welcome"));
        const QString textId = itemId(0);
        const QString ltId = builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces);

        // Before picking a lower-third template, usesLowerThird is false.
        QVERIFY(!m_services->items()[0].toMap().value("usesLowerThird").toBool());
        QVERIFY(m_services->setItemTemplate(sunday, textId, ltId));
        QVERIFY(m_services->items()[0].toMap().value("usesLowerThird").toBool());
        QCOMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QString());
        QCOMPARE(m_services->items()[0].toMap().value("templateLowerThirdRoute").toString(), QStringLiteral("both"));

        // Taking the item live and changing its route updates LiveState immediately.
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Both);
        QVERIFY(m_services->setItemLowerThirdRoute(sunday, textId, "livestream"));
        QCOMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QStringLiteral("livestream"));
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Livestream);
        QVERIFY(!m_services->setItemLowerThirdRoute(sunday, textId, "stage"));   // invalid refused
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Livestream);
        QVERIFY(m_services->setItemLowerThirdRoute(sunday, textId, ""));   // back to template default
        QCOMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QString());
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Both);

        // UI smoke test: Show on submenu in itemMenu is enabled for lower-third items, disabled
        // for others, and sets/resets the override.
        QQuickWindow *window = activeOperatorWindow();
        QObject *menu = window->findChild<QObject *>("itemMenu");
        QObject *routeMenu = window->findChild<QObject *>("itemLowerThirdRouteMenu");
        QObject *routeBoth = window->findChild<QObject *>("itemRoute_both");
        QObject *routeMain = window->findChild<QObject *>("itemRoute_main");
        QObject *routeStream = window->findChild<QObject *>("itemRoute_livestream");
        QObject *routeDefault = window->findChild<QObject *>("itemRouteDefault");
        QVERIFY(menu && routeMenu && routeBoth && routeMain && routeStream && routeDefault);

        m_services->select(1);   // header: disabled
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(!routeMenu->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());

        m_services->select(0);   // lower-third text item: enabled, every menu item reaches ServiceList
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(routeMenu->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(routeStream, "triggered"));
        QTRY_COMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QStringLiteral("livestream"));
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Livestream);
        QVERIFY(QMetaObject::invokeMethod(routeMain, "triggered"));
        QTRY_COMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QStringLiteral("main"));
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Main);
        QVERIFY(QMetaObject::invokeMethod(routeBoth, "triggered"));
        QTRY_COMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QStringLiteral("both"));
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Both);
        QVERIFY(QMetaObject::invokeMethod(routeDefault, "triggered"));
        QTRY_COMPARE(m_services->items()[0].toMap().value("lowerThirdRoute").toString(), QString());
        QCOMPARE(m_live->lowerThird().route, LowerThirdRoute::Both);
    }

    // The item's planned length in this service (#562). Rows give the operator's length and
    // Planning Center's length separately. After an edit, the stage's reading of the live item
    // updates and the slide doesn't move.
    void anItemsPlannedLengthIsSetAndGivenBack()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        const QString welcome = itemId(0);
        ServiceStore store(*m_songs->library());
        Service imported = *store.load(QUuid::fromString(sunday));
        imported.items[0].importSnapshot = {{"lengthSeconds", 300}};
        QVERIFY(store.save(imported).ok);
        QVERIFY(m_services->openService(sunday));
        const auto row = [&](const char *field) { return m_services->items()[0].toMap().value(field); };
        const auto planned = [&] { return m_live->itemTiming().plannedSeconds; };
        QCOMPARE(row("plannedSeconds").toInt(), 300);
        QCOMPARE(row("ownPlannedSeconds").toInt(), 0);
        QCOMPARE(row("importedLength").toString(), QStringLiteral("5:00"));

        QVERIFY(m_services->goLive(0));
        const QDateTime started = m_live->itemTiming().startedAt;
        QCOMPARE(planned(), 300);
        QVERIFY(m_services->setItemPlannedLength(sunday, welcome, 240));
        QCOMPARE(row("plannedSeconds").toInt(), 240);
        QCOMPARE(row("ownPlannedSeconds").toInt(), 240);
        QCOMPARE(row("importedLength").toString(), QStringLiteral("5:00"));
        QCOMPARE(plannedSeconds(store.load(QUuid::fromString(sunday))->items[0]), 240);
        QCOMPARE(planned(), 240);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_live->itemTiming().startedAt, started);

        for (const int bad : {-1, 24 * 60 * 60 + 1}) {
            QVERIFY(!m_services->setItemPlannedLength(sunday, welcome, bad));
            QVERIFY2(m_services->report().contains("24 hours"), qPrintable(m_services->report()));
        }
        QVERIFY(!m_services->setItemPlannedLength(sunday, itemId(1), 60));
        QVERIFY2(m_services->report().contains("header"), qPrintable(m_services->report()));
        QCOMPARE(planned(), 240);

        QVERIFY(m_services->setItemPlannedLength(sunday, welcome, 0));   // back to Planning Center's
        QCOMPARE(row("plannedSeconds").toInt(), 300);
        QCOMPARE(row("ownPlannedSeconds").toInt(), 0);
        QCOMPARE(planned(), 300);
    }

    void settingAPlannedLengthWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_services->setItemPlannedLength(sunday, itemId(0), 240));
        QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QCOMPARE(m_services->items()[0].toMap().value("plannedSeconds").toInt(), 0);

        // The dialog stays open to try again, so the report goes once that works.
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->setItemPlannedLength(sunday, itemId(0), 240));
        QCOMPARE(m_services->report(), QString());
    }

    // The item's slide timer (#377). An edit of the live item's timer reaches the live copy, and nothing
    // on screen changes.
    void anItemsSlideTimerIsSetAndRemoved()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        QVERIFY(m_services->addHeader(sunday, "Worship"));
        const QString welcome = itemId(0);
        const auto row = [&](const char *field) { return m_services->items()[0].toMap().value(field); };
        const auto stored = [&] {
            const auto service = ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday));
            return overrides::slideAdvance(service->items[0].overrides);
        };
        const auto live = [&] { return overrides::slideAdvance(m_live->item().source->overrides); };
        QCOMPARE(row("advanceSeconds").toInt(), 0);
        QCOMPARE(row("advanceThen").toString(), QStringLiteral("stay"));
        QCOMPARE(row("advanceText").toString(), QString());

        QVERIFY(m_services->goLive(0));
        const Content content = m_live->content();
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);
        const SlideAdvance loop{10, SlideAdvance::Then::StartOver};
        QVERIFY(m_services->setItemAdvance(sunday, welcome, 10, "startOver"));
        QCOMPARE(row("advanceSeconds").toInt(), 10);
        QCOMPARE(row("advanceThen").toString(), QStringLiteral("startOver"));
        QCOMPARE(row("advanceText").toString(), QStringLiteral("Each slide stays for 10 seconds, then it starts over"));
        QCOMPARE(stored(), loop);
        QCOMPARE(live(), loop);

        for (const int bad : {-1, 3601}) {
            QVERIFY(!m_services->setItemAdvance(sunday, welcome, bad, "stay"));
            QVERIFY2(m_services->report().contains("1 hour"), qPrintable(m_services->report()));
        }
        QVERIFY(!m_services->setItemAdvance(sunday, welcome, 10, "explode"));
        QVERIFY(!m_services->setItemAdvance(sunday, itemId(1), 10, "stay"));
        QVERIFY2(m_services->report().contains("header"), qPrintable(m_services->report()));
        QCOMPARE(stored(), loop);

        QVERIFY(m_services->setItemAdvance(sunday, welcome, 0, "startOver"));
        QCOMPARE(row("advanceSeconds").toInt(), 0);
        QCOMPARE(stored(), std::nullopt);
        QCOMPARE(live(), std::nullopt);
        QCOMPARE(m_live->content(), content);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(wentLive.count(), 0);
    }

    void settingASlideTimerWhileTheLibraryIsBusyFailsAtOnce()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_services->setItemAdvance(sunday, itemId(0), 10, "stay"));
        QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QCOMPARE(m_services->items()[0].toMap().value("advanceSeconds").toInt(), 0);

        QVERIFY(other.releaseLock());
        QVERIFY(m_services->setItemAdvance(sunday, itemId(0), 10, "stay"));
        QCOMPARE(m_services->report(), QString());
    }

    // One slide of an item with a slide timer stays for its own time (#602), whatever kind of item it is.
    void aSlidesOwnTimeIsSetAndRemoved_data()
    {
        QTest::addColumn<int>("item");
        QTest::addColumn<int>("slide");
        QTest::newRow("a deck's slide") << 0 << 1;
        QTest::newRow("a song's slide") << 1 << 1;
        QTest::newRow("a text's slide") << 2 << 0;
    }

    void aSlidesOwnTimeIsSetAndRemoved()
    {
        QFETCH(int, item);
        QFETCH(int, slide);
        const QString sunday = deckSongAndText();
        const QString id = itemId(item);
        const auto own = [&](int n) { return slideField(item, n, "ownTime").toString(); };
        const auto stored = [&] {
            return ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday))->items[item].overrides["advance"].toObject();
        };
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "startOver"));
        const QJsonObject before = stored();
        QCOMPARE(before, (QJsonObject{{"seconds", 10}, {"then", "startOver"}}));   // as #377 stores it
        QCOMPARE(own(slide), QString());
        QCOMPARE(slideField(item, slide, "ownSeconds").toInt(), 0);
        QVERIFY(m_services->goLive(item, slide));
        const Content content = m_live->content();
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);

        const QString key = slideField(item, slide, "itemSlideKey").toString();
        QVERIFY(!key.isEmpty());
        QVERIFY2(m_services->setSlideTime(sunday, id, {key}, 20), qPrintable(m_services->report()));
        QCOMPARE(own(slide), QStringLiteral("0:20"));
        QCOMPARE(slideField(item, slide, "ownSeconds").toInt(), 20);
        QCOMPARE(itemField(item, "advanceText"),
                 QStringLiteral("Slides stay for 10 seconds, some have their own time, then it starts over"));
        for (int n = 0; n < m_services->slidesFor(item).size(); ++n)
            QCOMPARE(own(n), n == slide ? QStringLiteral("0:20") : QString());
        QCOMPARE(overrides::ownSlideSeconds(m_live->item().source->overrides, key), 20);

        // Changing the item's length doesn't change the slide's own time.
        QVERIFY(m_services->setItemAdvance(sunday, id, 8, "startOver"));
        QCOMPARE(own(slide), QStringLiteral("0:20"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "startOver"));

        QVERIFY(m_services->setSlideTime(sunday, id, {key}, 0));
        QCOMPARE(own(slide), QString());
        QCOMPARE(itemField(item, "advanceText"), QStringLiteral("Each slide stays for 10 seconds, then it starts over"));
        QCOMPARE(stored(), before);

        QVERIFY(m_services->setSlideTime(sunday, id, {key}, 3600));
        QCOMPARE(own(slide), QStringLiteral("1:00:00"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 0, "stay"));   // removes the timer, and this with it
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "startOver"));
        QCOMPARE(own(slide), QString());
        QCOMPARE(m_live->content(), content);
        QCOMPARE(wentLive.count(), 0);
    }

    void severalSlidesGetOneTimeTogether()
    {
        const QString sunday = deckSongAndText();
        QVERIFY(m_services->setItemAdvance(sunday, itemId(1), 10, "stay"));
        const QStringList keys{slideField(1, 0, "itemSlideKey").toString(), slideField(1, 2, "itemSlideKey").toString()};
        QVERIFY(m_services->setSlideTime(sunday, itemId(1), keys, 20));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 20);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 2, "ownSeconds").toInt(), 20);
        QVERIFY(m_services->setSlideTime(sunday, itemId(1), keys, 0));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 2, "ownSeconds").toInt(), 0);
    }

    void aSlidesOwnTimeIsRefusedWithAReason()
    {
        const QString sunday = deckSongAndText();
        const QString deck = itemId(0);
        const QString key = slideField(0, 0, "itemSlideKey").toString();
        const auto refuses = [&](const QString &id, const QStringList &keys, int seconds, const char *why) {
            return !m_services->setSlideTime(sunday, id, keys, seconds) && m_services->report().contains(why);
        };
        QVERIFY2(refuses(deck, {key}, 20, "no slide timer"), qPrintable(m_services->report()));
        QVERIFY(m_services->setItemAdvance(sunday, deck, 10, "stay"));
        for (const int bad : {-1, 3601})
            QVERIFY2(refuses(deck, {key}, bad, "1 hour"), qPrintable(m_services->report()));
        const QString gone = slideKey(QUuid::fromString(deck), 99);
        QVERIFY2(refuses(deck, {gone}, 20, "no longer"), qPrintable(m_services->report()));
        QVERIFY2(refuses(deck, {key, gone}, 20, "no longer"), qPrintable(m_services->report()));
        QVERIFY2(refuses(deck, {}, 20, "no longer"), qPrintable(m_services->report()));
        QCOMPARE(slideField(0, 0, "ownSeconds").toInt(), 0);
    }

    void settingASlidesTimeWhileTheLibraryIsBusyFailsAtOnce()
    {
        const QString sunday = deckSongAndText();
        QVERIFY(m_services->setItemAdvance(sunday, itemId(0), 10, "stay"));
        const QString key = slideField(0, 0, "itemSlideKey").toString();
        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_services->setSlideTime(sunday, itemId(0), {key}, 20));
        QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QCOMPARE(slideField(0, 0, "ownSeconds").toInt(), 0);
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->setSlideTime(sunday, itemId(0), {key}, 20));
        QCOMPARE(m_services->report(), QString());
    }

    // After an edit to the song, a time can name a slide that no longer exists. Edits of the timer keep that
    // time, because the slide can come back. Only No Slide Timer removes it.
    void aTimeStaysWhileItsSlideIsGone()
    {
        const QString sunday = deckSongAndText();
        const QString id = itemId(1);
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "stay"));
        const Song whole = *m_songs->loadSong(QUuid::fromString(itemField(1, "songId")));
        QVERIFY(whole.groups.size() == 2 && whole.groups[0].slides.size() == 2);
        const QString first = slideKey(whole.groups[0].id, 0), second = slideKey(whole.groups[0].id, 1);
        QVERIFY2(m_services->setSlideTime(sunday, id, {second}, 20), qPrintable(m_services->report()));

        const auto save = [&](Song song) { return m_songs->saveSong(song).ok; };
        Song shorter = whole;
        shorter.groups[0].slides.removeLast();
        QVERIFY(save(shorter));
        QCOMPARE(m_services->slidesFor(1).size(), 2);
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 0);
        QVERIFY(!itemField(1, "advanceText").contains("own time"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 12, "stay"));
        QVERIFY(m_services->setSlideTime(sunday, id, {first}, 5));

        QVERIFY(save(whole));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 5);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 20);

        QVERIFY(save(shorter));
        QVERIFY(m_services->setItemAdvance(sunday, id, 0, "stay"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "stay"));
        QVERIFY(save(whole));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 0);
    }

    // A slide runs a saved macro when it goes live (#604), whatever kind of item it's in. tst_slidemacro tests when.
    void aSlidesMacroIsSetAndRemoved_data()
    {
        aSlidesOwnTimeIsSetAndRemoved_data();
    }

    void aSlidesMacroIsSetAndRemoved()
    {
        QFETCH(int, item);
        QFETCH(int, slide);
        const QString sunday = deckSongAndText();
        const QString id = itemId(item);
        const Macro sermon{.id = QUuid::createUuid(), .name = "Sermon Start", .steps = {{"show_black"}}};
        const QString macroId = sermon.id.toString(QUuid::WithoutBraces);
        m_live->setMacros({sermon});
        const auto stored = [&] {
            return ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday))->items[item].overrides;
        };
        const QJsonObject before = stored();
        QVERIFY(m_services->goLive(item, slide));
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);
        QSignalSpy ran(m_live, &LiveState::slideMacroRan);

        const QString key = slideField(item, slide, "itemSlideKey").toString();
        QVERIFY2(m_services->setSlideMacro(sunday, id, {key}, macroId, "Sermon Start"), qPrintable(m_services->report()));
        for (int n = 0; n < m_services->slidesFor(item).size(); ++n)
            QCOMPARE(slideField(item, n, "macro").toMap(),
                     n == slide ? (QVariantMap{{"id", macroId}, {"name", "Sermon Start"}}) : QVariantMap());
        // Choosing it for the live slide runs nothing. Taking the slide live again later does.
        QCOMPARE(ran.count(), 0);
        QCOMPARE(wentLive.count(), 0);
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
        const int other = item == 2 ? 0 : 2;
        QVERIFY(m_services->goLive(other, 0));
        QCOMPARE(ran.count(), 0);
        QVERIFY(m_services->goLive(item, slide));
        QCOMPARE(ran.count(), 1);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);

        QVERIFY(m_services->setSlideMacro(sunday, id, {key}, {}, {}));
        QCOMPARE(slideField(item, slide, "macro").toMap(), QVariantMap());
        QCOMPARE(stored(), before);
    }

    void severalSlidesGetOneMacroTogether()
    {
        const QString sunday = deckSongAndText();
        const QString macroId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QStringList keys{slideField(1, 0, "itemSlideKey").toString(), slideField(1, 2, "itemSlideKey").toString()};
        QVERIFY(m_services->setSlideMacro(sunday, itemId(1), keys, macroId, "Sermon Start"));
        const auto chosen = [&](int slide) { return slideField(1, slide, "macro").toMap().value("id").toString(); };
        QCOMPARE(chosen(0), macroId);
        QCOMPARE(chosen(1), QString());
        QCOMPARE(chosen(2), macroId);
    }

    void aSlidesMacroIsRefusedWithAReason()
    {
        const QString sunday = deckSongAndText();
        const QString deck = itemId(0);
        const QString key = slideField(0, 0, "itemSlideKey").toString();
        const QString macroId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto refuses = [&](const QStringList &keys, const QString &macro, const char *why) {
            return !m_services->setSlideMacro(sunday, deck, keys, macro, "Sermon Start") && m_services->report().contains(why);
        };
        QVERIFY2(refuses({key}, "launch", "isn't a macro"), qPrintable(m_services->report()));
        const QString gone = slideKey(QUuid::fromString(deck), 99);
        QVERIFY2(refuses({key, gone}, macroId, "no longer"), qPrintable(m_services->report()));
        QVERIFY2(refuses({}, macroId, "no longer"), qPrintable(m_services->report()));
        QCOMPARE(slideField(0, 0, "macro").toMap(), QVariantMap());

        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY2(refuses({key}, macroId, "in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->setSlideMacro(sunday, deck, {key}, macroId, "Sermon Start"));
        QCOMPARE(m_services->report(), QString());
    }

private:
    QVariant slideField(int item, int slide, const char *field) const
    {
        return m_services->slidesFor(item).value(slide).toMap().value(field);
    }
    QString itemId(int index) const { return m_services->items().value(index).toMap().value("id").toString(); }

    // Each item's `duration`, in order.
    QStringList durations() const
    {
        QStringList out;
        for (const QVariant &item : m_services->items())
            out << item.toMap().value("duration").toString();
        return out;
    }

    // Imports a solid-colour image named `title` and returns its asset id.
    QString importImage(const QString &title)
    {
        auto *media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        QTemporaryDir in;
        QImage image(16, 9, QImage::Format_RGB32);
        image.fill(QColor::fromHsv((media->assets().size() * 47) % 360, 255, 255));
        const QString file = in.filePath(title + ".png");
        if (!image.save(file))
            qFatal("couldn't write the test image");
        return importFile(file);
    }
};

QTEST_MAIN(ServiceEditsTest)
#include "tst_serviceedits.moc"
