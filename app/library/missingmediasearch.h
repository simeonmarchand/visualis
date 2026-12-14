#pragma once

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

// Puts back library files that went missing, from folders the operator chose (#421), as
// ProPresenter's missing media search paths do. A file is found by its name and used only
// when its content is what was imported (the same SHA-256), so restoring never changes what a
// service shows: it can run on its own after the preflight, even during a service.
//
// The folders are walked and the files copied on a low-priority worker thread of its own, into
// media/.partial/; MediaLibrary publishes the copies on the GUI thread. One search at a time.
class MissingMediaSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The search folders, absolute, in the order they were added. Kept in QSettings: they're
    // this Mac's folders, not the library's.
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    // Whether searchLibrary would start: there are folders, a library is open, and no search runs.
    Q_PROPERTY(bool canSearch READ canSearch NOTIFY canSearchChanged)
    // The last search's result, one line, and a line per file for the details.
    Q_PROPERTY(QString report READ report NOTIFY finished)
    Q_PROPERTY(QString details READ details NOTIFY finished)

public:
    explicit MissingMediaSearch(MediaLibrary *media, QObject *parent = nullptr);
    ~MissingMediaSearch() override;
    static MissingMediaSearch *create(QQmlEngine *qml, QJSEngine *);

    // Adds a folder: false when it isn't one, or is already in the list.
    Q_INVOKABLE bool addFolder(const QUrl &folder);
    // Removes a folder: false when it isn't in the list.
    Q_INVOKABLE bool removeFolder(const QString &folder);
    // Searches for every library file that's missing: false, with nothing started, unless
    // canSearch.
    Q_INVOKABLE bool searchLibrary();
    // Searches for those of `assets` whose file is missing, as the preflight found them. An
    // asset a search didn't find since the folders last changed is left out, so a preflight
    // that runs again doesn't search again. Asked during a search, they're searched next.
    void searchFor(const QList<QUuid> &assets);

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
    // Starts a search for `assets`, or for the whole library when there are none.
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
    QString m_report;
    QString m_details;
};
