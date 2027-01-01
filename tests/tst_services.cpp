#include "library/library.h"
#include "presentation/presentationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "service/servicetotals.h"
#include "scripture/itempassage.h"
#include "song/songstore.h"
#include "template/overrides.h"

#include <QJsonArray>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include "otherprogram.h"
#include "unreadabletable.h"

using namespace visualis;
using Kind = ServiceItem::Kind;

namespace {

ServiceItem item(Kind kind, const QString &title)
{
    ServiceItem it;
    it.kind = kind;
    it.title = title;
    return it;
}

ServiceItem media(const QUuid &asset, const QString &title)
{
    ServiceItem it = item(Kind::Media, title);
    it.ref = asset;
    return it;
}

// An asset in `snapshot` as the media library would have it: a video of `durationMs`, or an
// image when `durationMs` is -1. A `durationMs` of 0 means the probe couldn't time the video.
QUuid addAsset(MediaSnapshot &snapshot, qint64 durationMs)
{
    MediaAsset asset;
    asset.id = QUuid::createUuid();
    asset.kind = durationMs < 0 ? MediaAsset::Kind::Image : MediaAsset::Kind::Video;
    asset.durationMs = qMax<qint64>(durationMs, 0);
    snapshot.assets.insert(asset.id, asset);
    return asset.id;
}

QStringList titles(const Service &s)
{
    QStringList out;
    for (const ServiceItem &it : s.items)
        out << it.title;
    return out;
}

} // namespace

class ServicesTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        auto r = Library::open(m_dir.filePath(QString::number(++m_n)));
        QVERIFY2(r.library, qPrintable(r.message));
        m_library = std::move(r.library);
        m_songs = std::make_unique<SongStore>(*m_library);
        m_services = std::make_unique<ServiceStore>(*m_library);

        Song song;
        song.title = "Amazing Grace";   // public domain
        song.groups = {Group{{}, "Verse 1", "#0078cc", {"Amazing grace how sweet the sound"}}};
        QVERIFY(m_songs->save(song).ok);
        m_songId = song.id;

        Presentation deck;
        deck.title = "Sermon";
        Library::Transaction tx(*m_library, Library::Transaction::Lock::NowOrBusy);
        QVERIFY(tx.ok());
        QCOMPARE(PresentationStore(*m_library).write(deck), QString());
        QCOMPARE(tx.commit(), QString());
        m_presentationId = deck.id;
    }

    void cleanup()
    {
        m_services.reset();
        m_songs.reset();
        m_library.reset();
    }

    void everyKindRoundTrips()
    {
        Service s;
        s.title = "Sunday Morning";
        s.date = QDate(2026, 11, 29);
        s.pcoPlanId = "12345";
        s.pcoServiceTypeId = "678";
        s.lastImportedAt = QDateTime(QDate(2026, 11, 21), QTime(9, 30), QTimeZone::UTC);
        s.defaultBackground = BackgroundRef::media(QUuid::createUuid());   // #99

        ServiceItem song = item(Kind::Song, "Amazing Grace");
        song.ref = m_songId;
        song.customSequence = {"Verse 1", "Verse 1"};
        song.servicePosition = "during";
        song.pcoItemId = "999";
        song.overrides = QJsonObject{{"background", "blue-motion"}};
        song.importSnapshot = QJsonObject{{"title", "Amazing Grace"}, {"sequence", "V1 V1"}};
        song.pcoRemoved = true;
        ServiceItem text = item(Kind::Text, "Welcome");
        text.body = "Welcome to church!\nWe're glad you're here.";
        ServiceItem scripture = item(Kind::Scripture, "Scripture Reading: Acts 2:38");
        scripture.body = "Acts 2:38";
        scripture.passage = QJsonObject{{"translations", QJsonArray{"WEB"}}, {"breaks", QJsonObject{{"ACT.2.39", "before"}}}};
        ServiceItem deck = item(Kind::Presentation, "Sermon");
        deck.ref = m_presentationId;
        s.items = {item(Kind::Header, "Worship"), song, scripture, text, deck,
                   item(Kind::Media, "Countdown"), item(Kind::Placeholder, "New song TBD")};
        s.items[4].servicePosition = "during";
        s.items[5].servicePosition = "pre";

        QVERIFY(m_services->save(s).ok);
        QVERIFY(!s.id.isNull());
        QVERIFY(!s.items[0].id.isNull());
        QVERIFY(s.created.isValid());

        const std::optional<Service> loaded = m_services->load(s.id);
        QVERIFY(loaded);
        QCOMPARE(*loaded, s);
    }

    // #99: a library from before default backgrounds gains them, empty, and keeps its rows.
    void aLibraryFromBeforeDefaultBackgroundsLoadsWithNone()
    {
        QTemporaryDir dir;
        const std::vector<Migration> &all = Library::migrations();
        QCOMPARE(all.at(7).version, 8);
        const QString song = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString group = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString service = QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            auto old = Library::open(dir.path(), std::vector<Migration>(all.begin(), all.begin() + 7));
            QVERIFY2(old.library, qPrintable(old.message));
            QSqlQuery q(old.library->database());
            QVERIFY(q.exec(QStringLiteral("INSERT INTO song (id, title, created_at, updated_at) VALUES ('%1', 'Kept', '', '')").arg(song)));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO song_group (id, song_id, position, label, color, slides) "
                                          "VALUES ('%1', '%2', 0, 'Verse 1', '', '[\"a\"]')").arg(group, song)));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service (id, title, created_at, updated_at) VALUES ('%1', 'Kept', '', '')").arg(service)));
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        const std::optional<Song> loaded = SongStore(*now.library).load(QUuid::fromString(song));
        QVERIFY(loaded);
        QVERIFY(loaded->defaultBackground.isNull());
        QCOMPARE(loaded->groups.size(), 1);
        QVERIFY(loaded->groups[0].defaultBackground.isNull());
        const std::optional<Service> kept = ServiceStore(*now.library).load(QUuid::fromString(service));
        QVERIFY(kept);
        QCOMPARE(kept->title, QStringLiteral("Kept"));
        QVERIFY(kept->defaultBackground.isNull());
    }

    void reorderingIsSavingTheNewOrder()
    {
        Service s;
        s.title = "Order";
        s.items = {item(Kind::Header, "A"), item(Kind::Text, "B"), item(Kind::Text, "C")};
        QVERIFY(m_services->save(s).ok);
        const QList<QUuid> ids{s.items[0].id, s.items[1].id, s.items[2].id};
        s.items.move(2, 0);
        QVERIFY(m_services->save(s).ok);
        const Service loaded = *m_services->load(s.id);
        QCOMPARE(titles(loaded), (QStringList{"C", "A", "B"}));
        QCOMPARE(loaded.items[0].id, ids[2]);   // the same items, moved
    }

    void itemsTakenOutAreDeleted()
    {
        Service s;
        s.title = "Trim";
        s.items = {item(Kind::Text, "Keep"), item(Kind::Text, "Drop")};
        QVERIFY(m_services->save(s).ok);
        s.items.removeLast();
        QVERIFY(m_services->save(s).ok);
        QCOMPARE(titles(*m_services->load(s.id)), QStringList{"Keep"});
        QSqlQuery q(m_library->database());
        QVERIFY(q.exec("SELECT COUNT(*) FROM service_item") && q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }

    void aDeletedSongLeavesAPlaceholderNotADanglingItem()
    {
        Service s;
        s.title = "Sunday";
        ServiceItem song = item(Kind::Song, "Amazing Grace");
        song.ref = m_songId;
        s.items = {song};
        QVERIFY(m_services->save(s).ok);
        QVERIFY(m_songs->remove(m_songId).ok);

        const Service loaded = *m_services->load(s.id);
        QCOMPARE(loaded.items[0].kind, Kind::Placeholder);
        QCOMPARE(loaded.items[0].title, QStringLiteral("Amazing Grace"));   // so the operator knows what's missing
        QVERIFY(loaded.items[0].ref.isNull());
    }

    // #528: a presentation deleted from the library leaves a placeholder too, as a song does.
    void aDeletedPresentationLeavesAPlaceholder()
    {
        Service s;
        s.title = "Sunday";
        ServiceItem deck = item(Kind::Presentation, "Sermon");
        deck.ref = m_presentationId;
        s.items = {deck};
        QVERIFY(m_services->save(s).ok);
        QCOMPARE(PresentationStore(*m_library).remove({m_presentationId}).removed, 1);

        const Service loaded = *m_services->load(s.id);
        QCOMPARE(loaded.items[0].kind, Kind::Placeholder);
        QCOMPARE(loaded.items[0].title, QStringLiteral("Sermon"));
        QVERIFY(loaded.items[0].ref.isNull());
    }

    void listsNewestFirstAndRemoves()
    {
        for (const auto &[title, date] : {std::pair{"Older", QDate(2026, 11, 22)}, std::pair{"Newer", QDate(2026, 11, 29)},
                                          std::pair{"Undated", QDate()}}) {
            Service s;
            s.title = title;
            s.date = date;
            QVERIFY(m_services->save(s).ok);
        }
        const QList<ServiceSummary> list = m_services->list();
        QCOMPARE(list.size(), 3);
        QCOMPARE(list[0].title, QStringLiteral("Newer"));
        QCOMPARE(list[1].title, QStringLiteral("Older"));
        QVERIFY(m_services->remove(list[0].id).ok);
        QVERIFY(!m_services->remove(list[0].id).ok);
        QCOMPARE(m_services->list().size(), 2);
    }

    // Finds what must be fetched before the coming services (#208), without loading every service.
    void readingsOfADateRange()
    {
        const QDate first(2026, 11, 22);
        for (const auto &[date, reference] : {std::pair{first.addDays(-1), "John 1"}, std::pair{first, "John 2"},
                                              std::pair{first.addDays(7), "John 3"}, std::pair{first.addDays(8), "John 4"},
                                              std::pair{QDate(), "John 5"}}) {
            Service s;
            s.title = reference;
            s.date = date;
            ServiceItem reading = item(Kind::Scripture, "Reading");
            reading.body = reference;
            itempassage::setTranslations(reading.passage, {"KJV"});
            s.items = {item(Kind::Header, "Welcome"), reading};
            QVERIFY(m_services->save(s).ok);
        }
        const auto found = m_services->readings(first, first.addDays(7));
        QVERIFY(found);
        QCOMPARE(found->size(), 2);
        QCOMPARE(found->at(0).body, "John 2");
        QCOMPARE(found->at(1).body, "John 3");
        QCOMPARE(itempassage::translations(found->at(0).passage), QStringList{"KJV"});
        QVERIFY(found->at(0).kind == Kind::Scripture);

        UnreadableTable items(m_library->database(), "service_item");
        QVERIFY(items.hide());
        QVERIFY(!m_services->readings(first, first));
        QVERIFY(items.restore());
    }

    // A sidebar row's menu needs these without loading the service (#466).
    void summariesSayWhetherAServiceWasImportedAndItsDefaultBackground()
    {
        Service imported;
        imported.title = "Easter";
        imported.date = QDate(2026, 11, 29);
        imported.pcoPlanId = "5001";
        imported.defaultBackground = BackgroundRef::solid("#336699");   // a solid color (#399)
        Service blank;
        blank.title = "Christmas";
        blank.date = QDate(2026, 11, 22);
        QVERIFY(m_services->save(imported).ok);
        QVERIFY(m_services->save(blank).ok);
        const QList<ServiceSummary> list = m_services->list();
        QCOMPARE(list.size(), 2);
        QVERIFY(list[0].imported);
        QCOMPARE(list[0].defaultBackground, imported.defaultBackground);
        QVERIFY(!list[1].imported);
        QVERIFY(list[1].defaultBackground.isNull());
        const std::optional<ServiceSummary> found = m_services->findByPcoPlan("5001");
        QVERIFY(found.has_value());
        QVERIFY(found->imported);
        QCOMPARE(found->defaultBackground, imported.defaultBackground);
    }

    void badServicesAreRefusedAndLeftUnchanged()
    {
        Service untitled;
        untitled.items = {item(Kind::Text, "x")};
        QVERIFY(!m_services->save(untitled).ok);
        QVERIFY(untitled.id.isNull());   // the caller's copy is untouched

        Service twice;
        twice.title = "Twice";
        ServiceItem it = item(Kind::Text, "x");
        it.id = QUuid::createUuid();
        twice.items = {it, it};
        QVERIFY(!m_services->save(twice).ok);

        Service a;
        a.title = "A";
        a.items = {item(Kind::Text, "shared")};
        QVERIFY(m_services->save(a).ok);
        Service b;
        b.title = "B";
        b.items = {a.items[0]};   // an item that belongs to service A
        QVERIFY(!m_services->save(b).ok);
    }

    void deletingAServiceDeletesItsItems()
    {
        Service s;
        s.title = "Gone";
        s.items = {item(Kind::Text, "x"), item(Kind::Header, "y")};
        QVERIFY(m_services->save(s).ok);
        QVERIFY(m_services->remove(s.id).ok);
        QSqlQuery q(m_library->database());
        QVERIFY(q.exec("SELECT COUNT(*) FROM service_item") && q.next());
        QCOMPARE(q.value(0).toInt(), 0);
    }

    // #50: an existing v2 library (songs only) gains services without losing anything.
    void aVersion2LibraryMigrates()
    {
        const QString folder = m_dir.filePath("v2");
        {
            auto v2 = Library::open(folder, {Library::migrations()[0], Library::migrations()[1]});
            QVERIFY2(v2.library, qPrintable(v2.message));
            QCOMPARE(v2.library->schemaVersion(), 2);
            // As v2 wrote it: today's SongStore writes columns a v2 library doesn't have yet.
            QSqlQuery q(v2.library->database());
            QVERIFY(q.exec("INSERT INTO song (id, title, created_at, updated_at) VALUES "
                           "('2d6c8a0e-0000-4000-8000-000000000001', 'Holy, Holy, Holy', "
                           "'2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')"));
        }
        auto now = Library::open(folder);
        QVERIFY2(now.library, qPrintable(now.message));
        QCOMPARE(now.library->schemaVersion(), Library::latestVersion());
        QCOMPARE(SongStore(*now.library).list().size(), 1);
        Service s;
        s.title = "After the upgrade";
        QVERIFY(ServiceStore(*now.library).save(s).ok);
        QVERIFY(QFile::exists(folder + QStringLiteral("/library.sqlite.before-v%1").arg(Library::latestVersion())));
    }

    void findsTheServiceImportedFromAPlan()
    {
        Service a;
        a.title = "Imported";
        a.pcoPlanId = "70001";
        Service b;
        b.title = "By hand";
        QVERIFY(m_services->save(a).ok);
        QVERIFY(m_services->save(b).ok);
        QCOMPARE(m_services->findByPcoPlan("70001")->id, a.id);
        QVERIFY(!m_services->findByPcoPlan("70002"));
        QVERIFY(!m_services->findByPcoPlan(""));   // hand-built services have no plan
    }

    // #54: a v3 library's services gain the plan link, empty, and keep everything else.
    // #76: the duplicate check and the save are one transaction, and the write lock is
    // never waited for.
    void saveNewPlanRefusesAPlanAlreadyImported()
    {
        Service a;
        a.title = "Sunday";
        a.pcoPlanId = "70001";
        QVERIFY(m_services->saveNewPlan(a).ok);
        Service again;
        again.title = "Sunday (again)";
        again.pcoPlanId = "70001";
        const ServiceStore::Result r = m_services->saveNewPlan(again);
        QVERIFY(!r.ok && !r.busy);
        QCOMPARE(r.existing, QStringLiteral("Sunday"));
        QVERIFY(again.id.isNull());   // left as it was
        QCOMPARE(m_services->list().size(), 1);
        QVERIFY(m_services->save(again).ok);   // save() itself doesn't refuse: re-import (#56) may need it
    }

    void saveNewPlanDoesNotWaitForALockHeldElsewhere()
    {
        OtherProgram other(m_library->folder());
        QVERIFY(other.holdWriteLock());
        Service s;
        s.title = "Sunday";
        s.pcoPlanId = "70002";
        QElapsedTimer took;
        took.start();
        const ServiceStore::Result r = m_services->saveNewPlan(s);
        QVERIFY(!r.ok);
        QVERIFY(r.busy);
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->saveNewPlan(s).ok);
        // The connection's usual busy timeout is back for other saves.
        QSqlQuery timeout(m_library->database());
        QVERIFY(timeout.exec("PRAGMA busy_timeout") && timeout.next());
        QCOMPARE(timeout.value(0).toInt(), Library::kBusyTimeoutMs);
    }

    // #133: ServiceStore::save never waits on another program's write lock by default.
    void saveDoesNotWaitForALockHeldElsewhere()
    {
        OtherProgram other(m_library->folder());
        QVERIFY(other.holdWriteLock());
        Service s;
        s.title = "Sunday";
        QElapsedTimer took;
        took.start();
        const ServiceStore::Result r = m_services->save(s);
        QVERIFY(!r.ok);
        QVERIFY(r.busy);
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QVERIFY(s.id.isNull());
        QVERIFY(m_services->list().isEmpty());
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->save(s).ok);
        QCOMPARE(m_services->list().size(), 1);
        QSqlQuery timeout(m_library->database());
        QVERIFY(timeout.exec("PRAGMA busy_timeout") && timeout.next());
        QCOMPARE(timeout.value(0).toInt(), Library::kBusyTimeoutMs);
    }

    // #133: ServiceStore::remove uses Library::writeNow and never waits on a lock.
    void removeDoesNotWaitForALockHeldElsewhere()
    {
        Service s;
        s.title = "Sunday";
        s.items = {item(Kind::Header, "Welcome")};
        QVERIFY(m_services->save(s).ok);
        {
            OtherProgram other(m_library->folder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer took;
            took.start();
            const ServiceStore::Result r = m_services->remove(s.id);
            QVERIFY(!r.ok);
            QVERIFY(r.busy);
            QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
            QVERIFY(m_services->load(s.id).has_value());
            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->remove(s.id).ok);
        QVERIFY(!m_services->load(s.id).has_value());
        const ServiceStore::Result gone = m_services->remove(s.id);
        QVERIFY(!gone.ok && !gone.busy);
        QSqlQuery timeout(m_library->database());
        QVERIFY(timeout.exec("PRAGMA busy_timeout") && timeout.next());
        QCOMPARE(timeout.value(0).toInt(), Library::kBusyTimeoutMs);
    }

    // #133 review: a reader holding a shared lock (in rollback journal mode) lets BEGIN IMMEDIATE
    // acquire a reserved lock, so wrapping DELETE in a NowOrBusy transaction waits out the busy
    // timeout at commit instead of failing fast with busy = true.
    void removeDoesNotWaitForAReaderHoldingASharedLock()
    {
        Service s;
        s.title = "Sunday";
        s.items = {item(Kind::Header, "Welcome")};
        QVERIFY(m_services->save(s).ok);
        {
            QSqlQuery mode(m_library->database());
            QVERIFY(mode.exec("PRAGMA journal_mode = DELETE") && mode.next());
            QCOMPARE(mode.value(0).toString().toLower(), QStringLiteral("delete"));
            mode.finish();

            OtherProgram other(m_library->folder());
            QVERIFY(other.holdReadLock());

            QElapsedTimer took;
            took.start();
            const ServiceStore::Result r = m_services->remove(s.id);
            QVERIFY(!r.ok);
            QVERIFY2(r.busy, qPrintable(r.error));
            QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
            QVERIFY(m_services->load(s.id).has_value());

            QVERIFY(other.releaseLock());
        }
        QVERIFY(m_services->remove(s.id).ok);
        QVERIFY(!m_services->load(s.id).has_value());
        QSqlQuery timeout(m_library->database());
        QVERIFY(timeout.exec("PRAGMA busy_timeout") && timeout.next());
        QCOMPARE(timeout.value(0).toInt(), Library::kBusyTimeoutMs);
    }

    // Review of #103 (M6): a song's Planning Center link is saved with the service, or not at all.
    void writesInTheSameTransactionLandOrRollBackWithTheService()
    {
        Song song = *m_songs->load(m_songId);
        song.pcoSongId = "p-77";
        Service s;
        s.title = "Imported";
        s.pcoPlanId = "70077";
        s.items = {item(Kind::Song, "Amazing Grace")};
        s.items[0].ref = m_songId;
        const ServiceStore::AlsoWrite link = [&] {
            const SongStore::Result r = m_songs->updatePcoLink(song);
            return r.ok ? QString() : r.error;
        };

        const ServiceStore::AlsoWrite failing = [&] { return link().isEmpty() ? QStringLiteral("refused") : QString(); };
        Service first = s;
        QVERIFY(!m_services->saveNewPlan(first, failing).ok);
        QVERIFY(m_songs->load(m_songId)->pcoSongId.isEmpty());   // rolled back with it
        QVERIFY(m_services->list().isEmpty());

        QVERIFY(m_services->saveNewPlan(s, link).ok);
        QCOMPARE(m_songs->load(m_songId)->pcoSongId, QStringLiteral("p-77"));
        QCOMPARE(m_services->load(s.id)->items.size(), 1);

        // Busy: neither is written.
        OtherProgram other(m_library->folder());
        QVERIFY(other.holdWriteLock());
        song.pcoSongId = "p-78";
        const ServiceStore::Result busy = m_services->applyWithoutWaiting(s.id, [&](const Service &current) {
            Service next = current;
            next.title = "Imported again";
            return std::optional(ServiceStore::Decision{next, link});
        });
        QVERIFY(busy.busy);
        QVERIFY(other.releaseLock());
        QCOMPARE(m_songs->load(m_songId)->pcoSongId, QStringLiteral("p-77"));
        QCOMPARE(m_services->load(s.id)->title, QStringLiteral("Imported"));
    }

    // Second review of #103 (H3, M4): load, decide and save as one step under the write lock.
    void applyWithoutWaitingDecidesOnWhatsSaved()
    {
        Service s;
        s.title = "Sunday";
        s.items = {item(Kind::Header, "Worship")};
        QVERIFY(m_services->save(s).ok);

        // A refusal writes nothing; the caller knows why.
        const ServiceStore::Result refused = m_services->applyWithoutWaiting(
            s.id, [](const Service &) -> std::optional<ServiceStore::Decision> { return std::nullopt; });
        QVERIFY(!refused.ok);
        QVERIFY(refused.error.isEmpty());

        // `decide` sees the service as saved, and what it returns is saved with `also`.
        Service saved;
        bool alsoRan = false;
        const ServiceStore::Result ok = m_services->applyWithoutWaiting(
            s.id,
            [&](const Service &current) {
                Service next = current;
                next.items[0].title = current.items[0].title + " Set";
                return std::optional(ServiceStore::Decision{next, [&] { alsoRan = true; return QString(); }});
            },
            &saved);
        QVERIFY2(ok.ok, qPrintable(ok.error));
        QVERIFY(alsoRan);
        QCOMPARE(m_services->load(s.id)->items[0].title, QStringLiteral("Worship Set"));
        QCOMPARE(saved.items[0].title, QStringLiteral("Worship Set"));

        // An error from `also` rolls it all back.
        const ServiceStore::Result rolled = m_services->applyWithoutWaiting(s.id, [](const Service &current) {
            Service next = current;
            next.title = "Renamed";
            return std::optional(ServiceStore::Decision{next, [] { return QStringLiteral("no"); }});
        });
        QVERIFY(!rolled.ok);
        QCOMPARE(m_services->load(s.id)->title, QStringLiteral("Sunday"));

        // Busy: refused at once, before `decide` runs, and nothing changes; free again, it saves.
        OtherProgram other(m_library->folder());
        QVERIFY(other.holdWriteLock());
        bool decided = false;
        QElapsedTimer took;
        took.start();
        const ServiceStore::Decide rename = [&](const Service &current) {
            decided = true;
            Service next = current;
            next.title = "Evening";
            return std::optional(ServiceStore::Decision{next, {}});
        };
        const ServiceStore::Result busy = m_services->applyWithoutWaiting(s.id, rename);
        QVERIFY(busy.busy);
        QVERIFY(!decided);
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QVERIFY(other.releaseLock());
        QCOMPARE(m_services->load(s.id)->title, QStringLiteral("Sunday"));
        QVERIFY(m_services->applyWithoutWaiting(s.id, rename).ok);
        QCOMPARE(m_services->load(s.id)->title, QStringLiteral("Evening"));
    }

    void aVersion3LibraryGainsThePlanLink()
    {
        const QString folder = m_dir.filePath("v3");
        QUuid id;
        {
            auto v3 = Library::open(folder, std::vector<Migration>(Library::migrations().begin(), Library::migrations().begin() + 3));
            QVERIFY2(v3.library, qPrintable(v3.message));
            QCOMPARE(v3.library->schemaVersion(), 3);
            QSqlQuery q(v3.library->database());
            id = QUuid::createUuid();
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service (id, title, pco_plan_id, created_at, updated_at) "
                                          "VALUES ('%1', 'Before', '42', '', '')").arg(id.toString(QUuid::WithoutBraces))));
        }
        auto now = Library::open(folder);
        QVERIFY2(now.library, qPrintable(now.message));
        ServiceStore store(*now.library);
        std::optional<Service> s = store.load(id);
        QVERIFY(s);
        QCOMPARE(s->pcoPlanId, QStringLiteral("42"));
        QVERIFY(s->pcoPlanUrl.isEmpty());
        s->pcoPlanUrl = "https://services.planningcenteronline.com/plans/42";
        QVERIFY(store.save(*s).ok);
        QCOMPARE(store.load(id)->pcoPlanUrl, s->pcoPlanUrl);
    }

    void aVersion5LibraryGainsTheRemovedFlag()
    {
        const QString folder = m_dir.filePath("v5");
        QUuid id;
        {
            auto v5 = Library::open(folder, std::vector<Migration>(Library::migrations().begin(), Library::migrations().begin() + 5));
            QVERIFY2(v5.library, qPrintable(v5.message));
            QSqlQuery q(v5.library->database());
            id = QUuid::createUuid();
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service (id, title, created_at, updated_at) VALUES ('%1', 'Before', '', '')")
                               .arg(id.toString(QUuid::WithoutBraces))));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service_item (id, service_id, position, kind, title) "
                                          "VALUES ('%1', '%2', 0, 'header', 'Worship')")
                               .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), id.toString(QUuid::WithoutBraces))));
        }
        auto now = Library::open(folder);
        QVERIFY2(now.library, qPrintable(now.message));
        ServiceStore store(*now.library);
        std::optional<Service> s = store.load(id);
        QVERIFY(s);
        QCOMPARE(s->items.size(), 1);
        QVERIFY(!s->items[0].pcoRemoved);
        s->items[0].pcoRemoved = true;
        QVERIFY(store.save(*s).ok);
        QVERIFY(store.load(id)->items[0].pcoRemoved);
    }

    // #206: a library from before readings kept their passage loads its items with an empty one.
    void aVersion9LibraryGainsThePassage()
    {
        const QString folder = m_dir.filePath("v9");
        QUuid id;
        {
            auto v9 = Library::open(folder, std::vector<Migration>(Library::migrations().begin(), Library::migrations().begin() + 9));
            QVERIFY2(v9.library, qPrintable(v9.message));
            QCOMPARE(v9.library->schemaVersion(), 9);
            QSqlQuery q(v9.library->database());
            id = QUuid::createUuid();
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service (id, title, created_at, updated_at) VALUES ('%1', 'Before', '', '')")
                               .arg(id.toString(QUuid::WithoutBraces))));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service_item (id, service_id, position, kind, title, body) "
                                          "VALUES ('%1', '%2', 0, 'scripture', 'John 3:16', 'John 3:16')")
                               .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), id.toString(QUuid::WithoutBraces))));
        }
        auto now = Library::open(folder);
        QVERIFY2(now.library, qPrintable(now.message));
        ServiceStore store(*now.library);
        std::optional<Service> s = store.load(id);
        QVERIFY(s);
        QCOMPARE(s->items.size(), 1);
        QCOMPARE(s->items[0].passage, QJsonObject());
        s->items[0].passage = QJsonObject{{"translations", QJsonArray{"BSB"}}};
        QVERIFY(store.save(*s).ok);
        QCOMPARE(store.load(id)->items[0].passage, s->items[0].passage);
    }

    // A header's color (#412) is saved with the service and survives a round trip through its JSON.
    void aHeadersColorIsSavedAndExported()
    {
        Service s;
        s.title = "Sunday Morning";
        ServiceItem worship = item(Kind::Header, "Worship");
        worship.color = "#4A90E2";
        s.items = {worship, item(Kind::Header, "Message")};
        QVERIFY(m_services->save(s).ok);
        const std::optional<Service> loaded = m_services->load(s.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->items[0].color, QStringLiteral("#4A90E2"));
        QCOMPARE(loaded->items[1].color, QString());

        QCOMPARE(serviceItemToJson(loaded->items[0]).value("color").toString(), QStringLiteral("#4A90E2"));
        QCOMPARE(serviceItemFromJson(serviceItemToJson(loaded->items[0])), loaded->items[0]);
        // A file written before #412 has no header colors.
        QJsonObject before = serviceItemToJson(loaded->items[0]);
        before.remove("color");
        QCOMPARE(serviceItemFromJson(before).color, QString());
        // A file from another source. The loader accepts a lowercase color. It drops a value
        // that isn't a color and reports the drop.
        QJsonObject other = serviceItemToJson(loaded->items[0]);
        other["color"] = "#e05263";
        QStringList warnings;
        QCOMPARE(serviceItemFromJson(other, &warnings).color, QStringLiteral("#E05263"));
        QVERIFY(warnings.isEmpty());
        other["color"] = "red";
        QCOMPARE(serviceItemFromJson(other, &warnings).color, QString());
        QCOMPARE(warnings.size(), 1);
        QVERIFY2(warnings[0].contains("Worship") && warnings[0].contains("red"), qPrintable(warnings[0]));
    }

    // A library from before header colors (#412) gains the color column, and its headers have no color.
    void aVersion11LibraryGainsHeaderColors()
    {
        const QString folder = m_dir.filePath("v11");
        QUuid id;
        {
            auto v11 = Library::open(folder, std::vector<Migration>(Library::migrations().begin(), Library::migrations().begin() + 11));
            QVERIFY2(v11.library, qPrintable(v11.message));
            QCOMPARE(v11.library->schemaVersion(), 11);
            QSqlQuery q(v11.library->database());
            id = QUuid::createUuid();
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service (id, title, created_at, updated_at) VALUES ('%1', 'Before', '', '')")
                               .arg(id.toString(QUuid::WithoutBraces))));
            QVERIFY(q.exec(QStringLiteral("INSERT INTO service_item (id, service_id, position, kind, title) "
                                          "VALUES ('%1', '%2', 0, 'header', 'Worship')")
                               .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), id.toString(QUuid::WithoutBraces))));
        }
        auto now = Library::open(folder);
        QVERIFY2(now.library, qPrintable(now.message));
        ServiceStore store(*now.library);
        std::optional<Service> s = store.load(id);
        QVERIFY(s);
        QCOMPARE(s->items.size(), 1);
        QCOMPARE(s->items[0].title, QStringLiteral("Worship"));
        QCOMPARE(s->items[0].color, QString());
        s->items[0].color = "#E05263";
        QVERIFY(store.save(*s).ok);
        QCOMPARE(store.load(id)->items[0].color, QStringLiteral("#E05263"));
    }

    // Review #233: a passage past this build's caps, saved by a later build that allows more,
    // loads as stored, so this build's next save doesn't delete its pasted text.
    void aPassagePastTheCapsLoadsAsStored()
    {
        Service s;
        s.title = "From a later build";
        ServiceItem reading = item(Kind::Scripture, "John 3:16");
        QJsonObject pasted;
        for (int i = 0; i <= visualis::itempassage::kMaxPastedTranslations; ++i)
            pasted.insert(QStringLiteral("T%1").arg(i), QJsonObject{{"text", "16 For God so loved the world"}});
        reading.passage = QJsonObject{{"pasted", pasted}};
        s.items = {reading};
        QVERIFY(m_services->save(s).ok);

        std::optional<Service> loaded = m_services->load(s.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->items[0].passage, reading.passage);
        QVERIFY(m_services->save(*loaded).ok);
        QCOMPARE(m_services->load(s.id)->items[0].passage, reading.passage);
    }

    // #56: deleting an imported item is an edit a re-import must keep.
    void deletingAnImportedItemIsRemembered()
    {
        Service s;
        s.title = "Imported";
        ServiceItem welcome = item(Kind::Placeholder, "Welcome");
        welcome.pcoItemId = "11";
        welcome.importSnapshot = QJsonObject{{"title", "Welcome"}, {"position", 1}};
        ServiceItem gone = item(Kind::Placeholder, "Offering");
        gone.pcoItemId = "12";
        gone.pcoRemoved = true;   // Planning Center took it out already
        s.items = {welcome, gone, item(Kind::Text, "Local note")};
        QVERIFY(m_services->save(s).ok);

        s.items.clear();
        QVERIFY(m_services->save(s).ok);
        const QMap<QString, QJsonObject> expected{{"11", welcome.importSnapshot}};
        QCOMPARE(s.removedPcoItems, expected);
        QCOMPARE(m_services->load(s.id)->removedPcoItems, expected);

        QVERIFY(m_services->save(s).ok);   // saving again doesn't add it twice
        QCOMPARE(m_services->load(s.id)->removedPcoItems, expected);
        s.removedPcoItems.clear();         // added back by a re-import
        QVERIFY(m_services->save(s).ok);
        QVERIFY(m_services->load(s.id)->removedPcoItems.isEmpty());
    }

    // One item on its own, as the live state journal keeps it (#93): every field comes back.
    void oneItemRoundTripsOnItsOwn()
    {
        ServiceItem it{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy to the World", QUuid::createUuid(),
                       QUuid::createUuid(), {"Verse 1", "Chorus"}, "", "pre", "4412",
                       QJsonObject{{"template", QUuid::createUuid().toString(QUuid::WithoutBraces)}},
                       QJsonObject{{"title", "Joy to the World"}}};
        it.pcoRemoved = true;
        it.passage = QJsonObject{{"layout", "alternating"}};   // #206
        QStringList warnings;
        QCOMPARE(serviceItemFromJson(serviceItemToJson(it), &warnings), it);
        QVERIFY(warnings.isEmpty());

        QJsonObject future = serviceItemToJson(it);
        future["kind"] = "hologram";
        QCOMPARE(serviceItemFromJson(future, &warnings).kind, ServiceItem::Kind::Placeholder);
        QCOMPARE(warnings.size(), 1);
    }

    void jsonRoundTripsAndToleratesUnknownKinds()
    {
        Service s;
        s.id = QUuid::createUuid();
        s.title = "Export";
        s.date = QDate(2026, 12, 6);
        ServiceItem song = item(Kind::Song, "Amazing Grace");
        song.id = QUuid::createUuid();
        song.ref = m_songId;
        song.customSequence = {"Verse 1"};
        song.overrides = QJsonObject{{"template", "lyrics"}};
        song.pcoRemoved = true;
        ServiceItem reading = item(Kind::Scripture, "Romans 8:28–39");
        reading.id = QUuid::createUuid();
        reading.body = "Rom 8:28-39";
        reading.passage = QJsonObject{{"translations", QJsonArray{"KJV"}}, {"layout", "side_by_side"}};   // #206
        s.items = {song, reading};
        s.removedPcoItems = {{"77", QJsonObject{{"title", "Offering"}}}};
        const ServiceJsonResult r = serviceFromJson(serviceToJson(s));
        QVERIFY2(r.service, qPrintable(r.error));
        QCOMPARE(r.service->items, s.items);
        QCOMPARE(r.service->removedPcoItems, s.removedPcoItems);
        QCOMPARE(r.service->date, s.date);
        s.pcoPlanUrl = "https://services.planningcenteronline.com/plans/1";
        QCOMPARE(serviceFromJson(serviceToJson(s)).service->pcoPlanUrl, s.pcoPlanUrl);
        s.defaultBackground = BackgroundRef::media(QUuid::createUuid());   // #99
        QCOMPARE(serviceFromJson(serviceToJson(s)).service->defaultBackground, s.defaultBackground);
        s.defaultBackground = BackgroundRef::solid("#336699");   // #399
        QCOMPARE(serviceFromJson(serviceToJson(s)).service->defaultBackground, s.defaultBackground);

        const ServiceJsonResult future = serviceFromJson(
            R"({"format":"visualis-service","version":1,"title":"T","items":[{"kind":"hologram","title":"Next year"}]})");
        QVERIFY(future.service);
        QCOMPARE(future.service->items[0].kind, Kind::Placeholder);
        QCOMPARE(future.warnings.size(), 1);
    }

    void badJsonIsRefused_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("garbage") << QByteArray("{nope");
        QTest::newRow("song file") << QByteArray(R"({"format":"visualis-song","version":1,"title":"x"})");
        QTest::newRow("newer") << QByteArray(R"({"format":"visualis-service","version":7,"title":"x"})");
        QTest::newRow("untitled") << QByteArray(R"({"format":"visualis-service","version":1,"title":" "})");
    }

    void badJsonIsRefused()
    {
        QFETCH(QByteArray, json);
        const ServiceJsonResult r = serviceFromJson(json);
        QVERIFY(!r.service);
        QVERIFY(!r.error.isEmpty());
    }

    // The service's totals (#409): every item except headers counts, and an item without media
    // adds no time.
    void totalsCountEveryItemButHeaders()
    {
        const MediaSnapshot none;
        QCOMPARE(serviceTotals({}, none), QStringLiteral("0 items"));
        QCOMPARE(serviceTotals({item(Kind::Song, "Amazing Grace")}, none), QStringLiteral("1 item"));
        const QList<ServiceItem> items{item(Kind::Song, "Amazing Grace"), item(Kind::Header, "Offering"),
                                       item(Kind::Scripture, "Romans 8"), item(Kind::Text, "Announcements"),
                                       item(Kind::Placeholder, "Imported song")};
        QCOMPARE(serviceTotals(items, none), QStringLiteral("4 items"));
        for (const ServiceItem &it : items)
            QCOMPARE(runningTime(it, none), std::optional<qint64>(0));
    }

    // The media time is the sum of the media items' video lengths. An image adds no time.
    void totalsAddUpTheLengthsOfTheMediaItemsVideos()
    {
        MediaSnapshot library;
        const QUuid countdown = addAsset(library, 120'000);
        const QUuid intro = addAsset(library, 65'000);
        const QUuid still = addAsset(library, -1);
        const QList<ServiceItem> items{media(countdown, "Countdown"), item(Kind::Song, "Amazing Grace"),
                                       media(intro, "Intro"), media(still, "Still")};
        QCOMPARE(serviceTotals(items, library), QStringLiteral("4 items · 3:05 of media"));
        QCOMPARE(runningTime(items[2], library), std::optional<qint64>(65'000));
        QCOMPARE(runningTime(items[3], library), std::optional<qint64>(0));
        // The total adds up the lengths the rows show, each to the nearest second.
        const QUuid half = addAsset(library, 90'400);
        QCOMPARE(serviceTotals({media(half, "Half"), media(half, "Half again")}, library),
                 QStringLiteral("2 items · 3:00 of media"));
        // A background adds no time of its own because it loops under the song.
        ServiceItem song = item(Kind::Song, "Amazing Grace");
        song.ref = intro;
        QCOMPARE(runningTime(song, library), std::optional<qint64>(0));
    }

    // A video the probe couldn't time, or media no longer in the library, makes the total
    // only a lower bound.
    void mediaOfUnknownLengthMakesTheTotalALowerBound()
    {
        MediaSnapshot library;
        const QUuid intro = addAsset(library, 65'000);
        const QUuid untimed = addAsset(library, 0);
        const ServiceItem gone = media(QUuid::createUuid(), "Deleted clip");
        QCOMPARE(runningTime(media(untimed, "Untimed"), library), std::nullopt);
        QCOMPARE(runningTime(gone, library), std::nullopt);
        // An imported Planning Center media item with no file linked yet.
        QCOMPARE(runningTime(media(QUuid(), "PCO video"), library), std::nullopt);
        QCOMPARE(serviceTotals({media(untimed, "Untimed")}, library), QStringLiteral("1 item · media length unknown"));
        QCOMPARE(serviceTotals({gone}, library), QStringLiteral("1 item · media length unknown"));
        QCOMPARE(serviceTotals({media(untimed, "Untimed"), media(intro, "Intro")}, library),
                 QStringLiteral("2 items · at least 1:05 of media"));
    }

    // The dialog that deletes a macro names the services whose slides run it (#604).
    void aMacroNamesTheServicesWhoseSlidesRunIt()
    {
        const QUuid sermon = QUuid::createUuid(), giving = QUuid::createUuid();
        const auto save = [&](const QString &title, const QDate &date, const QList<QUuid> &macros) {
            Service s{.title = title, .date = date};
            for (const QUuid &macro : macros) {
                ServiceItem item{.kind = ServiceItem::Kind::Text, .title = "Welcome"};
                overrides::setSlideMacro(item.overrides, "a/0", overrides::NamedRef{macro, "Sermon Start"});
                s.items << item;
            }
            return m_services->save(s).ok;
        };
        QVERIFY(save("Sunday", QDate(2026, 12, 20), {sermon}));
        QVERIFY(save("Christmas", QDate(2026, 12, 24), {giving, sermon, sermon}));
        QVERIFY(save("Youth", QDate(2026, 12, 22), {giving}));
        QCOMPARE(m_services->usingMacro(sermon), (QStringList{"Christmas", "Sunday"}));
        QCOMPARE(m_services->usingMacro(QUuid::createUuid()), QStringList());
        QCOMPARE(m_services->usingMacro(QUuid()), QStringList());

        // A failed read must not look as if no slide runs the macro.
        QVERIFY(UnreadableTable(m_library->database(), "service_item").hide());
        QCOMPARE(m_services->usingMacro(sermon), std::nullopt);
    }

private:
    QTemporaryDir m_dir;
    int m_n = 0;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<SongStore> m_songs;
    std::unique_ptr<ServiceStore> m_services;
    QUuid m_songId;
    QUuid m_presentationId;
};

QTEST_GUILESS_MAIN(ServicesTest)
#include "tst_services.moc"
