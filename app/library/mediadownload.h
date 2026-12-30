#pragma once

#include "media/mediaresolve.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>

class MediaLibrary;
class QJSEngine;
class QQmlEngine;
class SongLibrary;
template <typename T> class QFutureWatcher;

// Downloads the library's media that iCloud removed from this Mac, so picking a video never waits for the
// network (#620). See "Media download" in GLOSSARY.md.
//
// Each run has its own low-priority thread, which finds the placeholders and reads them in this order: the
// thumbnails, the templates' backgrounds, the coming services' media (soonest first), and the rest (newest
// files first). A read of a placeholder can wait for the network for minutes, and nothing can end it. So
// nothing waits for the thread. When another library opens or Visualis quits, the run is stopped and its
// thread is abandoned, as MediaPreflight's is.
//
// While something is live, a run downloads only what the templates and the coming services use, so a big
// download doesn't compete with the church's livestream. Later runs wait until nothing is live, except a
// retry of a file that is needed soon.
//
// It also reports which files are in iCloud (#631). It keeps MediaLibrary's snapshot().inCloud current, and the
// tiles, the checks and the background controls read that. When the media check finds a file in iCloud before a
// run does, it adds the file (MediaLibrary::noteInCloud). While any file is in iCloud, a second worker checks
// those files every few seconds. The player or Finder may have downloaded one, or the run may be waiting for
// another.
//
// A file that macOS removes again after it was downloaded stays in iCloud until it's needed soon. Otherwise
// the two would download and remove the same files all day. While something is live, it stays there anyway.
class MediaDownload : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // One line for the operator. It is empty while the open library has had no media to download, and
    // when its media folder is gone.
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

public:
    // macOS removes files because the disk is full, so a run stops before the free space falls below this.
    static constexpr qint64 kKeepFreeBytes = 10'000'000'000;
    // How many days ahead a service's media is downloaded before the rest of the library's.
    static constexpr int kComingDays = 14;

    // How the run's thread checks and reads files. Only macOS can make placeholders, so tests pass their
    // own functions.
    struct FileAccess {
        std::function<bool(const QString &path)> needsDownload;
        // Reads the file to its end, which makes macOS download it, and returns whether that worked. `stop`
        // is set when the run is stopped, but it can't end a read that is waiting for the network.
        std::function<bool(const QString &path, const std::atomic_bool &stop)> download;
        // Returns the free space on the folder's disk, or -1 when it isn't known.
        std::function<qint64(const QString &folder)> freeBytes;
    };
    struct Timing {
        std::chrono::milliseconds afterOpening = std::chrono::seconds(3);
        std::chrono::milliseconds afterRun = std::chrono::hours(1);   // macOS can remove a file again
        std::chrono::milliseconds afterFailure = std::chrono::minutes(10);
        std::chrono::milliseconds whileLive = std::chrono::minutes(15);   // how often a waiting run looks again
        std::chrono::milliseconds liveCheck = std::chrono::seconds(1);    // during a run
        std::chrono::milliseconds look = std::chrono::seconds(5);   // for files that arrived, while any is in iCloud
    };

    MediaDownload(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    ~MediaDownload() override;
    static MediaDownload *create(QQmlEngine *qml, QJSEngine *);

    // Whether something is live. The app passes serviceLiveCheck. Without a check, nothing counts as live.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }
    // Both are for tests. The file access applies from the next run. Setting the timing restarts the wait
    // for the next run.
    void setFileAccess(FileAccess files) { m_files = std::move(files); }
    void setTiming(const Timing &timing);

    // Starts a run now, unless one is running or no library is open.
    void start();

    bool running() const { return m_run != nullptr; }
    QString text() const { return m_text; }

signals:
    void textChanged();

private:
    // When the next run starts. Later ones win.
    enum class Next { AfterRun, WhenNotLive, Retry, RetryEvenLive };
    // Counts images, videos and slides. Thumbnails aren't counted, so 3 videos are 3 media files.
    struct Progress {
        int needed = 0;
        int done = 0;
        int failed = 0;
        int waiting = 0;   // left for when nothing is live
        int inCloud = 0;   // not in `needed`: macOS removed them after they were downloaded
        bool diskFull = false;
        bool folderGone = false;   // for example, the library's drive was unplugged
        QString read;   // the file that was just read to its end, if one was
        // Holds the state of each file in this report, by content hash, for MediaSnapshot::inCloud. Ok means the
        // file is on this Mac. With `scanned`, it lists every file that isn't.
        QHash<QString, visualis::MediaStatus> states;
        bool scanned = false;
        QSet<QString> left;   // with `scanned`: the hashes of the files that the run leaves in iCloud
        Next next = Next::AfterRun;
    };
    struct Job;

    static void downloadAll(const Job &job, const std::function<void(const Progress &)> &report);
    void followLibrary();
    void startUnlessLive();
    bool isLive() const { return m_isLive && m_isLive(); }
    void stop();
    void finish();
    void publish(const Progress &progress);
    // Checks on its own thread whether the files in iCloud have arrived.
    void look();
    void updateText();

    SongLibrary *m_songs;
    MediaLibrary *m_media;
    std::function<bool()> m_isLive;
    FileAccess m_files;
    Timing m_timing;
    QTimer m_next;
    QTimer m_liveCheck;
    QTimer m_look;
    bool m_looking = false;
    QFutureWatcher<Progress> *m_run = nullptr;
    std::shared_ptr<std::atomic_bool> m_stop;
    std::shared_ptr<std::atomic_bool> m_live;   // for the run in hand
    QString m_folder;            // the open library's media folder
    bool m_opened = false;       // the run after opening the library has started
    Progress m_progress;         // the run in hand's, or the last one's until that has looked
    bool m_everNeeded = false;   // since the library opened
    QSet<QString> m_read;        // the files read to their end since the library opened
    QString m_text;
};
