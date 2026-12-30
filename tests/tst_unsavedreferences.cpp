#include "testbibles.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/unsavedreferences.h"
#include "live/livestate.h"
#include "scripture/biblelibrary.h"
#include "scripture/usfx.h"
#include "service/servicestore.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;
using Why = UnsavedReferences::Why;

// Tests the references typed for readings and not saved (#635), and when ServiceList drops their messages.
class UnsavedReferencesTest : public QObject
{
    Q_OBJECT

    // The message for `typed`, which was typed for the live reading "Acts 8:36".
    static QString liveMessage(const QString &typed, const QString &title = "Acts 8:36")
    {
        return QString("The reference \"%1\" for the reading \"%2\" wasn't saved: its reading is live. "
                       "Type it again and press Return to show it.").arg(typed, title);
    }

    // Writes the tiny synthetic Bible to `path` as the KJV, and returns the path.
    static QString buildBibles(const QString &path)
    {
        QFile usfx(QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"));
        if (!usfx.open(QIODevice::ReadOnly) || !writeTestBibles(path, {{"KJV", importUsfx(usfx)}}).isEmpty())
            qFatal("couldn't write the test Bible");
        return path;
    }

    // The service list on a new library, with the service "Sunday" open. The service has two readings. "Acts
    // 8:36" is live, and "Acts 8:38" is not.
    struct Sunday {
        explicit Sunday(const QString &folder) : bibles(&songs, buildBibles(folder + "-bibles.sqlite"))
        {
            services.followBibles(&bibles);
            const bool ready = songs.openLibrary(folder) && services.createService("Sunday")
                && services.addScripture(services.openId(), "Acts 8:36") && services.addScripture(services.openId(), "Acts 8:38")
                && services.goLive(0);
            if (!ready || live.itemIdString() != field(0, "id"))
                qFatal("couldn't take the test reading live");
            id = services.openId();
            reading = field(0, "id");
        }
        QString field(int index, const char *name) const { return services.items().value(index).toMap().value(name).toString(); }
        // The Reading tab drops `typed`, which was typed for the reading at `index`.
        void drop(int index, const QString &typed)
        {
            services.reportUnsavedReference(services.openId(), field(index, "id"), field(index, "title"), typed);
        }

        SongLibrary songs;
        BibleLibrary bibles;
        LiveState live;
        ServiceList services{&songs, &live};
        QString id, reading;
    };

    QString newLibrary() { return m_dir.filePath(QString::number(++m_libraries)); }

    QTemporaryDir m_dir;
    int m_libraries = 0;

private slots:
    void eachReasonHasItsMessage_data()
    {
        QTest::addColumn<int>("why");
        QTest::addColumn<QString>("message");
        const auto row = [](const char *name, Why why, const QString &end) {
            QTest::newRow(name) << int(why) << "The reference \"Acts 8:3\" for the reading \"Acts 8:36\" " + end;
        };
        row("live", Why::Live, "wasn't saved: its reading is live. Type it again and press Return to show it.");
        row("removed", Why::ReadingRemoved, "wasn't saved: its reading was removed.");
        row("another service", Why::ServiceOpened, "wasn't saved: another service was opened.");
        row("closed library", Why::LibraryClosed, "wasn't saved: the library was closed.");
        row("failed save", Why::SaveFailed, "couldn't be saved.");
    }
    void eachReasonHasItsMessage()
    {
        QFETCH(int, why);
        QFETCH(QString, message);
        UnsavedReferences unsaved;
        QSignalSpy changed(&unsaved, &UnsavedReferences::changed);
        QCOMPARE(unsaved.text(), QString());
        unsaved.add(QUuid::createUuid(), QUuid::createUuid(), "Acts 8:36", " Acts 8:3 ", Why(why));
        QCOMPARE(unsaved.text(), message);
        QCOMPARE(changed.count(), 1);
        unsaved.clear();
        QCOMPARE(unsaved.text(), QString());
        QCOMPARE(changed.count(), 2);
    }

    // The last reference typed for a reading replaces the one before. The messages for two readings both
    // show. Saving a reference for one reading removes only that reading's message.
    void eachReadingKeepsItsLastTypedReference()
    {
        const QUuid service = QUuid::createUuid(), first = QUuid::createUuid(), second = QUuid::createUuid();
        UnsavedReferences unsaved;
        unsaved.add(service, first, "Acts 8:36", "Acts 8:3", Why::Live);
        unsaved.add(service, second, "Acts 8:38", "Acts 8:40", Why::Live);
        unsaved.add(service, first, "Acts 8:36", "Acts 8:37", Why::Live);
        QCOMPARE(unsaved.text(), liveMessage("Acts 8:40", "Acts 8:38") + u'\n' + liveMessage("Acts 8:37"));
        unsaved.saved(second);
        QCOMPARE(unsaved.text(), liveMessage("Acts 8:37"));
    }

    // Removing a reading removes its message only if the reading was live, because only that message asks the
    // operator to type the reference again.
    void onlyALiveReadingsMessageGoesWithIt_data()
    {
        QTest::addColumn<int>("why");
        QTest::addColumn<bool>("goes");
        QTest::newRow("live") << int(Why::Live) << true;
        QTest::newRow("removed") << int(Why::ReadingRemoved) << false;
        QTest::newRow("another service") << int(Why::ServiceOpened) << false;
        QTest::newRow("closed library") << int(Why::LibraryClosed) << false;
        QTest::newRow("failed save") << int(Why::SaveFailed) << false;
    }
    void onlyALiveReadingsMessageGoesWithIt()
    {
        QFETCH(int, why);
        QFETCH(bool, goes);
        ServiceItem reading;
        reading.id = QUuid::createUuid();
        reading.kind = ServiceItem::Kind::Scripture;
        Service service;
        service.id = QUuid::createUuid();
        service.items = {reading};
        UnsavedReferences unsaved;
        unsaved.add(service.id, reading.id, "Acts 8:36", "Acts 8:3", Why(why));
        const QString message = unsaved.text();
        unsaved.serviceStored(service);
        QCOMPARE(unsaved.text(), message);
        unsaved.serviceRemoved(QUuid::createUuid());
        QCOMPARE(unsaved.text(), message);
        service.items[0].kind = ServiceItem::Kind::Placeholder;   // a re-import can change the kind and keep the id
        unsaved.serviceStored(service);
        QCOMPARE(unsaved.text(), goes ? QString() : message);

        unsaved.add(service.id, reading.id, "Acts 8:36", "Acts 8:3", Why(why));
        unsaved.serviceRemoved(service.id);
        QCOMPARE(unsaved.text(), goes ? QString() : message);
    }

    // No report replaces the message, and closing the report leaves it. The message changes nothing on screen.
    void aReportLeavesTheMessage()
    {
        Sunday sunday(newLibrary());
        const LiveItem before = sunday.live.item();
        sunday.drop(0, "Acts 8:3");
        QCOMPARE(sunday.services.unsavedReferences(), liveMessage("Acts 8:3"));
        QCOMPARE(sunday.services.report(), QString());
        QVERIFY(!sunday.services.setReadingReference(sunday.id, sunday.reading, "Ju 3"));
        QVERIFY(!sunday.services.report().isEmpty());
        sunday.services.clearReport();
        QCOMPARE(sunday.services.unsavedReferences(), liveMessage("Acts 8:3"));
        QCOMPARE(sunday.live.item(), before);
        sunday.services.clearUnsavedReferences();
        QCOMPARE(sunday.services.unsavedReferences(), QString());
    }

    void savingAReferenceTakesItsMessageAway()
    {
        Sunday sunday(newLibrary());
        sunday.drop(0, "Acts 8:3");
        QVERIFY(sunday.services.setReadingReference(sunday.id, sunday.field(1, "id"), "Acts 8:39"));
        QCOMPARE(sunday.services.unsavedReferences(), liveMessage("Acts 8:3"));
        QVERIFY(sunday.services.setReadingReference(sunday.id, sunday.reading, "Acts 8:37"));
        QCOMPARE(sunday.services.unsavedReferences(), QString());
    }

    void theMessageStaysWhenSomethingElseOpens()
    {
        Sunday sunday(newLibrary());
        sunday.drop(0, "Acts 8:3");
        QVERIFY(sunday.services.createService("Christmas"));
        QCOMPARE(sunday.services.unsavedReferences(), liveMessage("Acts 8:3"));
        QVERIFY(sunday.services.renameService(sunday.id, "Easter"));
        QVERIFY(sunday.services.openService(sunday.id));
        QCOMPARE(sunday.services.unsavedReferences(), liveMessage("Acts 8:3"));
        QVERIFY(sunday.songs.openLibrary(newLibrary()));
        QCOMPARE(sunday.services.unsavedReferences(), liveMessage("Acts 8:3"));
    }

    void theMessageGoesWithItsLiveReading_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : {"removed", "re-imported without it", "re-imported as another kind", "service deleted"})
            QTest::newRow(how) << QString(how);
    }
    void theMessageGoesWithItsLiveReading()
    {
        QFETCH(QString, how);
        Sunday sunday(newLibrary());
        sunday.drop(0, "Acts 8:3");
        if (how == "removed") {
            QVERIFY(sunday.services.removeItem(sunday.id, sunday.reading));
        } else if (how == "service deleted") {
            QVERIFY(sunday.services.createService("Christmas"));
            QVERIFY(sunday.services.removeService(sunday.id));
        } else {
            QVERIFY(sunday.services.createService("Christmas"));
            ServiceStore store(*sunday.songs.library());
            std::optional<Service> service = store.load(QUuid::fromString(sunday.id));
            QVERIFY(service);
            if (how == "re-imported without it")
                service->items.removeFirst();
            else
                service->items[0].kind = ServiceItem::Kind::Placeholder;
            QVERIFY(store.save(*service).ok);
            sunday.services.serviceReimported(sunday.id, false);
        }
        QCOMPARE(sunday.services.unsavedReferences(), QString());
    }

    // What was typed for an item that a re-import made another kind is reported as typed for a removed reading.
    void anItemThatIsNoLongerAReadingCountsAsRemoved()
    {
        Sunday sunday(newLibrary());
        ServiceStore store(*sunday.songs.library());
        std::optional<Service> service = store.load(QUuid::fromString(sunday.id));
        QVERIFY(service);
        service->items[0].kind = ServiceItem::Kind::Placeholder;
        QVERIFY(store.save(*service).ok);
        sunday.services.serviceReimported(sunday.id, true);
        sunday.drop(0, "Acts 8:3");
        QVERIFY2(sunday.services.unsavedReferences().endsWith("its reading was removed."),
                 qPrintable(sunday.services.unsavedReferences()));
    }
};

QTEST_MAIN(UnsavedReferencesTest)
#include "tst_unsavedreferences.moc"
