#pragma once

#include "library/exportjob.h"
#include "library/libraryworker.h"

#include <QHash>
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

// Exports the open library to a folder the operator picks, from File > Export Library… (#352,
// plan 5.9), or one of its items from the item's Export… (#430). core's libraryexport.h describes what
// an export contains. The export runs on a LibraryWorker, so the operator can keep working meanwhile.
class LibraryExporter : public ExportJob
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit LibraryExporter(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryExporter() override;
    static LibraryExporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts exporting into a new folder inside `folder`. Returns false and starts nothing while
    // an export runs or no library is open.
    Q_INVOKABLE bool exportTo(const QUrl &folder);
    // Does the same for the item `id` and what it uses.
    bool exportItem(visualis::ExportItem::Kind kind, const QString &id, const QString &title,
                    const QUrl &folder) override;
    void cancel() override;

    // Tests set this. It runs on the worker thread before the export starts.
    void setBeforeExport(LibraryWorker::Job before) { m_beforeExport = std::move(before); }

private:
    bool start(const QUrl &folder, const std::optional<visualis::ExportItem> &only);
    void finish();

    SongLibrary *m_songs;
    std::unique_ptr<LibraryWorker> m_worker;
    std::shared_ptr<visualis::LibraryExportResult> m_result;   // written by the worker
    std::optional<visualis::ExportItem::Kind> m_kind;   // of the running or last export; empty for the library
    QHash<QUuid, QString> m_unsaved;   // SongLibrary::unsavedEdits, when the export started
    LibraryWorker::Job m_beforeExport;
};
