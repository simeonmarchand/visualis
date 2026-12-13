#include "deck/deckimporter.h"

#include "deck/deckconvert.h"
#include "library/library.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "media/mediafiles.h"
#include "presentation/presentation.h"

#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QQmlEngine>

using namespace visualis;

Q_LOGGING_CATEGORY(lcDeckImporter, "visualis.deck")

namespace {

QString headline(const QString &title, ServiceList::PresentationSave save, bool saved)
{
    const bool add = save == ServiceList::PresentationSave::Add;
    if (saved)
        return add ? DeckImporter::tr("The presentation \"%1\" was added, with warnings.").arg(title)
                   : DeckImporter::tr("The presentation \"%1\" was re-imported, with warnings.").arg(title);
    return add ? DeckImporter::tr("The presentation \"%1\" wasn't added.").arg(title)
               : DeckImporter::tr("The presentation \"%1\" wasn't re-imported.").arg(title);
}

// What the operator can do about a failure, or nothing when there's no more to say than the error.
QString adviceFor(DeckFailure failure)
{
    switch (failure) {
    case DeckFailure::NoConverter:
        return DeckImporter::tr("Install LibreOffice from libreoffice.org, then add the deck again. File > Import "
                                "PowerPoint… shows whether Visualis finds it. Or export the deck as a PDF and add the "
                                "PDF, which needs no converter.");
    case DeckFailure::Unreadable:
        return DeckImporter::tr("Check that the file opens in PowerPoint or Keynote, and that it has finished "
                                "downloading or syncing. Saving it again, or exporting it as a PDF and adding the PDF, "
                                "often gets past a file LibreOffice can't open.");
    case DeckFailure::ConverterFailed:
        return DeckImporter::tr("Try again. If it fails again, export the deck as a PDF from PowerPoint or Keynote and "
                                "add the PDF, which needs no converter.");
    case DeckFailure::TimedOut:
        return DeckImporter::tr("LibreOffice's first run after it's installed or updated can be slow. Try again. If it "
                                "times out again, export the deck as a PDF from PowerPoint or Keynote and add the PDF, "
                                "which needs no converter.");
    case DeckFailure::TooManyPages:
        return DeckImporter::tr("Split the deck, or remove the slides you won't show, then add it again.");
    case DeckFailure::RenderFailed:
        return DeckImporter::tr("Export the deck as a PDF again from PowerPoint or Keynote, without a password, and add "
                                "the new file.");
    case DeckFailure::StoreFailed:
        return DeckImporter::tr("Check that the disk the library is on has free space and that Visualis can write to "
                                "it, then try again.");
    case DeckFailure::None:
    case DeckFailure::NotADeck:   // its error already names the kinds Visualis takes
    case DeckFailure::Cancelled:
        return {};
    }
    return {};
}

QString sentence(const QString &text)
{
    return text.isEmpty() ? text : text.front().toUpper() + text.sliced(1);
}

} // namespace

QString visualis::deckFailureReport(const QString &title, ServiceList::PresentationSave save, DeckFailure failure,
                                    const QString &why)
{
    QStringList parts{headline(title, save, /*saved=*/false), sentence(why), adviceFor(failure)};
    parts.removeAll(QString());
    return parts.join(QStringLiteral("\n\n"));
}

QString visualis::deckWarningsReport(const QString &title, ServiceList::PresentationSave save, const FontReport &fonts,
                                     const QString &notesProblem)
{
    QStringList parts;
    if (!fonts.missing.isEmpty()) {
        QString list;
        for (const QString &font : fonts.missing)
            list += QStringLiteral("    ") + font + QLatin1Char('\n');
        parts << DeckImporter::tr("These fonts in the deck aren't installed on this computer, so LibreOffice drew their "
                                  "text in another font. Lines may wrap or sit differently than in the deck:\n")
                     + list
                     + DeckImporter::tr("Install them, then re-import the deck. Or export the deck as a PDF on the "
                                        "computer that made it, and add the PDF.");
    }
    parts << fonts.error << notesProblem;
    parts.removeAll(QString());
    if (parts.isEmpty())
        return {};
    parts.prepend(headline(title, save, /*saved=*/true));
    return parts.join(QStringLiteral("\n\n"));
}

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
    connect(&m_deck, &DeckImport::statusChanged, this, &DeckImporter::progressChanged);
    connect(&m_deck, &DeckImport::progressChanged, this, &DeckImporter::progressChanged);
    connect(this, &DeckImporter::busyChanged, this, &DeckImporter::progressChanged);
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &DeckImporter::libraryChanged);
    if (m_services)
        connect(m_services, &ServiceList::reportChanged, this, &DeckImporter::serviceReportChanged);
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

bool DeckImporter::canImport(const QUrl &file) const
{
    return file.isLocalFile() && isPresentationFile(file.toLocalFile());
}

bool DeckImporter::importDeck(const QString &serviceId, const QUrl &file, int at)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (m_job || !m_services || !library || !canImport(file))
        return false;
    // Worked out now, against the list the operator dropped it on.
    const std::optional<ServiceList::Placement> where = m_services->placementFor(serviceId, at);
    if (!where)
        return false;
    const QString path = file.toLocalFile();
    m_job = Job{serviceId, *where, path, QFileInfo(path).completeBaseName(), library->mediaPath()};
    setReport({});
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
    m_job = Job{serviceId, source->presentation, source->path, source->title, library->mediaPath()};
    setReport({});
    start();
    return true;
}

void DeckImporter::start()
{
    emit busyChanged();
    if (isPdfFile(m_job->deck)) {
        convert({});   // drawn with no converter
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
    if (!m_job || dropIfStopped())
        return;
    m_job->stage = Job::Stage::Converting;
    m_deck.start(m_job->deck, converters, m_job->mediaFolder, m_outputSize);
}

void DeckImporter::deckStatusChanged()
{
    if (!m_job || m_job->stage != Job::Stage::Converting)
        return;
    switch (m_deck.status()) {
    case DeckImport::Finished:
        if (dropIfStopped())   // it finished before it saw the cancel
            return;
        m_job->stage = Job::Stage::Saving;
        save();
        return;
    case DeckImport::Failed:
        if (!dropIfStopped())
            giveUp(m_deck.error(), deckFailureReport(m_job->title, saveKind(), m_deck.failure(), m_deck.error()));
        return;
    case DeckImport::Cancelled:   // by a library change, or by the operator
        qCInfo(lcDeckImporter).noquote() << "deck not converted: cancelled" << m_job->deck;
        if (!dropIfStopped())
            drop();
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
                return m_services->replacePresentation(target, m_job->title, presentation, partials);
        },
        m_job->target);
    if (r.ok) {
        const QString warnings = deckWarningsReport(m_job->title, saveKind(), {m_deck.missingFonts(), m_deck.fontCheckError()},
                                                    m_deck.notesProblem());
        if (!warnings.isEmpty()) {
            m_services->reportPresentationWarnings(saveKind(), m_job->title);
            setReport(warnings);
        }
        drop();   // nothing left to remove: every copy was published
        return;
    }
    if (!r.busy) {
        const QString why = r.error.isEmpty() ? tr("it couldn't be saved in the library.") : r.error;
        giveUp(why, deckFailureReport(m_job->title, saveKind(), DeckFailure::None, why));
        return;
    }
    if (!m_job->saveDeadline) {
        m_job->saveDeadline = QDeadlineTimer(m_retryLimitMs);
        emit progressChanged();
    }
    if (m_job->saveDeadline->hasExpired()) {
        const QString why = tr("the library stayed in use by another program. Try again.");
        giveUp(why, deckFailureReport(m_job->title, saveKind(), DeckFailure::None, why));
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
    m_job->abandoned = true;
    switch (m_job->stage) {
    case Job::Stage::FindingConverter:
        m_cancel = true;   // convert() then drops it
        return;
    case Job::Stage::Converting:
        m_deck.cancel();   // it removes what it wrote, then deckStatusChanged drops the job
        return;
    case Job::Stage::Saving:
        drop();
        return;
    }
}

ServiceList::PresentationSave DeckImporter::saveKind() const
{
    return std::holds_alternative<QUuid>(m_job->target) ? ServiceList::PresentationSave::Reimport
                                                        : ServiceList::PresentationSave::Add;
}

void DeckImporter::giveUp(const QString &why, const QString &report)
{
    if (m_services) {
        m_services->reportPresentationNotSaved(saveKind(), m_job->title, why);
        setReport(report);
    }
    drop();
}

void DeckImporter::setReport(const QString &report)
{
    m_reportLine = m_services ? m_services->report() : QString();
    if (report == m_report)
        return;
    m_report = report;
    emit reportChanged();
}

void DeckImporter::serviceReportChanged()
{
    if (m_services->report() != m_reportLine)
        setReport({});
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

void DeckImporter::cancel()
{
    if (!m_job || m_job->cancelled)
        return;
    m_job->cancelled = true;
    emit progressChanged();
    switch (m_job->stage) {
    case Job::Stage::FindingConverter:
        m_cancel = true;   // convert() then drops it
        return;
    case Job::Stage::Converting:
        m_deck.cancel();   // it removes what it wrote, then deckStatusChanged drops the job
        return;
    case Job::Stage::Saving:   // waiting for a busy library, so nothing has been published
        dropIfStopped();
        return;
    }
}

bool DeckImporter::dropIfStopped()
{
    if (m_job->abandoned) {
        drop();
        return true;
    }
    if (m_job->cancelled) {
        giveUp(tr("the import was cancelled."), {});
        return true;
    }
    return false;
}

QString DeckImporter::progress() const
{
    if (!m_job)
        return {};
    if (m_job->cancelled)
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
