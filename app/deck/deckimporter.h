#pragma once

#include "deck/converterfinder.h"
#include "deck/deckimport.h"
#include "library/servicelist.h"

#include <QDeadlineTimer>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <optional>
#include <variant>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Turns a deck into a presentation item (#345). The deck can be dropped on a service or
// chosen from the service's + menu. The importer finds LibreOffice and converts the deck off
// the GUI thread with DeckImport. It then passes the slides to ServiceList::addPresentation,
// which publishes them and saves the item in one step. The importer handles a PDF the same way,
// with no converter. DeckImport draws its pages (#344). A folder of PNG or JPEG slide images
// needs no converter either. It becomes one item named for the folder (#515). When the
// library is busy, the importer retries for a limited time and doesn't block. It imports one
// deck at a time. While a deck converts, `progress` describes the current stage, and the
// operator can cancel the import (#348). The service's report line shows whether the deck was
// added. The line's details hold the deck report from deckreport.h, which gives advice for a
// failure or lists the warnings for an added deck.
class DeckImporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The conversion's status, progress, error and missing fonts, which the progress and error
    // UI shows (#348).
    Q_PROPERTY(DeckImport *deck READ deck CONSTANT)
    // Covers the time from importDeck until the item is added or the importer gives up the deck.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // The current stage of the deck import, as text for the operator (#348). Empty when the
    // importer isn't busy.
    Q_PROPERTY(QString progress READ progress NOTIFY progressChanged)
    // The kinds of deck the importer converts, and PDF, for a file dialog. The user chooses a
    // folder of slide images in a folder dialog.
    Q_PROPERTY(QStringList nameFilters READ nameFilters CONSTANT)

public:
    DeckImporter(ServiceList *services, SongLibrary *songs, QObject *parent = nullptr);
    ~DeckImporter() override;
    static DeckImporter *create(QQmlEngine *qml, QJSEngine *);

    // Whether `file` is a local deck, PDF or folder of slide images (deckKindOf). Drop targets
    // use it. The import checks a folder's images.
    Q_INVOKABLE bool canImport(const QUrl &file) const;
    // Converts `file` and adds it to service `serviceId` at position `at`, with the name of the
    // file or folder.
    // An `at` of -1 means after the item selected now. The place is kept by the item it
    // follows, so changes to the list while the deck converts don't move it. Refuses the file
    // while another deck is in progress, or when canImport rejects it.
    Q_INVOKABLE bool importDeck(const QString &serviceId, const QUrl &file, int at = -1);
    // The same, but LibreOffice goes through a PDF, and the item's name ends in "(PDF)". It's here
    // so the operator can compare the two routes (#618). A re-import takes the usual route.
    Q_INVOKABLE bool importDeckThroughPdf(const QString &serviceId, const QUrl &file);
    // Converts presentation item `itemId`'s deck again from its file and replaces the item's
    // slides (#347). The item keeps its place and its settings. The service's report line
    // says whether the re-import succeeded. Refuses while another deck is converting, or when the
    // item's deck file isn't known.
    Q_INVOKABLE bool reimportDeck(const QString &serviceId, const QString &itemId);
    // Cancels the deck import at any stage (#348). The importer adds or replaces nothing and
    // removes the deck's partial copies. The service's report line shows that the import was
    // cancelled.
    Q_INVOKABLE void cancel();

    DeckImport *deck() { return &m_deck; }
    bool busy() const { return m_job.has_value(); }
    QString progress() const;
    QStringList nameFilters() const;

    // For tests, these set the converters to use instead of searching, the slides' size, and
    // how often and how long to retry a busy library.
    void setConverters(std::optional<visualis::Converters> converters) { m_converters = std::move(converters); }
    void setOutputSize(QSize size) { m_outputSize = size; }
    void setRetry(int intervalMs, int limitMs);

signals:
    void busyChanged();
    void progressChanged();

private:
    // Why a job stops before it's saved. Abandoned means the library changed. The importer adds
    // and reports nothing, because the job's service is in the other library. Cancelled means the
    // operator cancelled the job. The importer adds nothing, and the report line shows the
    // cancellation. When both apply, Abandoned takes precedence.
    enum class Stop { None, Abandoned, Cancelled };

    struct Job {
        enum class Stage { FindingConverter, Converting, Saving };
        QString serviceId;
        // Where a new item goes. For a re-import (#347), the presentation whose slides it replaces.
        std::variant<ServiceList::Placement, QUuid> target;
        QString deck;
        visualis::DeckKind kind = visualis::DeckKind::None;
        QString title;
        QString mediaFolder;
        visualis::DeckRoute route = visualis::DeckRoute::Direct;
        Stage stage = Stage::FindingConverter;
        Stop stopped = Stop::None;
        std::optional<QDeadlineTimer> saveDeadline;   // set at the first busy attempt
    };

    bool addDeck(const QString &serviceId, const QUrl &file, int at, visualis::DeckRoute route);
    // Finds a converter for the job, then converts. A PDF needs no converter, and tests can set their own.
    void start();
    void convert(const visualis::Converters &converters);
    void deckStatusChanged();
    void save();
    void libraryChanged();
    ServiceList::PresentationSave saveKind() const;
    // Reports to the operator that the deck wasn't added, with the reason and advice for
    // `failure`, then drops the job.
    void giveUp(visualis::DeckFailure failure, const QString &why);
    // Stops the job at its current stage. A job waiting for a busy library ends immediately. A
    // job in the converter search or the conversion ends once that step has stopped.
    void stop(Stop why);
    // Ends a stopped job according to its Stop value. Returns whether the job was stopped.
    bool endIfStopped();
    // Removes the slides' remaining partial copies and ends the job.
    void drop();

    QPointer<ServiceList> m_services;
    QPointer<SongLibrary> m_songs;
    DeckImport m_deck;
    std::optional<Job> m_job;
    std::optional<visualis::Converters> m_converters;
    QSize m_outputSize{1920, 1080};
    QTimer m_retry;
    int m_retryLimitMs = 10'000;
    std::atomic_bool m_cancel = false;
    // Declared last, so it's destroyed first. Its destructor waits for the converter search,
    // which still uses this object.
    QThreadPool m_pool;
};
