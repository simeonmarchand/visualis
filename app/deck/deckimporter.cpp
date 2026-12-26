#include "deck/deckimporter.h"

#include "deck/deckconvert.h"
#include "deck/deckreport.h"
#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "media/mediafiles.h"
#include "presentation/presentation.h"

#include <QDir>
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
    // The progress text comes from the job's stage, so deckStatusChanged sets the stage first.
    connect(&m_deck, &DeckImport::statusChanged, this, [this] {
        deckStatusChanged();
        emit progressChanged();
    });
    connect(&m_deck, &DeckImport::progressChanged, this, &DeckImporter::progressChanged);
    connect(this, &DeckImporter::busyChanged, this, &DeckImporter::progressChanged);
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &DeckImporter::libraryChanged);
}

DeckImporter::~DeckImporter()
{
    m_cancel = true;   // so the pool's wait doesn't sit out a slow soffice --version
    if (m_job && m_job->stage == Job::Stage::Saving)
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

QStringList DeckImporter::nameFilters() const
{
    QStringList patterns;
    for (const QString &extension : presentationExtensions())
        patterns << QStringLiteral("*.") + extension;
    return {tr("Presentations (%1)").arg(patterns.join(' '))};
}

namespace {

// The kind of a dropped or chosen file or folder. Only a drop or a dialog calls this, so the
// path exists and reading it doesn't block.
DeckKind kindOfLocal(const QUrl &file)
{
    if (!file.isLocalFile())
        return DeckKind::None;
    const QString path = QDir::cleanPath(file.toLocalFile());   // a folder's URL may end in a slash
    const QFileInfo info(path);
    // A macOS package (an app, a Pages document) is a file to the operator, though it's a
    // folder with preview images in it. isBundle is false elsewhere.
    if (info.isBundle())
        return DeckKind::None;
    return deckKindOf(path, info.isDir());
}

} // namespace

bool DeckImporter::canImport(const QUrl &file) const
{
    return kindOfLocal(file) != DeckKind::None;
}

bool DeckImporter::importDeck(const QString &serviceId, const QUrl &file, int at)
{
    return addDeck(serviceId, file, at, DeckRoute::Direct);
}

bool DeckImporter::importDeckThroughPdf(const QString &serviceId, const QUrl &file)
{
    return addDeck(serviceId, file, -1, DeckRoute::ThroughPdf);
}

bool DeckImporter::addDeck(const QString &serviceId, const QUrl &file, int at, DeckRoute route)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    const DeckKind kind = kindOfLocal(file);
    if (m_job || !m_services || !library || kind == DeckKind::None)
        return false;
    // Worked out now, against the list the operator dropped it on.
    const std::optional<ServiceList::Placement> where = m_services->placementFor(serviceId, at);
    if (!where)
        return false;
    const QFileInfo info(QDir::cleanPath(file.toLocalFile()));
    QString title = kind == DeckKind::SlideImages ? info.fileName() : info.completeBaseName();
    if (route == DeckRoute::ThroughPdf)
        title += tr(" (PDF)");
    m_job = Job{serviceId, *where, info.filePath(), kind, title, library->mediaPath(), route};
    start();
    return true;
}

bool DeckImporter::reimportDeck(const QString &serviceId, const QString &itemId)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (m_job || !m_services || !library)
        return false;
    const std::optional<DeckSource> source = m_services->deckSource(serviceId, itemId);
    if (!source) {
        m_services->reportPresentationNotSaved(ServiceList::PresentationSave::Reimport, {},
                                               tr("Visualis doesn't know which deck file it came from."));
        return false;
    }
    // Uses only the file name, so a deck on an unresponsive volume can't block the GUI thread.
    // Only a folder of slide images gets imported without a deck or PDF extension. The
    // conversion checks that the path is still this kind.
    const DeckKind kind = deckKindOf(source->path, !isPresentationFile(source->path));
    m_job = Job{serviceId, source->presentation, source->path, kind, source->title, library->mediaPath()};
    start();
    return true;
}

void DeckImporter::start()
{
    emit busyChanged();
    if (m_job->kind != DeckKind::Deck) {
        convert({});   // a PDF or a folder of slide images, drawn with no converter
        return;
    }
    if (m_converters) {
        convert(*m_converters);
        return;
    }
    // Running soffice --version can take seconds.
    m_cancel = false;
    m_pool.start([this] {
        const Converters found = findConverters(ConverterProbe::system(), m_cancel);
        // Qt queues this call to this object's thread. The destructor destroys the pool first, so
        // this object still exists when the call runs.
        QMetaObject::invokeMethod(this, [this, found] { convert(found); }, Qt::QueuedConnection);
    });
}

void DeckImporter::convert(const Converters &converters)
{
    if (!m_job || endIfStopped())
        return;
    m_job->stage = Job::Stage::Converting;
    m_deck.start(m_job->deck, m_job->kind, converters, m_job->mediaFolder, m_outputSize, m_job->route);
}

void DeckImporter::deckStatusChanged()
{
    if (!m_job || m_job->stage != Job::Stage::Converting)
        return;
    switch (m_deck.status()) {
    case DeckImport::Finished:
        if (endIfStopped())   // it finished before it saw the cancel
            return;
        m_job->stage = Job::Stage::Saving;
        save();
        return;
    case DeckImport::Failed:
        if (!endIfStopped())
            giveUp(m_deck.failure(), m_deck.error());
        return;
    case DeckImport::Cancelled:   // only stop() cancels it
        qCInfo(lcDeckImporter).noquote() << "deck not converted: cancelled" << m_job->deck;
        endIfStopped();
        return;
    default:
        return;
    }
}

void DeckImporter::save()
{
    if (!m_job || !m_services)
        return;
    Presentation presentation;
    presentation.title = m_job->title;
    presentation.sourcePath = m_job->deck;
    presentation.sourceStamp = m_deck.sourceStamp();
    QStringList partials;
    for (const DeckSlide &s : m_deck.slides()) {
        presentation.slides << PresentationSlide{s.contentHash, mediaFileFor(s.contentHash, kDeckSlideExtension), s.size,
                                                 s.notes};
        partials << s.partial;
    }
    const ServiceStore::Result r = std::visit(
        [&](const auto &target) {
            if constexpr (std::is_same_v<std::decay_t<decltype(target)>, ServiceList::Placement>)
                return m_services->addPresentation(m_job->serviceId, presentation, partials, target);
            else
                return m_services->replacePresentation(target, presentation, partials);
        },
        m_job->target);
    if (r.ok) {
        qCInfo(lcDeckImporter).noquote()
            << (saveKind() == ServiceList::PresentationSave::Reimport ? "deck reimported:" : "deck imported:")
            << m_job->title << QStringLiteral("(%1 slides)").arg(presentation.slides.size());
        const QString warnings = m_job->kind == DeckKind::SlideImages
                                     ? imageFolderWarnings(m_deck.skipped())
                                     : deckWarnings(m_job->deck, m_deck.fonts(), m_deck.notesProblem());
        m_services->reportPresentationSaved(saveKind(), m_job->title, warnings);
        drop();   // nothing left to remove: every copy was published
        return;
    }
    if (!r.busy) {
        giveUp(DeckFailure::None, r.error.isEmpty() ? tr("it couldn't be saved in the library.") : r.error);
        return;
    }
    if (!m_job->saveDeadline) {
        m_job->saveDeadline = QDeadlineTimer(m_retryLimitMs);
        emit progressChanged();
    }
    if (m_job->saveDeadline->hasExpired()) {
        giveUp(DeckFailure::None, tr("the library stayed in use by another program. Try again."));
        return;
    }
    m_retry.start();
}

void DeckImporter::libraryChanged()
{
    if (!m_job)
        return;
    // Its service and media folder belong to the other library, so the importer adds none of it
    // there.
    qCInfo(lcDeckImporter).noquote() << "deck dropped: the library changed" << m_job->deck;
    stop(Stop::Abandoned);
}

void DeckImporter::cancel()
{
    stop(Stop::Cancelled);
}

void DeckImporter::stop(Stop why)
{
    if (!m_job || m_job->stopped == Stop::Abandoned || m_job->stopped == why)
        return;
    m_job->stopped = why;
    emit progressChanged();
    switch (m_job->stage) {
    case Job::Stage::FindingConverter:
        m_cancel = true;   // convert() then ends it
        return;
    case Job::Stage::Converting:
        m_deck.cancel();   // it removes what it wrote, then deckStatusChanged ends the job
        return;
    case Job::Stage::Saving:   // waiting for a busy library, so nothing has been published
        endIfStopped();
        return;
    }
}

bool DeckImporter::endIfStopped()
{
    switch (m_job->stopped) {
    case Stop::None:
        return false;
    case Stop::Abandoned:
        drop();
        return true;
    case Stop::Cancelled:
        giveUp(DeckFailure::Cancelled, tr("the import was cancelled."));
        return true;
    }
    return false;
}

ServiceList::PresentationSave DeckImporter::saveKind() const
{
    return std::holds_alternative<QUuid>(m_job->target) ? ServiceList::PresentationSave::Reimport
                                                        : ServiceList::PresentationSave::Add;
}

void DeckImporter::giveUp(DeckFailure failure, const QString &why)
{
    if (failure != DeckFailure::Cancelled)
        qCWarning(lcDeckImporter).noquote() << "deck import failed:" << m_job->title << "-" << why;
    if (m_services)
        m_services->reportPresentationNotSaved(saveKind(), m_job->title, why, deckAdvice(failure));
    drop();
}

void DeckImporter::drop()
{
    // Only a finished conversion leaves partial copies; a failed or cancelled one removes its own.
    if (m_deck.status() == DeckImport::Finished) {
        for (const DeckSlide &s : m_deck.slides())
            QFile::remove(s.partial);   // one already published isn't there any more
    }
    m_retry.stop();
    m_job.reset();
    emit busyChanged();
}

QString DeckImporter::progress() const
{
    if (!m_job)
        return {};
    if (m_job->stopped != Stop::None)
        return tr("Cancelling…");
    switch (m_job->stage) {
    case Job::Stage::FindingConverter:
        return tr("Looking for LibreOffice…");
    case Job::Stage::Converting:
        if (m_deck.status() == DeckImport::Converting)
            return tr("Converting \"%1\" with LibreOffice…").arg(m_job->title);
        if (const int total = m_deck.slideCount(); total > 0)
            return tr("Drawing \"%1\": slide %2 of %3…").arg(m_job->title).arg(qMin(m_deck.slidesDone() + 1, total)).arg(total);
        return tr("Opening \"%1\"…").arg(m_job->title);
    case Job::Stage::Saving:
        return m_job->saveDeadline ? tr("Waiting for the library: another program is using it…")
                                   : tr("Saving \"%1\"…").arg(m_job->title);
    }
    return {};
}
