#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <functional>
#include <memory>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class LibraryImportWriter;
struct LibraryImportResult;
}

// Imports a folder that Export Library wrote into the open library, from File > Import Library…
// (#540, plan 5.9). core's libraryimport.h describes what an import adds. It adds items and never
// replaces any, unlike a restore, which replaces the whole library. A worker thread reads the export
// and copies its media, then the items are written on the GUI thread a few at a time, so the
// operator can keep working.
class LibraryImporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // A summary of the last import for the operator. Empty before the first import.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    // Idle before the first import, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)
    // How long quitting waits for the worker to stop.
    static constexpr int kQuitWaitMs = 3000;
    // How long one turn of the event loop may spend writing items.
    static constexpr int kWriteBudgetMs = 20;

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
    QString report() const { return m_report; }

    // Tests set this. It runs on the worker thread before the export is read.
    void setBeforeRead(std::function<void(const std::atomic_bool &stop)> before) { m_beforeRead = std::move(before); }

signals:
    void statusChanged();
    void reportChanged();

private:
    struct Run;
    void startWriting();
    void writeSome();
    void finish(const visualis::LibraryImportResult &result);

    SongLibrary *m_songs;
    std::unique_ptr<Run> m_run;
    QTimer m_writeTimer;
    Status m_status = Status::Idle;
    QString m_report;
    std::function<void(const std::atomic_bool &stop)> m_beforeRead;
};
