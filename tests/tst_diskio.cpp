#include "library/diskio.h"
#include "library/mediapreflight.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <atomic>

#ifdef Q_OS_MACOS
#include <sys/resource.h>
#endif

using namespace visualis;

namespace {

int currentThreadDiskIoPolicy()
{
#ifdef Q_OS_MACOS
    return getiopolicy_np(IOPOL_TYPE_DISK, IOPOL_SCOPE_THREAD);
#else
    return 0;
#endif
}

} // namespace

// #502: background disk workers must throttle their own thread's disk I/O so they don't starve
// live video playback on the outputs, while leaving the GUI thread unthrottled. Checked
// against what macOS itself reports via getiopolicy_np.
class DiskIoTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
#ifndef Q_OS_MACOS
        QSKIP("disk I/O throttling is only implemented on macOS so far");
#endif
#ifdef Q_OS_MACOS
        QCOMPARE(currentThreadDiskIoPolicy(), IOPOL_DEFAULT);
#endif
    }

    void throttleSetsWorkerThreadPolicyWithoutAffectingCaller()
    {
#ifdef Q_OS_MACOS
        int before = -1;
        int after = -1;
        int afterRepeat = -1;
        bool firstOk = false;
        bool repeatOk = false;

        QThread *worker = QThread::create([&] {
            before = currentThreadDiskIoPolicy();
            firstOk = throttleThreadDiskIo();
            after = currentThreadDiskIoPolicy();
            repeatOk = throttleThreadDiskIo();
            afterRepeat = currentThreadDiskIoPolicy();
        });
        worker->start();
        QVERIFY(worker->wait(5000));
        delete worker;

        QCOMPARE(before, IOPOL_DEFAULT);
        QVERIFY(firstOk);
        QCOMPARE(after, IOPOL_THROTTLE);
        QVERIFY(repeatOk);
        QCOMPARE(afterRepeat, IOPOL_THROTTLE);
        QCOMPARE(currentThreadDiskIoPolicy(), IOPOL_DEFAULT);
#endif
    }

    void mediaPreflightRunsWithThrottledDiskIo()
    {
#ifdef Q_OS_MACOS
        QTemporaryDir temp;
        QVERIFY(temp.isValid());

        const QByteArray payload("visualis-diskio-test-image");
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        const QString rel = hash.left(2) + QLatin1Char('/') + hash + QStringLiteral(".png");
        QVERIFY(QDir(temp.path()).mkpath(hash.left(2)));
        QFile file(temp.filePath(rel));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(payload), payload.size());
        file.close();

        MediaAsset asset;
        asset.id = QUuid::createUuid();
        asset.contentHash = hash;
        asset.file = rel;
        asset.originalName = QStringLiteral("bg.png");
        asset.kind = MediaAsset::Kind::Image;

        const MediaSnapshot snap = snapshotOf(temp.path(), {asset});
        MediaPreflight preflight([snap] { return snap; });

        std::atomic_int observedPolicy{-1};
        preflight.setDecode([&observedPolicy](const QString &, MediaAsset::Kind) {
            observedPolicy.store(currentThreadDiskIoPolicy());
            return QString();
        });

        preflight.verify({asset.id});
        QTRY_VERIFY(!preflight.checking());

        QCOMPARE(observedPolicy.load(), IOPOL_THROTTLE);
        QCOMPARE(preflight.checks().value(asset.id).status, MediaStatus::Ok);
        QCOMPARE(currentThreadDiskIoPolicy(), IOPOL_DEFAULT);
#endif
    }
};

QTEST_GUILESS_MAIN(DiskIoTest)
#include "tst_diskio.moc"
