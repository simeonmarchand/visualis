#pragma once

#include "media/mediaasset.h"
#include "media/mediaresolve.h"
#include "media/mediastore.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

struct MediaImportFile;
class QJSEngine;
class QQmlEngine;
class QThread;
class SongLibrary;

// The media pane's view of the library's images and videos (#97): the searchable thumbnail
// grid, importing, and deleting. The library itself is SongLibrary's; this follows it.
//
// An import copies, hashes, probes, and thumbnails each file on a worker thread, into
// media/.partial/ only; the worker never opens the library or touches a published file. This
// object, on the GUI thread, is the one place that publishes copies (a rename), saves their
// rows, and deletes media, so those never race (#97 review). A save never waits for another
// program's lock: it's retried on the next poll until a deadline (#88).
//
// This relies on one Visualis process per library, which the library lock (#109) enforces:
// a second process can't open it, so the cross-process races in the #104 review (H2, M4, M5)
// can't happen. Within the process, the GUI thread is the only place that publishes and deletes.
class MediaLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY assetsChanged)
    // Returns the assets matching the search, sorted by name. Each map has id, name, title,
    // kind, thumbnail, details, atEnd, scaling, stillMs and stillLength. title is the name without its extension. kind is
    // "image" or "video". thumbnail is a file URL or empty. atEnd is "loop", "hold" or "next". scaling is
    // "default", "fill" or "fit". stillMs is how long a still stays up (#574). 0 means until something
    // replaces it. stillLength is stillMs as text, such as "0:10", or empty.
    Q_PROPERTY(QVariantList assets READ assets NOTIFY assetsChanged)
    // Counts changes to the library's assets. Search changes don't count. A binding that
    // calls asset(id) reads this so it re-evaluates when the assets change.
    Q_PROPERTY(int revision READ revision NOTIFY snapshotChanged)
    // Counts changes to which files are in iCloud and not on this Mac (#631). A binding that calls
    // inCloudText(id) reads this.
    Q_PROPERTY(int inCloudRevision READ inCloudRevision NOTIFY inCloudChanged)
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(QString reportSummary READ reportSummary NOTIFY reportChanged)
    Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)
    Q_PROPERTY(QString importProgress READ importProgress NOTIFY importProgressChanged)

public:
    explicit MediaLibrary(SongLibrary *songs, QObject *parent = nullptr);
    ~MediaLibrary() override;
    static MediaLibrary *create(QQmlEngine *qml, QJSEngine *);

    // Imports the files, and the images and videos directly inside any folders. One import
    // at a time: false, with nothing started, while one runs or when no library is open.
    Q_INVOKABLE bool importFiles(const QList<QUrl> &urls) { return importFiles(urls, {}); }
    // How an import ended. `assets` lists the imported files that are now in the library, in the order they
    // were read. It includes files that the library already had. When `assets` is empty, `why` gives the
    // reason the first file wasn't imported.
    struct ImportOutcome {
        QList<QUuid> assets;
        QString why;
    };
    // Called exactly once when an import ends, before MediaLibrary makes the import's report. If the app quits
    // first, it's never called. It returns the report's line on what it did with the files, or "". If another
    // library was opened during the import, it gets no files, even if some were already imported.
    using ImportEnded = std::function<QString(const ImportOutcome &outcome)>;
    bool importFiles(const QList<QUrl> &urls, ImportEnded ended);
    // Whether `file` is a local image or video, judged by its name. Drop targets use this. The import reads the
    // file itself.
    Q_INVOKABLE bool canImport(const QUrl &file) const;
    // Stops after the file in hand; a file being copied is abandoned and its copy removed.
    Q_INVOKABLE void stopImport();
    // What uses the asset (MediaStore::usedBy), as the delete dialog names it: services by title,
    // then `the song “X”`, `the template “X”`, `the prop “X”` and `the church logo`.
    // The dialog adds the keys and MIDI cues, which InputMappings::runs knows.
    // A list of strings, or undefined when the library couldn't be read. The dialog uses undefined to
    // tell a failed read from a file that nothing uses.
    Q_INVOKABLE QVariant usedBy(const QString &id) const;
    // Returns one asset in the same form as `assets`, ignoring the search. Returns {} when no
    // asset has that id.
    Q_INVOKABLE QVariantMap asset(const QString &id) const;
    // Returns these assets in this order and in the same form as `assets`. Leaves out assets that don't
    // match `search` and ids that no asset has. Used to show a media playlist (#419).
    Q_INVOKABLE QVariantList assetsIn(const QStringList &ids, const QString &search) const;
    Q_INVOKABLE bool removeAsset(const QString &id);
    // Sets the video's end action to "loop", "hold" (#495) or "next" (#574) and emits atEndChanged. The save fails
    // when the end action is unknown, the library is busy, or the asset was deleted or isn't a
    // video. The report then gives the reason.
    Q_INVOKABLE bool setAtEnd(const QString &id, const QString &atEnd);
    // Sets an image's or video's scaling to "default", "fill" or "fit" (#420) and emits
    // scalingChanged. The save fails when the scaling is unknown, the library is busy, or the asset
    // was deleted. The report then gives the reason.
    Q_INVOKABLE bool setScaling(const QString &id, const QString &scaling);

    // Sets how long the stills stay up before the next file in their playlist (#574). It saves all of
    // them or none. 0 means they stay until something replaces them. The save fails when the length is
    // outside the limits in medialimits.h, the library is busy, or an asset was deleted or is a video.
    // The report then gives the reason.
    Q_INVOKABLE bool setStillMs(const QStringList &ids, qint64 ms);
    // Returns what to tell the operator when the asset's file is in iCloud and not on this Mac, or "" when it is
    // on this Mac (#631). It looks the asset up in snapshot().inCloud and never accesses the disk.
    Q_INVOKABLE QString inCloudText(const QString &id) const;

    // Closes the message (#619).
    Q_INVOKABLE void clearReport() { setReport({}); }

    // Copies in media/.partial/ of a missing file's content (#421) and of its thumbnail. The
    // thumbnail copy is empty unless the thumbnail is missing too.
    struct RestoreCopy {
        visualis::MediaAsset asset;
        QString partial;
        QString thumbnailPartial;
    };
    // Restores the files of assets whose files went missing, the same way a reimport does
    // (#113). Each copy is either used or removed. Returns one entry per asset, in the order
    // given. An entry is the reason the file couldn't be restored, or empty if it was restored.
    QStringList restoreFiles(const QList<RestoreCopy> &copies);

    // Adds a check that runs before every delete. It gives the reason an asset can't be deleted now, or an
    // empty string if it can. The background player reports when it's showing or loading the asset
    // (#126 review), and the live state reports when a prop that's up shows it (#376).
    void addInUse(std::function<QString(const QUuid &)> why) { m_inUse << std::move(why); }

    // How long a finished file waits for another program to let go of the library before
    // it's reported failed (#88's pattern). For tests.
    void setLockWaitLimit(int ms);
    // How long after Stop (or a library switch) a worker that hasn't stopped is left behind,
    // so another import can start (#115). For tests.
    void setAbandonAfter(int ms);
    // For tests: runs on the worker after each file is read, before it's handed over. It
    // stands in for a read that won't return.
    void setWorkerPause(std::function<void()> pause);

    // Every asset, whatever the search, and the media folder, as a value for the resolver
    // (mediaresolve.h). It changes with snapshotChanged, and its inCloud also changes with inCloudChanged.
    visualis::MediaSnapshot snapshot() const { return m_snapshot; }

    // Sets snapshot().inCloud, which lists the files that are in iCloud. MediaDownload calls this. It leaves out
    // files that no asset uses.
    void setInCloud(const QHash<QString, visualis::MediaStatus> &files);
    // The media check found this asset's file in iCloud. The first download run may not have looked yet.
    void noteInCloud(const QUuid &asset);

    // Every asset, whatever the search, in the order `assets` lists them; and one asset as
    // `assets` shows it. For global search (#160).
    QList<visualis::MediaAsset> allAssets() const { return m_assets; }
    QVariantMap assetMap(const visualis::MediaAsset &asset) const;

    QString search() const { return m_search; }
    void setSearch(const QString &search);
    QVariantList assets() const;
    QString report() const { return m_report; }
    QString reportSummary() const;
    bool importing() const { return m_import != nullptr; }
    int revision() const { return m_revision; }
    int inCloudRevision() const { return m_inCloudRevision; }
    QString importProgress() const;

signals:
    void assetsChanged();
    // The library's assets changed (an import, a delete, another library), not just the search.
    void snapshotChanged();
    // Only snapshot().inCloud changed (#631).
    void inCloudChanged();
    void reportChanged();
    void importingChanged();
    void importProgressChanged();
    void importFinished();
    // Emitted when an asset's end action is saved. The background player applies it at once.
    void atEndChanged(const QUuid &asset, visualis::MediaAsset::AtEnd atEnd);
    // Emitted when an asset's scaling is saved. The background player applies it at once.
    void scalingChanged(const QUuid &asset, visualis::MediaAsset::Scaling scaling);

private:
    struct ImportState;
    struct ImportRun;
    void libraryChanged();
    void saveFinishedFiles();
    // Publishes and saves one file; false if the library is busy and it should be retried.
    bool saveOne(MediaImportFile &file);
    void finishImport();
    // After a stop: leaves the worker behind if it hasn't finished in m_abandonAfterMs.
    void abandonIfStuck();
    void abandonWorker();
    void setReport(const QString &report);
    // Reads the assets again from the library, and emits assetsChanged.
    void reloadAssets();
    // Ends a change to one asset's row. If the change was saved, rereads the assets. If not, reports
    // `failure`, with the file's name as its %1, and the reason. Returns whether it was saved.
    bool finishChange(const QUuid &id, const visualis::MediaStore::Result &result, const QString &failure);

    QPointer<SongLibrary> m_songs;
    std::unique_ptr<visualis::MediaStore> m_store;
    QList<visualis::MediaAsset> m_assets;
    visualis::MediaSnapshot m_snapshot;
    int m_revision = 0;
    int m_inCloudRevision = 0;
    QString m_search;
    QString m_report;
    std::unique_ptr<ImportRun> m_import;
    QTimer m_importPoll;   // saves what the worker has finished and updates the progress
    int m_lockWaitLimitMs = 10'000;
    int m_abandonAfterMs = 2'000;   // a working copy sees Stop within one 1 MB read
    quint64 m_importGeneration = 0;   // tells a late abandon timer its import has ended
    std::function<void()> m_workerPause;
    QList<std::function<QString(const QUuid &)>> m_inUse;
};
