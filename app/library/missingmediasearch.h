#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

class MediaLibrary;
class QJSEngine;
class QQmlEngine;

// Restores library files that went missing by looking in folders the operator chose (#421),
// like ProPresenter's missing media search paths. The search matches a file by name and uses
// it only when its SHA-256 equals the hash of the imported file. Restoring therefore never
// changes what a service shows, so the search can run automatically after the preflight,
// even during a service.
//
// A dedicated low-priority worker thread walks the folders and copies matching files into
// media/.partial/. MediaLibrary publishes the copies on the GUI thread. Only one search runs
// at a time.
class MissingMediaSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The search folders as absolute paths, in the order they were added. They're stored in
    // QSettings because they belong to this Mac, not to the library.
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    // Whether searchLibrary would start. It starts when there are folders, a library is open,
    // and no search is running.
    Q_PROPERTY(bool canSearch READ canSearch NOTIFY canSearchChanged)
    // The last search's result as a one-line summary, plus one detail line per file.
    Q_PROPERTY(QString report READ report NOTIFY finished)
    Q_PROPERTY(QString details READ details NOTIFY finished)

public:
    explicit MissingMediaSearch(MediaLibrary *media, QObject *parent = nullptr);
    ~MissingMediaSearch() override;
    static MissingMediaSearch *create(QQmlEngine *qml, QJSEngine *);

    // Adds a folder. Returns false when the path isn't a folder or is already in the list.
    Q_INVOKABLE bool addFolder(const QUrl &folder);
    // Removes a folder. Returns false when it isn't in the list.
    Q_INVOKABLE bool removeFolder(const QString &folder);
    // Searches for every missing library file. Returns false and starts nothing unless
    // canSearch is true.
    Q_INVOKABLE bool searchLibrary();
    // Searches for the files of `assets` that the preflight found missing. Skips an asset that
    // a search failed to find since the folders last changed, so a repeated preflight doesn't
    // search again. If called during a search, searches for these assets after it ends.
    void searchFor(const QList<QUuid> &assets);
    // Lets searchFor try again the files a search found but couldn't copy, or missed while a
    // folder was unreachable, before the library changes: the operator asked to check again.
    void retryFailed();

    QStringList folders() const { return m_folders; }
    bool searching() const { return m_run != nullptr; }
    bool canSearch() const;
    QString report() const { return m_report; }
    QString details() const { return m_details; }

signals:
    void foldersChanged();
    void searchingChanged();
    void canSearchChanged();
    void finished();

private:
    struct Run;
    struct Found;
    // Starts a search for `assets`, or for the whole library when `assets` is nullopt.
    bool start(const std::optional<QList<QUuid>> &assets);
    void startQueued();
    void finish();
    void setFolders(const QStringList &folders);
    static void removeCopies(const QList<Found> &found);

    MediaLibrary *m_media;
    QStringList m_folders;
    std::unique_ptr<Run> m_run;
    QList<QUuid> m_queued;   // searchFor's, for after the search in hand
    QSet<QUuid> m_unfound;   // searched and not found since the folders last changed
    // Found but not copied, or missed while a folder was unreachable: the library's revision
    // then. searchFor tries them again only once it has changed, so the check a restore
    // starts doesn't repeat the copy (it may fill a full disk again) or replace the report.
    QHash<QUuid, int> m_triedAt;
    QString m_report;
    QString m_details;
};
