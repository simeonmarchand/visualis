#pragma once

#include "library/itemexport.h"
#include "library/libraryworker.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
struct LibraryExportResult;
}

// Lets QML name the kinds, as in `ExportItem.Song`.
namespace ExportItemForeign {
Q_NAMESPACE
QML_FOREIGN_NAMESPACE(visualis::ExportItem)
QML_NAMED_ELEMENT(ExportItem)
}

// Exports the open library to a folder the operator picks, from File > Export Library… (#352,
// plan 5.9), or one of its items from the item's Export… (#430). core's libraryexport.h describes what
// an export contains. The export runs on a LibraryWorker, so the operator can keep working meanwhile.
class LibraryExporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // Text for the dialog, such as "Exporting the song" or "Song exported".
    Q_PROPERTY(QString title READ title NOTIFY reportChanged)
    // What the running export is doing, or a summary of the last one. Empty before the first export.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The absolute path of the last export's folder. Empty unless that export succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)

public:
    // Idle before the first export, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)

    explicit LibraryExporter(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryExporter() override;
    static LibraryExporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts exporting into a new folder inside `folder`. Returns false and starts nothing while
    // an export runs or no library is open.
    Q_INVOKABLE bool exportTo(const QUrl &folder);
    // Does the same for the item `id` and what it uses. If the item has been deleted meanwhile, the
    // report calls it `title`.
    Q_INVOKABLE bool exportItem(visualis::ExportItem::Kind kind, const QString &id, const QString &title,
                                const QUrl &folder);
    // Stops the running export, which then removes what it wrote.
    Q_INVOKABLE void cancel();
    // Opens the last export's folder in Finder.
    Q_INVOKABLE void showFolder() const;

    Status status() const { return m_status; }
    bool running() const { return m_status == Status::Running; }
    QString title() const { return m_title; }
    QString report() const { return m_report; }
    QString folder() const { return m_folder; }

    // Tests set this. It runs on the worker thread before the export starts.
    void setBeforeExport(LibraryWorker::Job before) { m_beforeExport = std::move(before); }

signals:
    void statusChanged();
    void reportChanged();

private:
    bool start(const QUrl &folder, const std::optional<visualis::ExportItem> &only);
    void finish();

    SongLibrary *m_songs;
    std::unique_ptr<LibraryWorker> m_worker;
    std::shared_ptr<visualis::LibraryExportResult> m_result;   // written by the worker
    Status m_status = Status::Idle;
    std::optional<visualis::ExportItem::Kind> m_kind;   // of the running or last export; empty for the library
    QHash<QUuid, QString> m_unsaved;   // SongLibrary::unsavedEdits, when the export started
    QString m_title;
    QString m_report;
    QString m_folder;
    LibraryWorker::Job m_beforeExport;
};
