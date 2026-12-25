#pragma once

#include "library/itemexport.h"
#include "library/libraryworker.h"
#include "live/liveitem.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <memory>
#include <optional>

class MediaLibrary;
class OutputController;
class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;
class SlideBackgroundProvider;

namespace visualis {
struct MediaSnapshot;
struct SlidePictures;
}

// Exports a service's, a song's or a presentation's slides as PNG pictures (#606), from the item's Export
// Slides as Images…. core's slidepictures.h lists which slides, in which order and under which names.
//
// A LibraryWorker does the slow parts: it decodes the backgrounds, writes the files and publishes the folder.
// For each slide it asks this class for the picture and waits. This class gives the slide to
// SlideExportCanvas, which draws it unseen in the operator window, and grabs it. So the output windows,
// LiveState and BackgroundPlayer take no part in an export, and the GUI thread runs its events between slides.
class SlideExporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    // Text for the dialog, such as "Exporting the song's slides" or "Slides exported".
    Q_PROPERTY(QString title READ title NOTIFY reportChanged)
    // "12 of 48" while an export runs, with a note while it waits for the window, then how it ended.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // The absolute path of the last export's folder. Empty unless that export succeeded.
    Q_PROPERTY(QString folder READ folder NOTIFY reportChanged)

    // The slide to draw, for SlideExportCanvas. `background` is SlideImage.backgroundAsset.
    Q_PROPERTY(QSize pictureSize READ pictureSize NOTIFY slideChanged)
    Q_PROPERTY(visualis::Content content READ content NOTIFY slideChanged)
    Q_PROPERTY(QVariantMap background READ background NOTIFY slideChanged)
    Q_PROPERTY(QString backgroundColor READ backgroundColor NOTIFY slideChanged)
    // The SlideImage that draws it. SlideExportCanvas sets this.
    Q_PROPERTY(QQuickItem *canvas READ canvas WRITE setCanvas NOTIFY canvasChanged)

public:
    // Idle before the first export, then the outcome of the last one.
    enum class Status { Idle, Running, Done, Failed, Cancelled };
    Q_ENUM(Status)

    // How long a slide may take to draw, and how long an export waits for an operator window that is
    // minimized or covered, because macOS draws nothing in one.
    static constexpr std::chrono::milliseconds kSlideLimit{10'000};
    static constexpr std::chrono::milliseconds kHiddenLimit{5 * 60'000};

    SlideExporter(SongLibrary *songs, ServiceList *services, MediaLibrary *media, OutputController *outputs,
                  QObject *parent = nullptr);
    ~SlideExporter() override;
    static SlideExporter *create(QQmlEngine *qml, QJSEngine *);

    // Starts exporting the item's slides into a new folder inside `folder`. Returns false and starts nothing
    // while an export runs or no library is open. An item with no slides to export fails, and `report` says why.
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
    QSize pictureSize() const { return m_size; }
    visualis::Content content() const { return m_content; }
    QVariantMap background() const { return m_background; }
    QString backgroundColor() const { return m_backgroundColor; }
    QQuickItem *canvas() const { return m_canvas; }
    void setCanvas(QQuickItem *canvas);

    // Tests set these.
    void setLimits(std::chrono::milliseconds slide, std::chrono::milliseconds hidden);
    void setBeforeExport(LibraryWorker::Job before) { m_beforeExport = std::move(before); }

signals:
    void statusChanged();
    void reportChanged();
    void slideChanged();
    void canvasChanged();

private:
    struct Request;   // one slide to draw, from the worker
    struct Result;    // how the export ended, from the worker

    visualis::SlidePictures picturesOf(visualis::ExportItem::Kind kind, const QUuid &id, const QString &title,
                                       visualis::MediaSnapshot &media) const;
    void draw(const Request &request);
    Q_SLOT void grabWhenReady();
    void checkLimits();
    // Ends the drawing of the current slide. A null `picture` means that it failed, and `problem` says why.
    void deliver(QImage picture, const QString &problem = {});
    void stop(const QString &why);
    void showProgress(bool waiting);
    void finish();
    void end(Status status, const QString &title, const QString &report);

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    QPointer<MediaLibrary> m_media;
    QPointer<OutputController> m_outputs;
    std::shared_ptr<SlideBackgroundProvider> m_backgrounds;   // the engine's image provider reads from it
    std::unique_ptr<LibraryWorker> m_worker;
    std::shared_ptr<Result> m_result;   // written by the worker
    Status m_status = Status::Idle;
    QStringList m_unsaved;     // songs and templates whose newest edits aren't in the pictures
    QString m_stopped;         // why the export was stopped
    QString m_database;        // the library that the export reads
    int m_exports = 0;         // how many have started
    QString m_title;
    QString m_report;
    QString m_folder;

    std::unique_ptr<Request> m_request;   // the slide being drawn
    quint64 m_drawing = 0;                // tells a late grab from the current slide's
    bool m_grabbing = false;
    QSize m_size;
    visualis::Content m_content;
    QVariantMap m_background;
    QString m_backgroundColor;
    QPointer<QQuickItem> m_canvas;
    QTimer m_check;                       // runs while a slide is being drawn
    QElapsedTimer m_drawingSince;         // restarts while the window isn't on screen
    QElapsedTimer m_hiddenSince;          // valid while it isn't
    bool m_waiting = false;               // the report says that the export waits for the window
    std::chrono::milliseconds m_slideLimit = kSlideLimit;
    std::chrono::milliseconds m_hiddenLimit = kHiddenLimit;
    LibraryWorker::Job m_beforeExport;
};
