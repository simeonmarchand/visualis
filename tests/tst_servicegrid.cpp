#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "song/song.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "otherprogram.h"
#include "testkeychain.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The whole service in Show mode (#155): every item's slides under its header, packed into
// rows of tiles, with headers the operator can collapse for the session.
class ServiceGridTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }

    void init()
    {
        QVERIFY(m_dir.isValid());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(m_songs && m_live && m_services);
        ++m_libraries;
        QVERIFY(m_songs->openLibrary(libraryFolder()));
    }

    void cleanup() { m_engine.reset(); }

    // Each item's slides, as LiveState steps them, whichever item is selected.
    void slidesForGivesEachItemsSlides()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(makeSong("Amazing Grace", {"Amazing grace", "How sweet the sound"})));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        m_services->select(1);

        QCOMPARE(texts(m_services->slidesFor(0)), (QStringList{"Amazing grace", "How sweet the sound"}));
        QCOMPARE(texts(m_services->slidesFor(1)), QStringList{"Good morning"});
        QCOMPARE(m_services->slidesFor(0).first().toMap().value("groupLabel").toString(), QStringLiteral("Verse 1"));
        QVERIFY(m_services->slidesFor(2).isEmpty());
        QVERIFY(m_services->slidesFor(-1).isEmpty());
    }

    void collapsingAnItemListsIt()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QVERIFY(m_services->addText(m_services->openId(), "Offering", "Give"));
        const QString welcome = itemId(0);
        QSignalSpy changed(m_services, &ServiceList::collapsedChanged);

        m_services->setCollapsed(welcome, true);
        QCOMPARE(m_services->collapsed(), QStringList{welcome});
        QCOMPARE(changed.size(), 1);

        m_services->setCollapsed(welcome, true);   // already collapsed
        QCOMPARE(changed.size(), 1);

        m_services->setCollapsed(welcome, false);
        QVERIFY(m_services->collapsed().isEmpty());
        QCOMPARE(changed.size(), 2);
    }

    // An id the open service doesn't have (gone, or another service's) changes nothing.
    void collapsingAnItemNotInTheServiceDoesNothing()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QSignalSpy changed(m_services, &ServiceList::collapsedChanged);

        m_services->setCollapsed(QUuid::createUuid().toString(QUuid::WithoutBraces), true);
        m_services->setCollapsed("not-an-id", true);
        QVERIFY(m_services->collapsed().isEmpty());
        QCOMPARE(changed.size(), 0);
    }

    // The list is the open service's: opening another shows that one's, and coming back
    // finds the first as it was left, for the rest of the session.
    void eachServiceKeepsItsOwnCollapsedItems()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        const QString welcome = itemId(0);
        m_services->setCollapsed(welcome, true);
        QSignalSpy changed(m_services, &ServiceList::collapsedChanged);

        QVERIFY(m_services->createService("Wednesday"));
        QVERIFY(m_services->collapsed().isEmpty());
        QCOMPARE(changed.size(), 1);

        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_services->collapsed(), QStringList{welcome});
        QCOMPARE(changed.size(), 2);
    }

    void aMovedItemStaysCollapsed()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", "Good morning"));
        QVERIFY(m_services->addText(m_services->openId(), "Offering", "Give"));
        const QString welcome = itemId(0);
        m_services->setCollapsed(welcome, true);

        QVERIFY(m_services->moveItem(0, 1));
        QCOMPARE(itemId(1), welcome);
        QCOMPARE(m_services->collapsed(), QStringList{welcome});
    }

    // Collapsing is never saved: it works while another program holds the library, and the
    // next session starts with everything open.
    void collapsingIsNeverSaved()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addText(sunday, "Welcome", "Good morning"));
        const QString welcome = itemId(0);
        {
            OtherProgram other(libraryFolder());
            QVERIFY(QSqlQuery(other.database()).exec("BEGIN IMMEDIATE"));
            QElapsedTimer t;
            t.start();
            m_services->setCollapsed(welcome, true);
            QVERIFY2(t.elapsed() < Library::kBusyTimeoutMs / 2, qPrintable(QString::number(t.elapsed())));
            QCOMPARE(m_services->collapsed(), QStringList{welcome});
            QVERIFY(m_services->report().isEmpty());
            QVERIFY(QSqlQuery(other.database()).exec("ROLLBACK"));
        }

        m_engine.reset();   // quit
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        QVERIFY(m_songs->openLibrary(libraryFolder()));
        QCOMPARE(m_services->openId(), sunday);
        QCOMPARE(itemId(0), welcome);
        QVERIFY(m_services->collapsed().isEmpty());
    }

private:
    QString libraryFolder() const { return m_dir.filePath(QString::number(m_libraries)); }
    QString itemId(int index) const { return m_services->items().value(index).toMap().value("id").toString(); }

    // A song with one group, "Verse 1", holding `slides`; returns its id.
    QString makeSong(const QString &title, const QStringList &slides)
    {
        Song song;
        song.title = title;
        song.groups = {Group{QUuid::createUuid(), "Verse 1", "", slides}};
        const SongStore::Result saved = m_songs->saveSong(song);
        if (!saved.ok)
            qWarning() << "couldn't save" << title << saved.error;
        return song.id.toString(QUuid::WithoutBraces);
    }

    static QStringList texts(const QVariantList &slides)
    {
        QStringList out;
        for (const QVariant &s : slides)
            out << s.toMap().value("text").toString();
        return out;
    }

    QTemporaryDir m_dir;
    int m_libraries = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    LiveState *m_live = nullptr;
    ServiceList *m_services = nullptr;
};

QTEST_MAIN(ServiceGridTest)
#include "tst_servicegrid.moc"
