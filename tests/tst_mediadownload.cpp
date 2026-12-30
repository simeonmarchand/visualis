#include "library/mediadownload.h"
#include "media/downloadorder.h"
#include "operatorharness.h"
#include "service/servicestore.h"
#include "template/overrides.h"
#include "testbuild.h"

#include <QFileInfo>
#include <QMutex>
#include <QQmlComponent>
#include <QtTest>

#include <algorithm>
#include <map>

using namespace std::chrono_literals;
using namespace visualis;

namespace {

QString hashFor(char c) { return QString(64, QLatin1Char(c)); }

MediaAsset assetFor(char c, const QString &created)
{
    MediaAsset a;
    a.id = QUuid::createUuid();
    a.contentHash = hashFor(c);
    a.file = mediaFileFor(a.contentHash, "mov");
    a.kind = MediaAsset::Kind::Video;
    a.created = QDateTime::fromString(created, Qt::ISODate);
    return a;
}

Presentation deckOf(const QString &hashes, const QString &created)
{
    Presentation p;
    p.id = QUuid::createUuid();
    p.created = QDateTime::fromString(created, Qt::ISODate);
    for (const QChar c : hashes) {
        const QString hash = hashFor(c.toLatin1());
        p.slides << PresentationSlide{hash, mediaFileFor(hash, "png"), QSize(16, 9), {}};
    }
    return p;
}

// Names the files in an order by the letter their hash is made of, with "t" before a thumbnail's.
QString letters(const QStringList &files)
{
    QStringList out;
    for (const QString &file : files)
        out << (file.startsWith("thumbs/") ? "t" : "") + QFileInfo(file).baseName().left(1);
    return out.join(' ');
}

// Stands in for iCloud: which files are placeholders, and what reading one does.
class FakeCloud
{
public:
    MediaDownload::FileAccess access(const std::shared_ptr<FakeCloud> &self) const
    {
        return {
            .needsDownload = [self](const QString &path) { return self->isAway(path); },
            .download = [self](const QString &path, const std::atomic_bool &stop) { return self->read(path, stop); },
            .freeBytes = [self](const QString &) { self->noteThread(); return self->freeBytes.load(); },
        };
    }

    void remove(const QStringList &paths)
    {
        QMutexLocker lock(&m_mutex);
        for (const QString &path : paths)
            m_away.insert(QFileInfo(path).fileName());
    }
    // Reading this file fails, or ends without downloading it.
    void breakFile(const QString &path, bool readSucceeds)
    {
        QMutexLocker lock(&m_mutex);
        m_broken[QFileInfo(path).fileName()] = readSucceeds;
    }
    void repairAll()
    {
        QMutexLocker lock(&m_mutex);
        m_broken.clear();
    }
    // The names of the files that were downloaded, in order.
    QStringList downloaded() const
    {
        QMutexLocker lock(&m_mutex);
        return m_downloaded;
    }

    std::atomic<qint64> freeBytes = 100'000'000'000;
    std::atomic_bool hang = false;      // a read doesn't return while this is set, even when it's stopped
    std::atomic_int hanging = 0;        // how many reads are waiting because of that
    std::atomic_bool onGuiThread = false;   // something here ran on the GUI thread

private:
    void noteThread()
    {
        if (QThread::isMainThread())
            onGuiThread = true;
    }
    bool isAway(const QString &path)
    {
        noteThread();
        QMutexLocker lock(&m_mutex);
        return m_away.contains(QFileInfo(path).fileName());
    }
    bool read(const QString &path, const std::atomic_bool &stop)
    {
        noteThread();
        ++hanging;
        while (hang)
            QThread::msleep(2);
        --hanging;
        if (stop)
            return false;
        QMutexLocker lock(&m_mutex);
        const QString name = QFileInfo(path).fileName();
        if (const auto broken = m_broken.find(name); broken != m_broken.end())
            return broken->second;
        m_away.remove(name);
        m_downloaded << name;
        return true;
    }

    mutable QMutex m_mutex;
    QSet<QString> m_away;
    std::map<QString, bool> m_broken;
    QStringList m_downloaded;
};

} // namespace

// Media that iCloud removed from this Mac is downloaded before a service needs it (#620).
class MediaDownloadTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QVERIFY(initHarness());
        m_cloud = std::make_shared<FakeCloud>();
    }
    void cleanup()
    {
        m_cloud->hang = false;
        QVERIFY(!m_cloud->onGuiThread);
        m_download.reset();
        m_engine.reset();
    }

    void aServiceIsComingFromTodayToTwoWeeksAhead()
    {
        const QDate today(2026, 12, 27);
        QVERIFY(isComing(today, today));
        QVERIFY(isComing(QDate(2027, 1, 10), today));
        QVERIFY(!isComing(QDate(2027, 1, 11), today));
        QVERIFY(!isComing(QDate(2026, 12, 26), today));
        QVERIFY(!isComing(QDate(), today));
    }

    void aServiceNamesItsItemsSongsAndDecksMedia()
    {
        QList<QUuid> ids;
        for (int i = 0; i < 6; ++i)
            ids << QUuid::createUuid();
        const QUuid deck = QUuid::createUuid();

        Song song;
        song.id = QUuid::createUuid();
        song.defaultBackground = BackgroundRef::media(ids[3]);
        Group verse;
        verse.slides = QStringList{"a", "b"};
        verse.defaultBackground = BackgroundRef::media(ids[4]);
        verse.slideOverrides = {{}, {}};
        overrides::setBackground(verse.slideOverrides[1], BackgroundRef::media(ids[5]));
        song.groups << verse;

        Service service;
        service.date = QDate(2026, 12, 27);
        service.defaultBackground = BackgroundRef::media(ids[0]);
        ServiceItem clip, text, sung, slides, colored;
        clip.kind = ServiceItem::Kind::Media;
        clip.ref = ids[1];
        text.kind = ServiceItem::Kind::Text;
        overrides::setBackground(text.overrides, BackgroundRef::media(ids[2]));
        sung.kind = ServiceItem::Kind::Song;
        sung.ref = song.id;
        slides.kind = ServiceItem::Kind::Presentation;
        slides.ref = deck;
        colored.kind = ServiceItem::Kind::Text;
        overrides::setBackground(colored.overrides, BackgroundRef::solid("#336699"));
        service.items = {clip, text, sung, slides, colored};

        const ServiceMedia media = serviceMedia(
            service, [&](const QUuid &id) { return id == song.id ? std::optional(song) : std::nullopt; });
        QCOMPARE(media.date, service.date);
        QCOMPARE(media.assets, ids);
        QCOMPARE(media.presentations, QList<QUuid>{deck});
    }

    void theOrderIsThumbnailsThenComingServicesThenTheNewest()
    {
        const QDate today(2026, 12, 27);
        const MediaAsset a = assetFor('a', "2026-01-01T00:00:00Z"), b = assetFor('b', "2026-02-01T00:00:00Z"),
                         c = assetFor('c', "2026-03-01T00:00:00Z"), d = assetFor('d', "2026-05-01T00:00:00Z"),
                         e = assetFor('e', "2026-06-01T00:00:00Z");
        const Presentation used = deckOf("12", "2026-01-15T00:00:00Z"), unused = deckOf("34", "2026-05-15T00:00:00Z");
        LibraryMedia media;
        media.snapshot = snapshotOf("/library/media", {a, b, c, d, e});
        media.presentations = {used, unused};
        media.templateBackgrounds = {c.id};
        media.services = {{QDate(2027, 1, 3), {a.id, c.id}, {}},
                          {QDate(2026, 12, 20), {d.id}, {}},   // over
                          {QDate(2026, 12, 27), {b.id}, {used.id}}};
        QCOMPARE(letters(downloadOrder(media, today)), QString("te td tc tb ta c b 1 2 a e 3 4 d"));
    }

    void aFileInTwoRowsIsListedOnceAndADamagedRowIsLeftOut()
    {
        MediaAsset good = assetFor('a', "2026-01-01T00:00:00Z"), bad = assetFor('b', "2026-01-01T00:00:00Z");
        bad.file = "../../outside.mov";
        bad.contentHash = "nonsense";
        Presentation deck = deckOf("11", "2026-01-01T00:00:00Z");
        deck.slides << PresentationSlide{};
        LibraryMedia media;
        media.snapshot = snapshotOf("/library/media", {good, bad});
        media.presentations = {deck};
        QStringList order = downloadOrder(media, QDate(2026, 12, 27));
        QCOMPARE(order.size(), 3);
        QCOMPARE(order.first(), thumbnailFile(good.contentHash));
        QVERIFY(order.contains(good.file));
        QVERIFY(order.contains(deck.slides.first().file));
    }

    void aLibraryWithNothingToDownloadSaysNothing()
    {
        importStill("a.png");
        makeDownload();
        runOnce();
        QCOMPARE(m_cloud->downloaded(), QStringList());
        QCOMPARE(m_download->text(), QString());
    }

    void aRunDownloadsTheComingServicesMediaFirst()
    {
        const QString a = importStill("a.png", Qt::red), b = importStill("b.png", Qt::green),
                      c = importStill("c.png", Qt::blue);
        const QString deck = storeDeck("Announcements");
        Service service;
        service.title = "Sunday";
        service.date = QDate::currentDate().addDays(2);
        ServiceItem clip;
        clip.kind = ServiceItem::Kind::Media;
        clip.title = "a";
        clip.ref = QUuid::fromString(a);
        service.items << clip;
        QVERIFY(ServiceStore(*m_songs->library()).save(service).ok);
        const QString slide = PresentationStore(*m_songs->library()).load(QUuid::fromString(deck))->slides.first().file;

        makeDownload();
        m_cloud->remove({fileOf(a), fileOf(b), fileOf(c), thumbnailOf(b), slide});
        m_cloud->hang = true;
        m_download->start();
        QTRY_COMPARE(m_download->text(), QString("Downloading 4 media files from iCloud…"));
        m_cloud->hang = false;
        QTRY_VERIFY(!m_download->running());
        QCOMPARE(m_cloud->downloaded(), (QStringList{thumbnailOf(b), fileOf(a), QFileInfo(slide).fileName(), fileOf(c), fileOf(b)}));
        QCOMPARE(m_download->text(), QString("All media is on this Mac"));

        // Nothing left: the line stays, since this library had something to download.
        runOnce();
        QCOMPARE(m_cloud->downloaded().size(), 5);
        QCOMPARE(m_download->text(), QString("All media is on this Mac"));
    }

    void aFileThatFailsDoesntStopTheOthersAndIsTriedAgain()
    {
        const QString a = importStill("a.png", Qt::red), b = importStill("b.png", Qt::green),
                      c = importStill("c.png", Qt::blue);
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms});
        m_cloud->remove({fileOf(a), fileOf(b), fileOf(c)});
        m_cloud->breakFile(fileOf(c), false);
        m_cloud->breakFile(fileOf(b), true);   // read, but still not on this Mac
        m_download->start();
        QTRY_COMPARE(m_download->text(), QString("2 media files couldn't be downloaded. Check the internet connection."));
        QCOMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
        m_cloud->repairAll();
        QTRY_COMPARE(m_download->text(), QString("All media is on this Mac"));
        QCOMPARE(m_cloud->downloaded(), (QStringList{fileOf(a), fileOf(c), fileOf(b)}));
    }

    void aRunStopsBeforeItFillsTheDisk()
    {
        const QString a = importStill("a.png");
        makeDownload();
        m_cloud->remove({fileOf(a)});
        m_cloud->freeBytes = MediaDownload::kKeepFreeBytes;   // any file would leave less
        runOnce();
        QCOMPARE(m_cloud->downloaded(), QStringList());
        QCOMPARE(m_download->text(), QString("Not enough free space to keep all media on this Mac."));

        m_cloud->freeBytes = MediaDownload::kKeepFreeBytes + 1'000'000;
        runOnce();
        QCOMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
        QCOMPARE(m_download->text(), QString("All media is on this Mac"));
    }

    void anUnknownFreeSpaceDoesntStopARun()
    {
        const QString a = importStill("a.png");
        makeDownload();
        m_cloud->remove({fileOf(a)});
        m_cloud->freeBytes = -1;
        runOnce();
        QCOMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
    }

    void openingALibraryStartsARunAndSoDoesANewFile()
    {
        const QString a = importStill("a.png", Qt::red);
        const QString first = m_songs->folder();
        makeDownload();
        m_cloud->remove({fileOf(a)});
        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        m_download->setTiming({.afterOpening = 1ms, .afterRun = 1h, .afterFailure = 1h});
        QVERIFY(m_songs->openLibrary(first));
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
        QTRY_VERIFY(!m_download->running());

        m_cloud->remove({fileOf(a)});   // found by the run that the import starts
        importStill("b.png", Qt::green);
        QTRY_COMPARE(m_cloud->downloaded().size(), 2);
    }

    void filesAddedDuringARunAreLookedForAfterIt()
    {
        const QString a = importStill("a.png", Qt::red);
        makeDownload({.afterOpening = 1ms, .afterRun = 1h, .afterFailure = 1h});
        m_cloud->remove({fileOf(a)});
        m_cloud->hang = true;
        QTRY_COMPARE(m_cloud->hanging.load(), 1);
        const QString b = importStill("b.png", Qt::green);
        m_cloud->remove({fileOf(b)});
        m_cloud->hang = false;
        QTRY_COMPARE(m_cloud->downloaded(), (QStringList{fileOf(a), fileOf(b)}));
    }

    void aFileRemovedLaterIsFoundByTheNextRun()
    {
        const QString a = importStill("a.png");
        makeDownload({.afterOpening = 1h, .afterRun = 1ms, .afterFailure = 1h});
        m_download->start();
        m_cloud->remove({fileOf(a)});
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
    }

    // The first library's read never returns until the end of the test.
    void anotherLibraryDoesntWaitForAReadThatHangs()
    {
        const QString a = importStill("a.png", Qt::red), b = importStill("b.png", Qt::green);
        const QString first = m_songs->folder();
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1h});
        m_cloud->remove({fileOf(a), fileOf(b)});
        m_cloud->hang = true;
        m_download->start();
        QTRY_COMPARE(m_cloud->hanging.load(), 1);

        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        QCOMPARE(m_cloud->hanging.load(), 1);   // still in the read: nothing waited for it
        QVERIFY(!m_download->running());
        QCOMPARE(m_download->text(), QString());

        // The new library's run doesn't wait for it either.
        const QString c = importStill("c.png", Qt::blue);
        m_cloud->remove({fileOf(c)});
        m_download->start();
        QTRY_COMPARE(m_cloud->hanging.load(), 2);
        m_cloud->hang = false;
        QTRY_COMPARE(m_download->text(), QString("All media is on this Mac"));
        QTRY_COMPARE(m_cloud->hanging.load(), 0);
        QCOMPARE(m_cloud->downloaded(), QStringList{fileOf(c)});   // the first library's run stopped
    }

    void closingTheLibraryStopsTheRun()
    {
        const QString a = importStill("a.png");
        makeDownload();
        m_cloud->remove({fileOf(a)});
        m_cloud->hang = true;
        m_download->start();
        QTRY_COMPARE(m_cloud->hanging.load(), 1);
        m_songs->closeLibrary();
        QVERIFY(!m_download->running());
        m_download->start();
        QVERIFY(!m_download->running());   // no library, so nothing to look at
    }

    void quittingDoesntWaitForAReadThatHangs()
    {
        const QString a = importStill("a.png");
        makeDownload();
        m_cloud->remove({fileOf(a)});
        m_cloud->hang = true;
        m_download->start();
        QTRY_COMPARE(m_cloud->hanging.load(), 1);
        m_download.reset();
        QCOMPARE(m_cloud->hanging.load(), 1);
        m_cloud->hang = false;
        QTRY_COMPARE(m_cloud->hanging.load(), 0);
        QCOMPARE(m_cloud->downloaded(), QStringList());
    }

    // Settings > General shows the line under the library's folder.
    void generalSettingsShowsTheLine()
    {
        const QString a = importStill("a.png");
        m_cloud->remove({fileOf(a)});
        auto *download = m_engine->singletonInstance<MediaDownload *>("Visualis.Ui", "MediaDownload");
        QVERIFY(download);
        download->setFileAccess(m_cloud->access(m_cloud));
        QQmlComponent component(m_engine.get(), "Visualis.Ui", "GeneralPane");
        const std::unique_ptr<QObject> pane(component.create());
        QVERIFY2(pane, qPrintable(component.errorString()));
        auto *line = pane->findChild<QQuickItem *>("mediaDownloadStatus");
        QVERIFY(line);
        QCOMPARE(line->property("text").toString(), QString());
        QVERIFY(!line->property("visible").toBool());
        download->start();
        QTRY_COMPARE(line->property("text").toString(), QString("All media is on this Mac"));
    }

private:
    // Nothing starts by itself unless a test says so.
    void makeDownload(const MediaDownload::Timing &timing = {.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1h})
    {
        m_download = std::make_unique<MediaDownload>(m_songs, media());
        m_download->setFileAccess(m_cloud->access(m_cloud));
        m_download->setTiming(timing);
    }
    void runOnce()
    {
        m_download->start();
        QVERIFY(m_download->running());
        QTRY_VERIFY(!m_download->running());
    }
    QString fileOf(const QString &id) const
    {
        return QFileInfo(media()->snapshot().assets.value(QUuid::fromString(id)).file).fileName();
    }
    QString thumbnailOf(const QString &id) const
    {
        return QFileInfo(thumbnailFile(media()->snapshot().assets.value(QUuid::fromString(id)).contentHash)).fileName();
    }

    std::shared_ptr<FakeCloud> m_cloud;
    std::unique_ptr<MediaDownload> m_download;
};

QTEST_MAIN(MediaDownloadTest)
#include "tst_mediadownload.moc"
