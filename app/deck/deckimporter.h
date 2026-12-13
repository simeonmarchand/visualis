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

namespace visualis {

// The deck report (#348), the full text behind the service's report line. For a deck that
// wasn't added or re-imported: what happened, why, and what to do about it, when the failure
// has advice.
QString deckFailureReport(const QString &title, ServiceList::PresentationSave save, DeckFailure failure,
                          const QString &why);
// For a deck that was: the fonts LibreOffice replaced, why they weren't checked, and why its notes
// are missing or cut. Empty when there's nothing to say.
QString deckWarningsReport(const QString &title, ServiceList::PresentationSave save, const FontReport &fonts,
                           const QString &notesProblem);

} // namespace visualis

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Turns a deck into a presentation item (#345). The deck can be dropped on a service or
// chosen from the service's + menu. The importer finds LibreOffice and converts the deck off
// the GUI thread with DeckImport. It then passes the slides to ServiceList::addPresentation,
// which publishes them and saves the item in one step. The importer handles a PDF the same way,
// with no converter. DeckImport draws its pages (#344). When the library is busy, the importer
// retries for a limited time and doesn't block. It imports one deck at a time. While a deck
// converts, `progress` says what it's doing and the operator can cancel it (#348). When a deck
// isn't added, or is added with warnings, the service's report line says so and `report` holds
// the full text.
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
    // The full report behind the service's report line for the last deck, when it wasn't added
    // or was added with warnings (#348). Cleared when the next deck starts, and when the report
    // line changes to something else.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    // What the deck in progress is doing now, for the operator (#348). Empty when not busy.
    Q_PROPERTY(QString progress READ progress NOTIFY progressChanged)
    // The kinds of deck the importer converts, and PDFs, for a file dialog.
    Q_PROPERTY(QStringList nameFilters READ nameFilters CONSTANT)

public:
    DeckImporter(ServiceList *services, SongLibrary *songs, QObject *parent = nullptr);
    ~DeckImporter() override;
    static DeckImporter *create(QQmlEngine *qml, QJSEngine *);

    // Whether `file` is a local deck or PDF the importer takes, for drop targets.
    Q_INVOKABLE bool canImport(const QUrl &file) const;
    // Converts `file` and adds it to service `serviceId` at position `at`, named for the file.
    // An `at` of -1 means after the item selected now. The place is kept by the item it
    // follows, so changes to the list while the deck converts don't move it. Refuses the file
    // while another deck is in progress, or when the file isn't a deck or a PDF.
    Q_INVOKABLE bool importDeck(const QString &serviceId, const QUrl &file, int at = -1);
    // Converts presentation item `itemId`'s deck again from its file and replaces the item's
    // slides (#347). The item keeps its place and its settings. The service's report line
    // says whether the re-import succeeded. Refuses while another deck is converting, or when the
    // item's deck file isn't known.
    Q_INVOKABLE bool reimportDeck(const QString &serviceId, const QString &itemId);
    // Stops the deck in progress (#348), at any stage. Nothing is added or replaced, its partial
    // copies are removed, and the service's report line says it was cancelled.
    Q_INVOKABLE void cancel();

    DeckImport *deck() { return &m_deck; }
    bool busy() const { return m_job.has_value(); }
    QString progress() const;
    QString report() const { return m_report; }
    QStringList nameFilters() const;

    // For tests, these set the converters to use instead of searching, the slides' size, and
    // how often and how long to retry a busy library.
    void setConverters(std::optional<visualis::Converters> converters) { m_converters = std::move(converters); }
    void setOutputSize(QSize size) { m_outputSize = size; }
    void setRetry(int intervalMs, int limitMs);

signals:
    void busyChanged();
    void progressChanged();
    void reportChanged();

private:
    struct Job {
        enum class Stage { FindingConverter, Converting, Saving };
        QString serviceId;
        // Where a new item goes. For a re-import (#347), the presentation whose slides it replaces.
        std::variant<ServiceList::Placement, QUuid> target;
        QString deck;
        QString title;
        QString mediaFolder;
        Stage stage = Stage::FindingConverter;
        bool abandoned = false;   // the library changed: nothing is added or reported
        bool cancelled = false;   // by the operator: nothing is added, and the report line says so
        std::optional<QDeadlineTimer> saveDeadline;   // set at the first busy attempt
    };

    // Finds a converter for the job, then converts. A PDF needs no converter, and tests can set their own.
    void start();
    void convert(const visualis::Converters &converters);
    void deckStatusChanged();
    void save();
    void libraryChanged();
    ServiceList::PresentationSave saveKind() const;
    // Tells the operator the deck wasn't added and why, keeps `report` as the full report, then
    // drops the deck.
    void giveUp(const QString &why, const QString &report);
    // Sets the full report for the service's report line as it is now.
    void setReport(const QString &report);
    void serviceReportChanged();
    // Drops a job the library change abandoned, silently, or one the operator cancelled. Returns
    // whether the job was either.
    bool dropIfStopped();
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
    QString m_report;
    QString m_reportLine;   // the service's report line that m_report goes with
    // Declared last, so it's destroyed first. Its destructor waits for the converter search,
    // which still uses this object.
    QThreadPool m_pool;
};
