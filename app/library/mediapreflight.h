#pragma once

#include "live/preflight.h"
#include "media/mediaresolve.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QUuid>

#include <atomic>
#include <functional>
#include <memory>

template <typename T> class QFutureWatcher;

// Verifies media assets for the missing-media preflight (#100) on a worker thread, so a big
// service never holds up the operator window. Results come in one asset at a time.
//
// One run at a time: a new one stops the run in hand, whose late results are dropped. Each
// run has a thread of its own, not the global pool's, so a decode that never returns (a
// damaged video) can't hold up the still backgrounds' decodes; such a thread is left behind
// when its run is stopped, as the media import's is (#115).
class MediaPreflight : public QObject
{
    Q_OBJECT

public:
    struct Verified {
        QUuid asset;
        visualis::MediaCheck check;
    };

    // `snapshot` is read on this thread when a run starts.
    explicit MediaPreflight(std::function<visualis::MediaSnapshot()> snapshot, QObject *parent = nullptr);
    ~MediaPreflight() override;

    // How a file is decoded: probeMedia unless a test says otherwise.
    void setDecode(visualis::MediaDecode decode) { m_decode = std::move(decode); }
    // Sets how a file in iCloud is recognized. It is notDownloaded unless a test replaces it.
    void setNeedsDownload(visualis::NeedsDownload needsDownload) { m_needsDownload = std::move(needsDownload); }

    // Verifies `assets` again, stopping the run in hand. An asset's last result stays until
    // its new one comes in, so a badge doesn't flicker off and on; results for assets not in
    // `assets` are dropped.
    void verify(const QList<QUuid> &assets);
    // Verifies those of `assets` with no result yet, and whatever the run in hand hadn't got
    // to: for an edit that brings in new media, without verifying the rest again.
    void verifyNew(const QList<QUuid> &assets);
    // Stops, and forgets every result and file it knew was good: another library.
    void forget();

    // The snapshot's inCloud changed (#631). This updates the results and verifies the outdated ones.
    void downloadsChanged();

    bool checking() const { return m_watcher != nullptr; }
    // The results, with the media download's newest state for the files in iCloud.
    visualis::MediaChecks checks() const;

signals:
    // A result came in, or a run started or ended.
    void changed();
    // The check found this asset's file in iCloud. It didn't read the file, so nothing was downloaded.
    void foundInCloud(const QUuid &asset);

private:
    void start(const QList<QUuid> &assets);
    void stop();
    void take(const Verified &v);
    // Verifies the files that were in iCloud and have since arrived, and the missing ones that turned up in
    // iCloud. Returns whether there were any.
    bool verifyOutdated();

    std::function<visualis::MediaSnapshot()> m_snapshot;
    visualis::MediaDecode m_decode;
    visualis::NeedsDownload m_needsDownload = visualis::notDownloaded;
    visualis::MediaChecks m_checks;   // as verified
    bool m_downloadsChanged = false;  // during the run in hand
    QSet<QUuid> m_turnedUp;           // assets that were missing when their files turned up in iCloud
    bool m_taking = false;            // in take(), which emits changed() itself
    QHash<QUuid, visualis::KnownGood> m_knownGood;   // so an unchanged file isn't hashed again
    QList<QUuid> m_waiting;                          // the run in hand's assets with no result yet
    QFutureWatcher<Verified> *m_watcher = nullptr;
    std::shared_ptr<std::atomic_bool> m_stop;
};
