#pragma once

#include <QObject>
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
// network (#620). GLOSSARY.md "Media download".
//
// Each run has a low-priority thread of its own that finds the placeholders and reads them: the thumbnails
// first, then the templates' backgrounds, the coming services' media with the soonest first, and the rest
// with the newest files first. A read of a placeholder can wait for the network for minutes, and nothing can
// end it. So nothing waits for the thread: a run that is stopped, by another library or by quitting, is left
// behind, as MediaPreflight's is.
//
// While something is live, only what the templates and the coming services use is downloaded, so a big
// download doesn't compete with the church's livestream.
class MediaDownload : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // One line for the operator. Empty while the open library has had no media to download.
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

public:
    // macOS removes files because the disk is full, so a run stops before the free space falls below this.
    static constexpr qint64 kKeepFreeBytes = 10'000'000'000;
    // How many days ahead a service's media is downloaded before the rest of the library's.
    static constexpr int kComingDays = 14;

    // How files are checked and read, on the run's thread. macOS makes the placeholders itself, so tests
    // pass their own.
    struct FileAccess {
        std::function<bool(const QString &path)> needsDownload;
        // Reads the file to its end, which makes macOS download it, and returns whether that worked. `stop` is
        // set when the run is stopped, but it can't end a read that waits for the network.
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
    };

    MediaDownload(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    ~MediaDownload() override;
    static MediaDownload *create(QQmlEngine *qml, QJSEngine *);

    // Whether something is live (serviceLiveCheck in the app). Without it, nothing ever is.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }
    // Both are for tests. The file access applies from the next run. The timing restarts the wait for it.
    void setFileAccess(FileAccess files) { m_files = std::move(files); }
    void setTiming(const Timing &timing);

    // Starts a run now, unless one is running or no library is open.
    void start();

    bool running() const { return m_run != nullptr; }
    QString text() const { return m_text; }

signals:
    void textChanged();

private:
    // Counts images, videos and slides. Thumbnails aren't counted, so 3 videos are 3 media files.
    struct Progress {
        int needed = 0;
        int done = 0;
        int failed = 0;
        int waiting = 0;   // left for when nothing is live
        bool diskFull = false;
    };
    struct Job;

    static void downloadAll(const Job &job, const std::function<void(const Progress &)> &report);
    void followLibrary();
    void startUnlessLive();
    bool isLive() const { return m_isLive && m_isLive(); }
    void stop();
    void finish();
    void updateText();

    SongLibrary *m_songs;
    MediaLibrary *m_media;
    std::function<bool()> m_isLive;
    FileAccess m_files;
    Timing m_timing;
    QTimer m_next;
    QTimer m_liveCheck;
    QFutureWatcher<Progress> *m_run = nullptr;
    std::shared_ptr<std::atomic_bool> m_stop;
    std::shared_ptr<std::atomic_bool> m_live;   // for the run in hand
    QString m_folder;            // the open library's media folder
    bool m_opened = false;       // the run after opening the library has started
    Progress m_progress;         // the run in hand's, or the last one's until that has looked
    bool m_everNeeded = false;   // since the library opened
    QString m_text;
};
