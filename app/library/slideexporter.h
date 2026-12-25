#pragma once

#include "library/exportjob.h"
#include "library/libraryworker.h"
#include "library/slidedrawer.h"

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
class SlideExporter : public ExportJob
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Draws the slides. SlideExportCanvas uses it.
    Q_PROPERTY(SlideDrawer *drawer READ drawer CONSTANT)

public:
    SlideExporter(SongLibrary *songs, ServiceList *services, MediaLibrary *media, OutputController *outputs,
                  QObject *parent = nullptr);
    ~SlideExporter() override;
    static SlideExporter *create(QQmlEngine *qml, QJSEngine *);

    // Exports the item's slides. An item with no slides to export fails, and `report` says why. While an export
    // runs, `report` is "12 of 48", with a note while it waits for the window.
    bool exportItem(visualis::ExportItem::Kind kind, const QString &id, const QString &title,
                    const QUrl &folder) override;
    void cancel() override;

    SlideDrawer *drawer() { return &m_drawer; }

    // For tests.
    void setLimits(std::chrono::milliseconds slide, std::chrono::milliseconds hidden) { m_drawer.setLimits(slide, hidden); }
    void setBeforeExport(LibraryWorker::Job before) { m_beforeExport = std::move(before); }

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
    void stop(const QString &why = {});
    void showProgress();
    void finish();
    void end(Status status, const QString &title, const QString &report, bool hasProblems,
             const QString &folder = {});

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    QPointer<MediaLibrary> m_media;
    QPointer<OutputController> m_outputs;
    SlideDrawer m_drawer;
    std::unique_ptr<Request> m_request;   // the slide being drawn
    std::unique_ptr<LibraryWorker> m_worker;
    std::shared_ptr<Result> m_result;   // written by the worker
    QStringList m_unsaved;     // songs and templates whose newest edits aren't in the pictures
    QString m_stopped;         // why the export stopped, if the operator didn't cancel it
    QString m_database;        // the library that the export reads
    LibraryWorker::Job m_beforeExport;
};
