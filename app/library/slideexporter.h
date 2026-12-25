#pragma once

#include "library/itemexport.h"
#include "library/libraryworker.h"
#include "library/slidedrawer.h"

#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

class MediaLibrary;
class OutputController;
class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

namespace visualis {
struct MediaSnapshot;
struct SlidePictures;
}

// Exports the slides of a service, a song or a presentation as PNG pictures (#606). The operator starts it with
// "Export Slides as Images…" on the item. core's slidepictures.h lists the slides, their order and their names.
//
// A LibraryWorker does the slow parts: it decodes the backgrounds, writes the files and publishes the folder.
// For each slide it asks this class for the picture and waits. SlideDrawer draws the slide in the operator
// window, where nobody sees it. An export therefore doesn't use the output windows, LiveState or
// BackgroundPlayer. The GUI thread handles its events between slides.
class SlideExporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // Text for the dialog, such as "Exporting the song's slides" or "Slides exported".
    Q_PROPERTY(QString title READ title NOTIFY reportChanged)
    // "12 of 48" while an export runs, with a note while it waits for the window. Afterward, how it ended.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The absolute path of the last export's folder. Empty unless that export succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)
    // Whether the last export's report names something missing from the pictures, or why there are no pictures.
    Q_PROPERTY(bool hasProblems READ hasProblems NOTIFY reportChanged)
    // Draws the slides. SlideExportCanvas uses it.
    Q_PROPERTY(SlideDrawer *drawer READ drawer CONSTANT)

public:
    // Idle before the first export, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)

    SlideExporter(SongLibrary *songs, ServiceList *services, MediaLibrary *media, OutputController *outputs,
                  QObject *parent = nullptr);
    ~SlideExporter() override;
    static SlideExporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts exporting the item's slides into a new folder inside `folder`. Returns false and starts nothing
    // while an export runs or no library is open. An item with no slides to export fails, and `report` says why.
    Q_INVOKABLE bool exportItem(visualis::ExportItem::Kind kind, const QString &id, const QString &title,
                                const QUrl &folder);
    // Stops the running export, which then deletes the files it wrote.
    Q_INVOKABLE void cancel();
    // Opens the last export's folder in Finder.
    Q_INVOKABLE void showFolder() const;

    Status status() const { return m_status; }
    bool running() const { return m_status == Status::Running; }
    QString title() const { return m_title; }
    QString report() const { return m_report; }
    QString folder() const { return m_folder; }
    bool hasProblems() const { return m_hasProblems; }
    SlideDrawer *drawer() { return &m_drawer; }

    // For tests.
    void setLimits(std::chrono::milliseconds slide, std::chrono::milliseconds hidden) { m_drawer.setLimits(slide, hidden); }
    void setBeforeExport(LibraryWorker::Job before) { m_beforeExport = std::move(before); }

signals:
    void statusChanged();
    void reportChanged();

private:
    struct Request;   // one slide to draw, from the worker
    struct Result;    // how the export ended, from the worker

    visualis::SlidePictures picturesOf(visualis::ExportItem::Kind kind, const QUuid &id, const QString &title) const;
    // The worker's job. `draw` sends a slide to the GUI thread, which puts its answer in the request.
    static void writePictures(const visualis::SlidePictures &pictures, const visualis::MediaSnapshot &media, QSize size,
                              const QString &parent, const std::function<void(const Request &)> &draw, Result &result,
                              const std::atomic_bool &stop);
    void draw(const Request &request);
    void answer(const QImage &picture, const QString &problem);
    void stop(const QString &why);
    void showProgress();
    void finish();
    void end(Status status, const QString &title, const QString &report, bool hasProblems);

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    QPointer<MediaLibrary> m_media;
    QPointer<OutputController> m_outputs;
    SlideDrawer m_drawer;
    std::unique_ptr<Request> m_request;   // the slide being drawn
    std::unique_ptr<LibraryWorker> m_worker;
    std::shared_ptr<Result> m_result;   // written by the worker
    Status m_status = Status::Idle;
    QStringList m_unsaved;     // songs and templates whose newest edits aren't in the pictures
    QString m_stopped;         // why the export was stopped
    QString m_database;        // the library that the export reads
    QString m_title;
    QString m_report;
    QString m_folder;
    bool m_hasProblems = false;
    LibraryWorker::Job m_beforeExport;
};
