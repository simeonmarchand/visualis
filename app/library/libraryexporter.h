#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Exports the open library to a folder the operator picks, from File > Export Library… (#352,
// plan 5.9). core's libraryexport.h describes what an export contains. The work runs on a worker
// thread whose disk reads yield to the outputs' video, as a backup's do, so the operator keeps
// working meanwhile.
class LibraryExporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // What the last export did, for the operator; empty before the first.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The last export's folder, absolute; empty unless it succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)

public:
    // Idle before the first export; then how the last one went.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)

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

    // For tests: runs on the worker thread before the export starts.
    void setBeforeExport(std::function<void()> before) { m_beforeExport = std::move(before); }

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
    std::function<void()> m_beforeExport;
};
