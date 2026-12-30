#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUuid>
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
// Each run has a low-priority thread of its own that finds the placeholders and reads them, in the order
// downloadOrder gives. A read of a placeholder can wait for the network for minutes, and nothing can end
// it. So nothing waits for the thread: a run that is stopped, by another library or by quitting, is left
// behind, as MediaPreflight's is.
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

    // How files are checked and read, on the run's thread. macOS makes the placeholders itself, so tests
    // pass their own.
    struct FileAccess {
        std::function<bool(const QString &path)> needsDownload;
        // Returns whether the file was read to its end. `stop` is set when the run is stopped.
        std::function<bool(const QString &path, const std::atomic_bool &stop)> download;
        // Returns the free space on the folder's disk, or -1 when it isn't known.
        std::function<qint64(const QString &folder)> freeBytes;
    };
    struct Timing {
        std::chrono::milliseconds afterOpening = std::chrono::seconds(3);   // also after the library gains files
        std::chrono::milliseconds afterRun = std::chrono::hours(1);         // macOS can remove a file again
        std::chrono::milliseconds afterFailure = std::chrono::minutes(10);
    };

    MediaDownload(SongLibrary *songs, MediaLibrary *media, QObject *parent = nullptr);
    ~MediaDownload() override;
    static MediaDownload *create(QQmlEngine *qml, QJSEngine *);

    // Both are for tests. The file access applies from the next run. The timing restarts the wait for it.
    void setFileAccess(FileAccess files) { m_files = std::move(files); }
    void setTiming(const Timing &timing);

    // Looks for media to download now. During a run, looks again after it.
    void start();

    bool running() const { return m_run != nullptr; }
    QString text() const { return m_text; }

signals:
    void textChanged();

private:
    // Counts media files, not files on disk: a thumbnail and its image or video are one.
    struct Progress {
        int needed = 0;
        int done = 0;
        int failed = 0;
        bool diskFull = false;
    };

    void followLibrary();
    void stop();
    void finish();
    void updateText();

    SongLibrary *m_songs;
    MediaLibrary *m_media;
    FileAccess m_files;
    Timing m_timing;
    QTimer m_next;
    QFutureWatcher<Progress> *m_run = nullptr;
    std::shared_ptr<std::atomic_bool> m_stop;
    bool m_again = false;        // start() was called during the run
    QString m_folder;            // the open library's media folder
    QSet<QUuid> m_known;         // the assets it had when last looked at
    Progress m_progress;         // the run in hand's, or the last one's until that has found something
    bool m_everNeeded = false;   // since the library opened
    QString m_text;
};
