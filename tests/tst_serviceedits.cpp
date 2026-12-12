#include "library/medialibrary.h"
#include "live/livestate.h"
#include "service/servicestore.h"

#include <QElapsedTimer>
#include <QImage>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "operatorharness.h"
#include "otherprogram.h"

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

// Service-level edits from a sidebar row's menu (#466): rename, default background, delete,
// Check media and a Planning Center re-import act on the row's service, open or not, and
// leave the open service, and what the pane shows, alone.
class ServiceEditsTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Renaming, setting the default background and deleting a service that isn't open change
    // it as stored.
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
        QCOMPARE(store.load(QUuid::fromString(easter))->defaultBackground, QUuid::fromString(asset));
        // The row carries what its menu needs.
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

        // The open service, as shown and as stored, is untouched.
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

    // A service the library no longer has (another program deleted it while its row's
    // menu was up) is reported, and nothing changes.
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

    // The live service needn't be open. Its new default background fills an empty
    // layer on the next slide, and deleting it stops Next at the end of the live item.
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

    // A re-import saved into a service that isn't open lists it again and leaves the
    // open one in view; LiveState takes in its stored items when it's the live one. The open
    // service, or one the operator asked to see, is reloaded and opened.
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

        // What a re-import saves, as another part of the app does.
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

private:
    // Imports a solid-colour image named `title`; its asset id.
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
};

QTEST_MAIN(ServiceEditsTest)
#include "tst_serviceedits.moc"
