#pragma once

#include "library/libraryworker.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class LibraryImportWriter;
struct LibraryExportContents;
struct LibraryImportResult;
}

// Imports a folder that Export Library wrote into the open library, from File > Import Library…
// (#540, plan 5.9). core's libraryimport.h describes what an import adds. It adds items and never
// replaces any, unlike a restore, which replaces the whole library. A LibraryWorker reads the
// export and copies its media. Then the GUI thread writes the items a few at a time, so the
// operator can keep working.
class LibraryImporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // Whether the import has read the export and is adding its items to the library.
    Q_PROPERTY(bool writing READ writing NOTIFY writingChanged)
    // A summary of the last import for the operator. Empty before the first import.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // Whether the last import left something out, or imported something with a warning, so a
    // banner points to its report.
    Q_PROPERTY(bool hasProblems READ hasProblems NOTIFY reportChanged)
    Q_PROPERTY(bool hasWarnings READ hasWarnings NOTIFY reportChanged)
    // Whether the operator has to see the last import's report, because the import failed, left something out, or
    // ended when another library was opened. An import that the operator cancelled doesn't need a look.
    Q_PROPERTY(bool needsLook READ needsLook NOTIFY reportChanged)

public:
    // Idle before the first import, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)
    explicit LibraryImporter(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryImporter() override;
    static LibraryImporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts importing the export in `folder`. Returns false and starts nothing while an import
    // runs or no library is open.
    Q_INVOKABLE bool importFrom(const QUrl &folder);
    // Stops the import before its next file or item. What it already added stays.
    Q_INVOKABLE void cancel();

    Status status() const { return m_status; }
    bool running() const { return m_status == Status::Running; }
    bool writing() const { return m_writer != nullptr; }
    QString report() const { return m_report; }
    bool hasProblems() const { return m_hasProblems; }
    bool hasWarnings() const { return m_hasWarnings; }
    bool needsLook() const;

    // Tests set this. It runs on the worker thread before the export is read.
    void setBeforeRead(LibraryWorker::Job before) { m_beforeRead = std::move(before); }

signals:
    void statusChanged();
    void reportChanged();
    void writingChanged();

private:
    void startWriting();
    void writeSome();
    // Ends the import with the writer's result, or the reader's when it never got to writing.
    // `wrote` says whether the lists should read the library again.
    void finish(const visualis::LibraryImportResult &result, bool wrote);

    SongLibrary *m_songs;
    std::unique_ptr<LibraryWorker> m_worker;   // while reading
    std::shared_ptr<visualis::LibraryExportContents> m_read;   // written by the worker
    std::unique_ptr<visualis::LibraryImportWriter> m_writer;   // then while writing
    QTimer m_writeTimer;
    Status m_status = Status::Idle;
    QString m_report;
    bool m_hasProblems = false;
    bool m_hasWarnings = false;
    bool m_libraryChanged = false;   // opening another library, or a restore, ended the import
    LibraryWorker::Job m_beforeRead;
};
