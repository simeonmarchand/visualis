#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <functional>
#include <memory>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Exports the open library to a folder the operator picks, from File > Export Library… (#352,
// plan 5.9). core's libraryexport.h describes what an export contains. The work runs on a worker
// thread whose disk reads have lower priority than the outputs' video reads, as a backup's do. The
// operator can keep working while it runs.
class LibraryExporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // A summary of the last export for the operator. Empty before the first export.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The absolute path of the last export's folder. Empty unless that export succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)

public:
    // Idle before the first export, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)

    // How long quitting waits for a stopped export to remove its folder.
    static constexpr int kQuitWaitMs = 3000;

    explicit LibraryExporter(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryExporter() override;
    static LibraryExporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts exporting into a new folder inside `folder`. Returns false and starts nothing while
    // an export runs or no library is open.
    Q_INVOKABLE bool exportTo(const QUrl &folder);
    // Stops the running export, which then removes what it wrote.
    Q_INVOKABLE void cancel();
    // Opens the last export's folder in Finder.
    Q_INVOKABLE void showFolder() const;

    Status status() const { return m_status; }
    bool running() const { return m_status == Status::Running; }
    QString report() const { return m_report; }
    QString folder() const { return m_folder; }

    // Tests set this. It runs on the worker thread before the export starts.
    void setBeforeExport(std::function<void(const std::atomic_bool &stop)> before) { m_beforeExport = std::move(before); }

signals:
    void statusChanged();
    void reportChanged();

private:
    struct Run;
    void finish();

    SongLibrary *m_songs;
    std::unique_ptr<Run> m_run;
    Status m_status = Status::Idle;
    QString m_report;
    QString m_folder;
    std::function<void(const std::atomic_bool &stop)> m_beforeExport;
};
