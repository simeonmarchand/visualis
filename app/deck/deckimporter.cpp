#include "deck/deckimporter.h"

#include "deck/deckconvert.h"
#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"

#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QQmlEngine>

using namespace visualis;

Q_LOGGING_CATEGORY(lcDeckImporter, "visualis.deck")

DeckImporter::DeckImporter(ServiceList *services, SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_services(services)
    , m_songs(songs)
{
    m_pool.setMaxThreadCount(1);
    m_retry.setSingleShot(true);
    m_retry.setInterval(250);
    connect(&m_retry, &QTimer::timeout, this, &DeckImporter::save);
    connect(&m_deck, &DeckImport::statusChanged, this, &DeckImporter::deckStatusChanged);
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &DeckImporter::libraryChanged);
}

DeckImporter::~DeckImporter()
{
    m_cancel = true;   // so the pool's wait doesn't sit out a slow soffice --version
    if (m_job && m_job->saving)
        drop();
}

DeckImporter *DeckImporter::create(QQmlEngine *qml, QJSEngine *)
{
    return new DeckImporter(qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                            qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

void DeckImporter::setRetry(int intervalMs, int limitMs)
{
    m_retry.setInterval(intervalMs);
    m_retryLimitMs = limitMs;
}

bool DeckImporter::canImport(const QUrl &file) const
{
    return file.isLocalFile() && isDeckFile(file.toLocalFile());
}

bool DeckImporter::importDeck(const QString &serviceId, const QUrl &file, int at)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (m_job || !m_services || !library || !canImport(file))
        return false;
    const QString path = file.toLocalFile();
    m_job = Job{serviceId, at, path, QFileInfo(path).completeBaseName(), library->mediaPath()};
    emit busyChanged();
    if (m_converters) {
        convert(*m_converters);
        return true;
    }
    // Running soffice --version can take seconds.
    m_cancel = false;
    m_pool.start([this] {
        const Converters found = findConverters(ConverterProbe::system(), m_cancel);
        // Qt queues this call to this object's thread. The pool is destroyed first, so this object still exists.
        QMetaObject::invokeMethod(this, [this, found] { convert(found); }, Qt::QueuedConnection);
    });
    return true;
}

void DeckImporter::convert(const Converters &converters)
{
    if (!m_job)
        return;
    if (m_job->mediaFolder.isEmpty()) {   // the library changed during the search
        finish();
        return;
    }
    m_deck.start(m_job->deck, converters, m_job->mediaFolder, m_outputSize);
}

void DeckImporter::deckStatusChanged()
{
    if (!m_job)
        return;
    switch (m_deck.status()) {
    case DeckImport::Finished:
        if (m_job->mediaFolder.isEmpty())
            drop();
        else
            save();
        return;
    case DeckImport::Failed:
    case DeckImport::Cancelled:
        // What went wrong is the deck's `error`, shown by #348.
        qCWarning(lcDeckImporter).noquote() << "deck not converted:" << m_job->deck << m_deck.error();
        finish();
        return;
    default:
        return;
    }
}

void DeckImporter::save()
{
    if (!m_job || !m_services)
        return;
    m_job->saving = true;
    const ServiceStore::Result r =
        m_services->addPresentation(m_job->serviceId, m_job->title, m_job->deck, m_deck.slides(), m_job->at);
    if (r.ok) {
        finish();
        return;
    }
    if (!r.busy) {   // ServiceList reported it
        drop();
        return;
    }
    if (!m_job->saveDeadline)
        m_job->saveDeadline = QDeadlineTimer(m_retryLimitMs);
    if (m_job->saveDeadline->hasExpired()) {
        m_services->reportPresentationNotAdded(
            m_job->title, tr("the library stayed in use by another program. Add the deck again."));
        drop();
        return;
    }
    m_retry.start();
}

void DeckImporter::libraryChanged()
{
    if (!m_job)
        return;
    // Its service and media folder are the other library's. A conversion running stops and
    // removes what it wrote; slides in hand are removed now.
    qCInfo(lcDeckImporter).noquote() << "deck dropped: the library changed" << m_job->deck;
    m_job->mediaFolder.clear();
    if (m_job->saving) {
        drop();
        return;
    }
    m_cancel = true;
    m_deck.cancel();
}

void DeckImporter::drop()
{
    for (const DeckSlide &s : m_deck.slides())
        QFile::remove(s.partial);   // one already published isn't there any more
    finish();
}

void DeckImporter::finish()
{
    m_retry.stop();
    m_job.reset();
    emit busyChanged();
}
