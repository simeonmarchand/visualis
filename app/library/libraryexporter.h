#pragma once

#include "library/libraryworker.h"

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
struct ExportItem;
struct LibraryExportResult;
}

// Exports the open library to a folder the operator picks, from File > Export Library… (#352,
// plan 5.9), or one of its items from the item's Export… (#430). core's libraryexport.h describes what
// an export contains. The work runs on a LibraryWorker, so the operator can keep working while it runs.
class LibraryExporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // What the running or last export is of: "library", or the item's kind, such as "song".
    Q_PROPERTY(QString what READ what NOTIFY statusChanged)
    // A summary of the last export for the operator. Empty before the first export.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The absolute path of the last export's folder. Empty unless that export succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)

public:
    // Idle before the first export, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)
    enum class ItemKind { Service, Song, Presentation, Template };
    Q_ENUM(ItemKind)

    explicit LibraryExporter(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryExporter() override;
    static LibraryExporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts exporting into a new folder inside `folder`. Returns false and starts nothing while
    // an export runs or no library is open.
    Q_INVOKABLE bool exportTo(const QUrl &folder);
    // The same for the item `id` and what it uses. `title` names the item in the report if it has been
    // deleted meanwhile.
    Q_INVOKABLE bool exportItem(ItemKind kind, const QString &id, const QString &title, const QUrl &folder);
    // Stops the running export, which then removes what it wrote.
    Q_INVOKABLE void cancel();
    // Opens the last export's folder in Finder.
    Q_INVOKABLE void showFolder() const;

    Status status() const { return m_status; }
    bool running() const { return m_status == Status::Running; }
    QString what() const { return m_what; }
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
    QString m_what = QStringLiteral("library");
    bool m_oneItem = false;   // the running or last export is of one item, not the library
    QString m_report;
    QString m_folder;
    LibraryWorker::Job m_beforeExport;
};
