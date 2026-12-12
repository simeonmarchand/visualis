#pragma once

#include "deck/converterfinder.h"
#include "deck/deckimport.h"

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

class QJSEngine;
class QQmlEngine;
class ServiceList;
class SongLibrary;

// Turns a deck dropped on a service, or chosen from its + menu, into a presentation item
// (#345). It finds LibreOffice, converts the deck off the GUI thread (DeckImport), then hands
// the slides to ServiceList::addPresentation, which publishes them and saves the item in one
// step. A busy library is tried again for a while rather than waited on. One deck at a time.
// A deck that isn't added is reported in the service's report line.
class DeckImporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The conversion: its status, progress, error and missing fonts, for the progress and error
    // UI (#348).
    Q_PROPERTY(DeckImport *deck READ deck CONSTANT)
    // From importDeck until the item is added or the deck is given up.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // For a file dialog: the decks it converts.
    Q_PROPERTY(QStringList nameFilters READ nameFilters CONSTANT)

public:
    DeckImporter(ServiceList *services, SongLibrary *songs, QObject *parent = nullptr);
    ~DeckImporter() override;
    static DeckImporter *create(QQmlEngine *qml, QJSEngine *);

    // Whether `file` is a local deck the importer converts, for drop targets.
    Q_INVOKABLE bool canImport(const QUrl &file) const;
    // Converts `file` and adds it to service `serviceId` at `at` (-1: after the selection), named
    // for the file. Refused while another deck is in hand, or when it isn't a deck.
    Q_INVOKABLE bool importDeck(const QString &serviceId, const QUrl &file, int at = -1);

    DeckImport *deck() { return &m_deck; }
    bool busy() const { return m_job.has_value(); }
    QStringList nameFilters() const;

    // Tests: converters to use instead of searching, the slides' size, and how often and how
    // long to try a busy library again.
    void setConverters(std::optional<visualis::Converters> converters) { m_converters = std::move(converters); }
    void setOutputSize(QSize size) { m_outputSize = size; }
    void setRetry(int intervalMs, int limitMs);

signals:
    void busyChanged();

private:
    struct Job {
        enum class Stage { FindingConverter, Converting, Saving };
        QString serviceId;
        int at = -1;
        QString deck;
        QString title;
        QString mediaFolder;
        Stage stage = Stage::FindingConverter;
        bool abandoned = false;   // the library changed: nothing is added or reported
        std::optional<QDeadlineTimer> saveDeadline;   // set at the first busy attempt
    };

    void convert(const visualis::Converters &converters);
    void deckStatusChanged();
    void save();
    void libraryChanged();
    // Tells the operator the deck wasn't added and why, then drops it.
    void giveUp(const QString &why);
    // Removes the slides' partial copies still in hand, and ends the job.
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
