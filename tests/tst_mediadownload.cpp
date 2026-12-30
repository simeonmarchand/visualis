#include "library/mediadownload.h"
#include "operatorharness.h"
#include "service/servicestore.h"
#include "template/templatestore.h"
#include "testbuild.h"

#include <QFileInfo>
#include <QMutex>
#include <QQmlComponent>
#include <QtTest>

#include <map>

using namespace std::chrono_literals;
using namespace visualis;

namespace {

// A fake iCloud. It sets which files are placeholders and what reading one does.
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
    // How often a file was read, whether or not that worked.
    int readsOf(const QString &path) const
    {
        QMutexLocker lock(&m_mutex);
        return m_reads.value(QFileInfo(path).fileName());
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
        ++m_reads[name];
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
    QHash<QString, int> m_reads;
};

} // namespace

// Visualis downloads the media that iCloud removed from this Mac before a service needs it (#620).
class MediaDownloadTest : public LibraryHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QVERIFY(initHarness());
        m_cloud = std::make_shared<FakeCloud>();
        m_isLive = false;
    }
    void cleanup()
    {
        m_cloud->hang = false;
        QVERIFY(!m_cloud->onGuiThread);
        m_download.reset();
        m_engine.reset();
    }

    void aLibraryWithNothingToDownloadSaysNothing()
    {
        importStill("a.png");
        makeDownload();
        runOnce();
        QCOMPARE(m_cloud->downloaded(), QStringList());
        QCOMPARE(m_download->text(), QString());
    }

    void aRunDownloadsWhatIsNeededSoonFirst()
    {
        const QString a = importStill("a.png", Qt::red), b = importStill("b.png", Qt::green),
                      c = importStill("c.png", Qt::blue), d = importStill("d.png", Qt::yellow);
        const QUuid deck = QUuid::fromString(storeDeck("Announcements"));
        const QString slide = QFileInfo(PresentationStore(*m_songs->library()).load(deck)->slides.first().file).fileName();
        setAge({d, c, b, a});
        saveService(9, ServiceItem::Kind::Media, QUuid::fromString(a));
        saveService(2, ServiceItem::Kind::Presentation, deck);
        Template tmpl = builtInLyricsTemplate();
        tmpl.id = QUuid();
        tmpl.name = "Ours";
        tmpl.background = BackgroundRef::media(QUuid::fromString(b));
        QVERIFY(TemplateStore(*m_songs->library()).save(tmpl).ok);
        QVERIFY(m_songs->openLibrary(m_songs->folder()));   // reads the templates again

        makeDownload();
        m_cloud->remove({fileOf(a), fileOf(b), fileOf(c), fileOf(d), thumbnailOf(c), slide});
        m_cloud->hang = true;
        m_download->start();
        QTRY_COMPARE(m_download->text(), QString("Downloading 5 media files from iCloud…"));   // not the thumbnail
        m_cloud->hang = false;
        QTRY_VERIFY(!m_download->running());
        QCOMPARE(m_cloud->downloaded(), (QStringList{thumbnailOf(c), fileOf(b), slide, fileOf(a), fileOf(d), fileOf(c)}));
        QCOMPARE(m_download->text(), QString("All media is on this Mac"));

        // Nothing is left to download. The line stays, because this library had something to download.
        runOnce();
        QCOMPARE(m_cloud->downloaded().size(), 6);
        QCOMPARE(m_download->text(), QString("All media is on this Mac"));
    }

    void aServiceIsNeededSoonFromTodayToTwoWeeksAhead()
    {
        const QString yesterday = importStill("a.png", Qt::red), today = importStill("b.png", Qt::green),
                      twoWeeks = importStill("c.png", Qt::blue), later = importStill("d.png", Qt::yellow);
        setAge({yesterday, later, twoWeeks, today});
        saveService(-1, ServiceItem::Kind::Media, QUuid::fromString(yesterday));
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(today));
        saveService(14, ServiceItem::Kind::Media, QUuid::fromString(twoWeeks));
        saveService(15, ServiceItem::Kind::Media, QUuid::fromString(later));
        makeDownload();
        m_cloud->remove({fileOf(yesterday), fileOf(today), fileOf(twoWeeks), fileOf(later)});
        runOnce();
        QCOMPARE(m_cloud->downloaded(), (QStringList{fileOf(today), fileOf(twoWeeks), fileOf(yesterday), fileOf(later)}));
    }

    // Visualis may be opened just before a service, so the run after opening starts even then.
    void whileSomethingIsLiveOnlyWhatIsNeededSoonIsDownloaded()
    {
        const QString soon = importStill("a.png", Qt::red), other = importStill("b.png", Qt::green);
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(soon));
        m_cloud->remove({fileOf(soon), thumbnailOf(soon), fileOf(other), thumbnailOf(other)});
        m_isLive = true;
        makeDownload({.afterOpening = 1ms, .afterRun = 1h, .afterFailure = 1h, .whileLive = 1ms});
        QTRY_COMPARE(m_download->text(), QString("1 media file will be downloaded when nothing is live."));
        QTRY_VERIFY(!m_download->running());
        QCOMPARE(m_cloud->downloaded(), (QStringList{thumbnailOf(soon), fileOf(soon)}));
        m_isLive = false;
        QTRY_COMPARE(m_download->text(), QString("All media is on this Mac"));
        QCOMPARE(m_cloud->downloaded(), (QStringList{thumbnailOf(soon), fileOf(soon), thumbnailOf(other), fileOf(other)}));
    }

    void goingLiveDuringARunLeavesTheRestForLater()
    {
        const QString a = importStill("a.png", Qt::red), b = importStill("b.png", Qt::green);
        setAge({a, b});
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1h, .whileLive = 1h, .liveCheck = 1ms});
        m_cloud->remove({fileOf(a), fileOf(b)});
        m_cloud->hang = true;
        m_download->start();
        QTRY_COMPARE(m_cloud->hanging.load(), 1);
        m_isLive = true;
        const int checks = m_liveChecks;
        QTRY_VERIFY(m_liveChecks > checks);
        m_cloud->hang = false;
        QTRY_VERIFY(!m_download->running());
        QCOMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
        QCOMPARE(m_download->text(), QString("1 media file will be downloaded when nothing is live."));
    }

    void laterRunsWaitWhileSomethingIsLive()
    {
        const QString soon = importStill("a.png");
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(soon));
        m_isLive = true;
        makeDownload({.afterOpening = 1h, .afterRun = 1ms, .afterFailure = 1ms, .whileLive = 1ms});
        runOnce();
        m_cloud->remove({fileOf(soon)});
        const int checks = m_liveChecks;
        QTRY_VERIFY(m_liveChecks > checks + 5);
        QCOMPARE(m_cloud->downloaded(), QStringList());
        m_isLive = false;
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(soon)});
    }

    // Wi-Fi may not be up yet when Visualis opens just before a service.
    void aFailedFileThatIsNeededSoonIsTriedAgainWhileLive()
    {
        const QString soon = importStill("a.png");
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(soon));
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms, .whileLive = 1h});
        m_cloud->remove({fileOf(soon)});
        m_cloud->breakFile(fileOf(soon), false);
        m_isLive = true;   // before the first run, so every retry starts while live
        m_download->start();
        QTRY_COMPARE(m_download->text(), QString("1 media file couldn't be downloaded. Check the internet connection."));
        m_cloud->repairAll();
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(soon)});
    }

    void anyOtherFailedFileWaitsWhileLive()
    {
        const QString other = importStill("a.png");
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms, .whileLive = 1ms});
        m_cloud->remove({fileOf(other)});
        m_cloud->breakFile(fileOf(other), false);
        runOnce();
        m_isLive = true;
        QTRY_VERIFY(!m_download->running());
        const int checks = m_liveChecks, reads = m_cloud->readsOf(fileOf(other));
        QTRY_VERIFY(m_liveChecks > checks + 5);
        QCOMPARE(m_cloud->readsOf(fileOf(other)), reads);
        m_cloud->repairAll();
        m_isLive = false;
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(other)});
    }

    void aFileThatFailsDoesntStopTheOthersAndIsTriedAgain()
    {
        const QString a = importStill("a.png", Qt::red), b = importStill("b.png", Qt::green),
                      c = importStill("c.png", Qt::blue);
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms});
        // The thumbnail has the same hash as its image, which must still be tried again.
        m_cloud->remove({fileOf(a), fileOf(b), thumbnailOf(b), fileOf(c)});
        m_cloud->breakFile(fileOf(b), false);
        m_cloud->breakFile(fileOf(c), false);
        m_download->start();
        QTRY_COMPARE(m_download->text(), QString("2 media files couldn't be downloaded. Check the internet connection."));
        QCOMPARE(m_cloud->downloaded(), (QStringList{thumbnailOf(b), fileOf(a)}));
        m_cloud->repairAll();
        QTRY_COMPARE(m_download->text(), QString("All media is on this Mac"));
        QCOMPARE(sorted(m_cloud->downloaded()), sorted({thumbnailOf(b), fileOf(a), fileOf(b), fileOf(c)}));
    }

    void aFailedThumbnailIsTriedAgain()
    {
        const QString a = importStill("a.png");
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms});
        m_cloud->remove({thumbnailOf(a)});
        m_cloud->breakFile(thumbnailOf(a), false);
        runOnce();
        m_cloud->repairAll();
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{thumbnailOf(a)});
    }

    // macOS would remove it again, and the two would use the church's connection all day.
    void aFileThatMacOSRemovesAgainStaysInICloudUnlessItIsNeededSoon()
    {
        const QString soon = importStill("a.png", Qt::red), other = importStill("b.png", Qt::green);
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(soon));
        makeDownload();
        const QStringList both{fileOf(soon), fileOf(other)};
        m_cloud->remove(both);
        runOnce();
        QCOMPARE(m_cloud->downloaded(), both);
        m_cloud->remove(both);
        runOnce();
        QCOMPARE(m_cloud->downloaded(), both + QStringList{fileOf(soon)});
        const QString line = "1 media file is only in iCloud. Visualis will download it when a service needs it.";
        QCOMPARE(m_download->text(), line);

        // Opening a library starts over.
        const QString folder = m_songs->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath("elsewhere")));
        QVERIFY(m_songs->openLibrary(folder));
        runOnce();
        QCOMPARE(m_cloud->downloaded().size(), 4);
        QCOMPARE(m_cloud->downloaded().last(), fileOf(other));
    }

    void aFileThatIsStillInICloudAfterAGoodReadIsReadOnce()
    {
        const QString a = importStill("a.png");
        makeDownload();
        m_cloud->remove({fileOf(a)});
        m_cloud->breakFile(fileOf(a), true);
        const QString line = "1 media file is only in iCloud. Visualis will download it when a service needs it.";
        for (int run = 0; run < 2; ++run) {
            runOnce();
            QCOMPARE(m_download->text(), line);
            QCOMPARE(m_cloud->readsOf(fileOf(a)), 1);
        }
    }

    void aFileNeededSoonThatIsStillInICloudWaitsForTheHourlyRun()
    {
        const QString soon = importStill("a.png");
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(soon));
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms});
        m_cloud->remove({fileOf(soon)});
        m_cloud->breakFile(fileOf(soon), true);
        runOnce();
        QTest::qWait(100);   // an early retry would start after 1 ms
        QCOMPARE(m_cloud->readsOf(fileOf(soon)), 1);
        runOnce();
        QCOMPARE(m_cloud->readsOf(fileOf(soon)), 2);
    }

    // One file's retries while live must not download another file again and again.
    void aFileThatWasReadIsNotReadAgainWhileLive()
    {
        const QString failing = importStill("a.png", Qt::red), removed = importStill("b.png", Qt::green);
        saveService(0, ServiceItem::Kind::Media, QUuid::fromString(failing));
        saveService(1, ServiceItem::Kind::Media, QUuid::fromString(removed));
        makeDownload({.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1ms, .whileLive = 1ms});
        m_cloud->remove({fileOf(failing), fileOf(removed)});
        m_cloud->breakFile(fileOf(failing), false);
        m_cloud->breakFile(fileOf(removed), true);
        m_isLive = true;
        m_download->start();
        QTRY_VERIFY(m_cloud->readsOf(fileOf(failing)) >= 4);
        QCOMPARE(m_cloud->readsOf(fileOf(removed)), 1);
        m_isLive = false;
        QTRY_VERIFY(m_cloud->readsOf(fileOf(removed)) >= 2);
    }

    // Finding nothing there doesn't mean that all media is on this Mac.
    void aMediaFolderThatIsGoneShowsNoLine()
    {
        const QString a = importStill("a.png");
        makeDownload();
        m_cloud->remove({fileOf(a)});
        runOnce();
        QCOMPARE(m_download->text(), QString("All media is on this Mac"));
        const QString folder = media()->snapshot().folder;
        QVERIFY(QDir().rename(folder, folder + ".unplugged"));
        runOnce();
        QCOMPARE(m_download->text(), QString());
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

    void openingALibraryStartsARun()
    {
        const QString a = importStill("a.png", Qt::red);
        const QString first = m_songs->folder();
        makeDownload();
        m_cloud->remove({fileOf(a)});
        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        m_download->setTiming({.afterOpening = 1ms, .afterRun = 1h, .afterFailure = 1h});
        QVERIFY(m_songs->openLibrary(first));
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
    }

    void aFileRemovedLaterIsFoundByTheNextRun()
    {
        const QString a = importStill("a.png");
        makeDownload({.afterOpening = 1h, .afterRun = 1ms, .afterFailure = 1h});
        m_download->start();
        m_cloud->remove({fileOf(a)});
        QTRY_COMPARE(m_cloud->downloaded(), QStringList{fileOf(a)});
    }

    // The first library's read doesn't return until the end of the test.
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

        // The new library's run doesn't wait for that read either.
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
    // No run starts by itself unless a test asks for it.
    void makeDownload(const MediaDownload::Timing &timing = {.afterOpening = 1h, .afterRun = 1h, .afterFailure = 1h})
    {
        m_download = std::make_unique<MediaDownload>(m_songs, media());
        m_download->setFileAccess(m_cloud->access(m_cloud));
        m_download->setLiveCheck([this] { ++m_liveChecks; return m_isLive; });
        m_download->setTiming(timing);
    }
    static QStringList sorted(QStringList list)
    {
        list.sort();
        return list;
    }
    // Saves a service with one item, dated `days` from today.
    void saveService(int days, ServiceItem::Kind kind, const QUuid &shown)
    {
        Service service;
        service.title = "Service";
        service.date = QDate::currentDate().addDays(days);
        ServiceItem item;
        item.kind = kind;
        item.title = "item";
        item.ref = shown;
        service.items << item;
        QVERIFY(ServiceStore(*m_songs->library()).save(service).ok);
    }
    // Sets the modification times of the assets' files, newest first.
    void setAge(const QStringList &ids)
    {
        QDateTime time = QDateTime::currentDateTimeUtc();
        for (const QString &id : ids) {
            QFile file(media()->snapshot().folder + '/' + media()->snapshot().assets.value(QUuid::fromString(id)).file);
            QVERIFY(file.open(QIODevice::ReadWrite));
            time = time.addSecs(-3600);
            QVERIFY(file.setFileTime(time, QFileDevice::FileModificationTime));
        }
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
    bool m_isLive = false;
    int m_liveChecks = 0;   // how often a download has asked
    std::unique_ptr<MediaDownload> m_download;
};

QTEST_MAIN(MediaDownloadTest)
#include "tst_mediadownload.moc"
