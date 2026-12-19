#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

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
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // What the last export did, for the operator; empty before the first.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY reportChanged)
    // The last export's folder, absolute; empty unless it succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)

public:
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

    bool running() const { return m_run != nullptr; }
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }
    QString folder() const { return m_folder; }

signals:
    void runningChanged();
    void reportChanged();

private:
    struct Run;
    void finish();

    SongLibrary *m_songs;
    std::unique_ptr<Run> m_run;
    QString m_report;
    bool m_failed = false;
    QString m_folder;
};
