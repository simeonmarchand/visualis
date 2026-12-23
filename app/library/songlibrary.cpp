#include "library/songlibrary.h"

#include "import/propresenter.h"
#include "library/cclilicense.h"
#include "library/library.h"
#include "library/grouplibrary.h"
#include "library/templatelibrary.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "pco/songlink.h"
#include "song/lyricspaste.h"
#include "song/slidelist.h"
#include "song/songjson.h"
#include "song/songlimits.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatejson.h"

#include <QDir>
#include <QElapsedTimer>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QLocale>
#include <QStandardPaths>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcLibrary, "visualis.library")

namespace {
// Files read but not yet saved; the worker waits when this many are queued.
constexpr int kMaxQueued = 200;
} // namespace

// What the worker shares with the GUI thread: files it has read, waiting to be saved here.
// The worker never touches the library or SongLibrary.
struct ImportState {
    std::atomic_bool stop = false;
    std::atomic_int total = -1;   // until the folder is listed
    QMutex mutex;
    QWaitCondition roomFree;
    QList<ImportFile> ready;
};

struct SongLibrary::ImportRun {
    QThread *thread = nullptr;
    std::shared_ptr<ImportState> state;
    QString source;
    std::unique_ptr<ImportWriter> writer;   // null once stopped
    int handled = 0;                        // files saved or reported
    bool readAll = false;                   // the worker has finished
    std::optional<ImportSummary> stopped;   // the report as it stood when stopped
};

SongLibrary::SongLibrary(QObject *parent)
    : QObject(parent)
{
    m_importSave.setInterval(10);
    connect(&m_importSave, &QTimer::timeout, this, &SongLibrary::saveImported);
    m_templates = new TemplateLibrary(this);
    m_groups = new GroupLibrary(this);
    m_ccliLicense = new CcliLicense(this);
    connect(m_templates, &TemplateLibrary::templatesChanged, this, [this] {
        emit templatesChanged();
        renderAgain();
    });
    connect(m_ccliLicense, &CcliLicense::numberChanged, this, &SongLibrary::renderAgain);
}

const TemplateSet &SongLibrary::templates() const
{
    return m_templates->templates();
}

QString SongLibrary::ccliLicense() const
{
    return m_ccliLicense->number();
}

// This handles only a template or license change. An edit to the song itself waits for the
// next go-live (#44).
void SongLibrary::renderAgain()
{
    emit selectionChanged();   // the grid's previews
    QQmlEngine *engine = qmlEngine(this);
    auto *live = engine ? engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState") : nullptr;
    if (!live || live->item().source || live->song().id.isNull())
        return;   // nothing from the library is live
    live->update(liveSong(live->song(), live->arrangementId(), templates(), ccliLicense()));   // the song as it went live
}

void SongLibrary::updateLiveLibrarySong(const Song &song)
{
    QQmlEngine *engine = qmlEngine(this);
    auto *live = engine ? engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState") : nullptr;
    if (!live || live->item().source || live->song().id != song.id)
        return;
    live->update(liveSong(song, live->arrangementId(), templates(), ccliLicense()));
}

SongLibrary::~SongLibrary()
{
    if (!m_import)
        return;
    // Quitting mid-import: give the file in hand a moment, then leave the worker to the
    // process exit. It holds nothing of this object's.
    stopImport();
    disconnect(m_import->thread, nullptr, this, nullptr);
    if (m_import->thread->wait(3000))
        delete m_import->thread;
    else
        qCWarning(lcLibrary) << "import still running at quit; left to finish its file";
}

QString SongLibrary::defaultFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath("Visualis");
}

bool SongLibrary::openLibrary(const QString &folder)
{
    dropLibrary();
    m_attemptedFolder = folder.isEmpty() ? QString() : QFileInfo(folder).absoluteFilePath();
    Library::OpenResult result = Library::open(folder);
    if (result.library) {
        m_library = std::move(result.library);
        m_store = std::make_unique<SongStore>(*m_library);
        m_openError = Library::OpenError::None;
        m_error.clear();
        qCInfo(lcLibrary).noquote() << "library:" << folder;
        // The #266 color remap runs at startup rather than as a schema step, so a failure here
        // can't keep the library closed. If the database is busy or the remap fails, it runs
        // again the next time the library opens.
        if (const SongStore::PaletteRemap remap = m_store->remapOldGroupColors(); !remap.result.ok)
            qCWarning(lcLibrary).noquote() << "group palette not updated, will try next launch:"
                                           << (remap.result.busy ? QStringLiteral("library busy") : remap.result.error);
        else if (remap.ran)
            qCInfo(lcLibrary) << "group palette: recolored" << remap.changed << "groups still in an old default color";
    } else {
        m_openError = result.error;
        m_error = result.message;
        qCWarning(lcLibrary).noquote() << "library not opened:" << folder << "-" << result.message;
    }
    notifyLibraryChanged();
    return m_library != nullptr;
}

QStringList SongLibrary::saveHeldEdits()
{
    QStringList held;
    emit heldEditsWanted(&held);
    return held;
}

QString SongLibrary::saveHeldEditsReport()
{
    const QStringList held = saveHeldEdits();
    if (held.isEmpty())
        return {};
    QStringList titles;
    for (const QString &t : held)
        titles << u'"' + t + u'"';
    return tr("Another program is using the library, so edits to %1 aren't saved yet.")
        .arg(QLocale().createSeparatedList(titles));
}

void SongLibrary::closeLibrary()
{
    dropLibrary();
    m_attemptedFolder.clear();
    m_openError = Library::OpenError::None;
    m_error.clear();
    notifyLibraryChanged();
}

void SongLibrary::notifyLibraryChanged()
{
    emit libraryChanged();
    emit storedSongsChanged();
    emit songsChanged();
    emit selectionChanged();
}

void SongLibrary::dropLibrary()
{
    // An import into the old library stops without waiting for the worker. Its report says
    // what was imported.
    stopImport();
    m_store.reset();
    m_library.reset();
    m_selected.reset();
}

QString SongLibrary::folder() const
{
    return m_library ? m_library->folder() : QString();
}

bool SongLibrary::matches(const QString &title, const QString &search)
{
    const QStringList words = search.split(' ', Qt::SkipEmptyParts);
    return std::all_of(words.cbegin(), words.cend(),
                       [&](const QString &w) { return title.contains(w, Qt::CaseInsensitive); });
}

void SongLibrary::setSearch(const QString &search)
{
    if (search == m_search)
        return;
    m_search = search;
    emit songsChanged();
}

QVariantList SongLibrary::songs() const
{
    return songsMatching(m_search);
}

QString SongLibrary::countText() const
{
    if (!m_store)
        return {};
    const QList<SongSummary> all = m_store->list();
    const auto shown = std::ranges::count_if(all, [this](const SongSummary &s) { return matches(s.title, m_search); });
    const QString songs = all.size() == 1 ? tr("1 song") : tr("%1 songs").arg(all.size());
    return shown == all.size() ? songs : tr("%1 of %2").arg(shown).arg(songs);
}

QVariantList SongLibrary::songsMatching(const QString &query) const
{
    QVariantList list;
    if (!m_store)
        return list;
    for (const SongSummary &s : m_store->list()) {
        if (matches(s.title, query))
            list.append(QVariantMap{{"id", s.id.toString(QUuid::WithoutBraces)}, {"title", s.title}});
    }
    return list;
}

void SongLibrary::select(const QString &id)
{
    m_selected = m_store ? m_store->load(QUuid::fromString(id)) : std::nullopt;
    emit selectionChanged();
}

QString SongLibrary::selectedId() const
{
    return m_selected ? m_selected->id.toString(QUuid::WithoutBraces) : QString();
}

QString SongLibrary::selectedTitle() const
{
    return m_selected ? m_selected->title : QString();
}

QVariantList SongLibrary::selectedSlides() const
{
    if (!m_selected)
        return {};
    // Includes disabled slides dimmed with each slide's liveIndex and keys, matching Show mode's
    // service grid so the right-click slide menu can edit, disable and re-enable tiles (#534).
    const LiveItem item = liveSong(*m_selected, {}, templates(), ccliLicense());
    const QList<LiveSlide> shown = shownSlides(item);
    QVariantList slides = slideMaps(shown, /*songGroups=*/true);
    const QString songId = m_selected->id.toString(QUuid::WithoutBraces);
    for (qsizetype i = 0; i < slides.size(); ++i) {
        const LiveSlide &slide = shown[i];
        const bool editable = isStoredSongSlide(item, slide);
        QVariantMap map = slides[i].toMap();
        map.insert("songId", editable ? songId : QString());
        map.insert("slideKey", editable ? slideKey(slide.slide.groupId, slide.slide.indexInGroup) : QString());
        map.insert("groupId", editable ? slide.slide.groupId.toString(QUuid::WithoutBraces) : QString());
        slides[i] = map;
    }
    return slides;
}

bool SongLibrary::goLive(int index)
{
    // The LiveState singleton of the engine this library belongs to.
    QQmlEngine *engine = qmlEngine(this);
    if (!m_selected || !engine)
        return false;
    auto *live = engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
    return live && live->show(liveSong(*m_selected, {}, templates(), ccliLicense()), index);
}

bool SongLibrary::selectedMatchesLive() const
{
    QQmlEngine *engine = qmlEngine(this);
    if (!m_selected || !engine)
        return false;
    auto *live = engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
    return live && !live->item().source && live->song() == *m_selected;
}

bool SongLibrary::importProPresenter(const QUrl &folder)
{
    const QString path = folder.toLocalFile();
    return startImport({QStringLiteral("from ProPresenter"), [path] { return propresenter::presentationFiles(path); },
                        propresenter::readForImport, ImportWriter::Duplicates::SkipSameTitle});
}

bool SongLibrary::importSongs(const QUrl &folder)
{
    const QString path = folder.toLocalFile();
    return startImport({{}, [path] { return songFiles(path); }, readSongFile,
                        ImportWriter::Duplicates::SkipSameIdWarnSameTitle});
}

bool SongLibrary::startImport(const ImportJob &job)
{
    if (!m_store || m_import)
        return false;
    auto state = std::make_shared<ImportState>();
    QThread *thread = QThread::create([state, job] {
        const QFileInfoList files = job.list();
        state->total = int(files.size());
        for (const QFileInfo &file : files) {
            if (state->stop)
                return;
            ImportFile read = job.read(file);
            QMutexLocker lock(&state->mutex);
            while (state->ready.size() >= kMaxQueued && !state->stop)
                state->roomFree.wait(&state->mutex);
            if (state->stop)
                return;
            state->ready.append(std::move(read));
        }
    });
    m_import = std::make_unique<ImportRun>();
    m_import->thread = thread;
    m_import->state = state;
    m_import->source = job.source;
    m_import->writer = std::make_unique<ImportWriter>(*m_store, job.duplicates);
    connect(thread, &QThread::finished, this, [this] {
        if (!m_import)
            return;
        m_import->readAll = true;
        saveImported();   // the rest, or finish
    });
    thread->start();
    m_importSave.start();
    emit importingChanged();
    emit importProgressChanged();
    return true;
}

void SongLibrary::saveImported()
{
    if (!m_import)
        return;
    ImportRun &run = *m_import;
    ImportState &state = *run.state;
    if (run.writer) {
        bool anyReady;
        {
            QMutexLocker lock(&state.mutex);
            anyReady = !state.ready.isEmpty();
        }
        std::optional<SongStore::Batch> batch;
        if (anyReady) {
            batch.emplace(*m_store);
            run.writer->startBatch();
        }
        // The budget starts after startBatch() and always admits one file, so a big library
        // (or a slow machine) slows an import down but can't stop it.
        QElapsedTimer budget;
        budget.start();
        int saved = 0;
        while (anyReady && (saved == 0 || budget.elapsed() < kSaveBudgetMs)) {
            std::optional<ImportFile> next;
            {
                QMutexLocker lock(&state.mutex);
                if (!state.ready.isEmpty()) {
                    next = state.ready.takeFirst();
                    state.roomFree.wakeOne();
                }
            }
            if (!next)
                break;
            run.writer->add(std::move(*next));
            ++run.handled;
            ++saved;
        }
        if (saved > 0) {
            if (const SongStore::Result committed = batch->commit(); !committed.ok)
                run.writer->batchFailed(committed.error);
            emit importProgressChanged();
        }
    }
    bool drained;
    {
        QMutexLocker lock(&state.mutex);
        drained = state.ready.isEmpty();
    }
    if (run.readAll && (drained || !run.writer))
        finishImport();
}

void SongLibrary::stopImport()
{
    if (!m_import || !m_import->writer)
        return;
    m_importSave.stop();
    m_import->stopped = importSummary();
    m_import->stopped->stopped = m_import->handled < m_import->state->total || !m_import->readAll;
    m_import->writer.reset();   // it saves into the library that's closing
    m_import->state->stop = true;
    {
        QMutexLocker lock(&m_import->state->mutex);
        m_import->state->ready.clear();
        m_import->state->roomFree.wakeAll();
    }
    emit importProgressChanged();
    if (m_import->readAll)   // finish once the caller is done switching libraries
        QMetaObject::invokeMethod(this, &SongLibrary::finishImport, Qt::QueuedConnection);
    else
        connect(m_import->thread, &QThread::finished, this, &SongLibrary::finishImport, Qt::SingleShotConnection);
}

SongLibrary::ImportSummary SongLibrary::importSummary() const
{
    const SongImportReport &r = m_import->writer->report();
    return ImportSummary{m_import->source, r.imported, r.skipped, r.failed, r.warnings, false,
                         m_import->handled, m_import->state->total};
}

void SongLibrary::finishImport()
{
    if (!m_import)
        return;
    m_importSave.stop();
    m_import->thread->wait();   // already finished: returns at once
    delete m_import->thread;
    const ImportSummary summary = m_import->stopped ? *m_import->stopped : importSummary();
    m_import.reset();
    setReport(importReport(summary));
    if (summary.stopped)
        qCInfo(lcLibrary) << "import stopped after" << summary.filesDone << "of" << summary.filesTotal << "files";
    emit importingChanged();
    emit importProgressChanged();
    emit storedSongsChanged();
    emit songsChanged();
    emit importFinished();
}

QString SongLibrary::importProgress() const
{
    if (!m_import)
        return {};
    if (!m_import->writer)
        return QStringLiteral("Stopping the import…");
    const int total = m_import->state->total;
    if (total <= 0)
        return QStringLiteral("Importing…");
    return QStringLiteral("Importing %1 of %2 files…").arg(qMin(m_import->handled + 1, total)).arg(total);
}

QString SongLibrary::importReport(const ImportSummary &s)
{
    QStringList lines;
    if (s.stopped && s.filesTotal < 0)
        lines << QStringLiteral("The import was stopped before its files were counted.");
    else if (s.stopped)
        lines << QStringLiteral("The import was stopped after %1 of %2 files.").arg(s.filesDone).arg(s.filesTotal);
    lines << (s.source.isEmpty() ? QStringLiteral("Imported %1 %2.").arg(s.imported.size()).arg(s.noun)
                                 : QStringLiteral("Imported %1 %2 %3.").arg(s.imported.size()).arg(s.noun, s.source));
    // Skips grouped by reason, in the order first seen, each file named so it can be found.
    QStringList reasons;
    QHash<QString, QStringList> files;
    for (const auto &[file, reason] : s.skipped) {
        if (!files.contains(reason))
            reasons << reason;
        files[reason] << file;
    }
    for (const QString &reason : std::as_const(reasons)) {
        lines << QStringLiteral("Skipped %1: %2:").arg(files[reason].size()).arg(reason);
        for (const QString &file : std::as_const(files[reason]))
            lines << QStringLiteral("  %1").arg(file);
    }
    for (const auto &[file, error] : s.failed)
        lines << QStringLiteral("Couldn't read %1: %2").arg(file, error);
    lines += s.warnings;
    return lines.join('\n');
}

QString SongLibrary::summarizeReport(const QString &report, int maxLines)
{
    QStringList lines = report.split('\n');
    if (lines.size() <= maxLines)
        return report;
    const qsizetype hidden = lines.size() - (maxLines - 1);
    lines.resize(maxLines - 1);
    lines << QStringLiteral("…and %1 more (see Details)").arg(hidden);
    return lines.join('\n');
}

bool SongLibrary::createFromPaste(const QString &title, const QString &lyrics)
{
    if (!m_store)
        return false;
    if (title.trimmed().isEmpty() || lyrics.trimmed().isEmpty()) {
        setReport(QStringLiteral("A new song needs a title and lyrics."));
        return false;
    }
    QStringList warnings;
    PasteOptions options;
    options.groups = m_groups->groups();
    Song song = songFromPastedLyrics(title.trimmed(), lyrics, options, &warnings);
    if (const SongStore::Result saved = m_store->saveAlone(song, Library::Transaction::Lock::NowOrBusy); !saved.ok) {
        setReport(saved.busy
                      ? QStringLiteral("Couldn't save \"%1\": the library is in use by another program. Try again.")
                            .arg(song.title)
                      : saved.error);
        return false;
    }
    QStringList lines{QStringLiteral("Created \"%1\".").arg(song.title)};
    lines += warnings;
    setReport(lines.join('\n'));
    emit storedSongsChanged();
    emit songsChanged();
    m_selected = song;
    emit selectionChanged();
    return true;
}

bool SongLibrary::removeSong(const QString &id)
{
    if (!m_store) {
        setReport(QStringLiteral("The song library isn't open."));
        return false;
    }
    if (const SongStore::Result r = m_store->remove(QUuid::fromString(id)); !r.ok) {
        setReport(r.busy ? QStringLiteral("The song wasn't deleted: the library is in use by another program. Try again.")
                         : r.error);
        return false;
    }
    if (m_selected && m_selected->id == QUuid::fromString(id)) {
        m_selected.reset();
        emit selectionChanged();
    }
    emit storedSongsChanged();
    emit songsChanged();
    return true;
}

std::optional<Song> SongLibrary::loadSong(const QUuid &id) const
{
    return m_store ? m_store->load(id) : std::nullopt;
}

SongStore::Result SongLibrary::saveSong(Song &song, Library::Transaction::Lock lock)
{
    if (!m_store)
        return {false, QStringLiteral("The song library isn't open.")};
    const SongStore::Result r = m_store->saveAlone(song, lock);
    if (!r.ok)
        return r;
    emit storedSongsChanged();
    emit songsChanged();   // the title may have changed
    if (m_selected && m_selected->id == song.id) {
        m_selected = song;
        emit selectionChanged();
    }
    return r;   // what's live stays as shown until the next go-live (#44)
}

void SongLibrary::songsWritten(const QList<QUuid> &ids)
{
    if (!m_store || ids.isEmpty())
        return;
    emit storedSongsChanged();
    emit songsChanged();
    if (m_selected && ids.contains(m_selected->id)) {
        m_selected = m_store->load(m_selected->id);
        emit selectionChanged();
    }
}

void SongLibrary::notifyItemsImported()
{
    if (!m_store)
        return;
    emit storedSongsChanged();
    emit songsChanged();
    emit itemsImported();
}

SongStore::Result SongLibrary::saveSlideOverrides(Song &song, Library::Transaction::Lock lock)
{
    if (!m_store)
        return {false, QStringLiteral("The song library isn't open.")};
    const SongStore::Result r = m_store->saveSlideOverrides(song, lock);
    if (r.ok)
        overridesSaved({song});
    return r;
}

void SongLibrary::overridesSaved(const QList<Song> &songs)
{
    for (const Song &song : songs) {
        updateLiveLibrarySong(song);
        if (m_selected && m_selected->id == song.id) {
            m_selected = song;
            emit selectionChanged();
        }
    }
    emit slideOverridesSaved(songs);
}

QString SongLibrary::editSlides(const QVariantMap &slides, const std::function<QString(QJsonObject &)> &edit)
{
    if (!m_store)
        return QStringLiteral("The song library isn't open.");
    QString refusal;
    emit slidesEditWanted(slides, &refusal);
    if (!refusal.isEmpty())
        return refusal;
    QList<Song> edited;
    for (const auto &[id, keys] : slides.asKeyValueRange()) {
        std::optional<Song> song = m_store->load(QUuid::fromString(id));
        if (!song)
            return QStringLiteral("One of the songs is no longer in the library.");
        bool changed = false;
        for (const QString &key : keys.toStringList()) {
            const auto place = parseSlideKey(key);
            Group *g = place ? song->group(place->first) : nullptr;
            if (!g || place->second < 0 || place->second >= g->slides.size())
                return QStringLiteral("The slides of \"%1\" have changed. Select the slides again.").arg(song->title);
            const QJsonObject was = slideOverrideAsShown(g->slideOverride(place->second));
            QJsonObject next = was;
            if (const QString why = edit(next); !why.isEmpty())
                return why;
            if (next == was)
                continue;
            g->fitSlideOverrides();
            g->slideOverrides[place->second] = next;
            changed = true;
        }
        if (changed)
            edited << *song;
    }
    if (edited.isEmpty())
        return {};
    if (const SongStore::Result r = m_store->saveSlideOverrides(edited); !r.ok) {
        qCWarning(lcLibrary).noquote() << "slides of" << edited.size() << "songs weren't changed:" << r.error;
        return r.busy ? QStringLiteral("The library is in use by another program. Try again soon.") : r.error;
    }
    QList<QUuid> ids;
    for (const Song &song : std::as_const(edited))
        ids << song.id;
    overridesSaved(edited);
    emit slidesEdited(ids);
    return {};
}

QString SongLibrary::setSlidesTemplate(const QVariantMap &slides, const QString &templateId)
{
    const QUuid id = QUuid::fromString(templateId);
    if (!templateId.isEmpty() && (id.isNull() || !templates().contains(id)))
        return QStringLiteral("That theme is no longer in the library.");
    // Unlike SongEditor::editSlides, this checks no rules between properties. None of these four edits
    // changes a region's properties, so none can break one.
    return editSlides(slides, [&id](QJsonObject &o) {
        overrides::setTemplate(o, id);
        return QString();
    });
}

QString SongLibrary::setSlidesEnabled(const QVariantMap &slides, bool enabled)
{
    return editSlides(slides, [enabled](QJsonObject &o) {
        overrides::setSlideEnabled(o, enabled);
        return QString();
    });
}

QString SongLibrary::setSlidesTransition(const QVariantMap &slides, const QVariantMap &change)
{
    const QJsonObject json = QJsonObject::fromVariantMap(change);
    return editSlides(slides, [&json](QJsonObject &o) { return overrides::setTransition(o, json); });
}

QString SongLibrary::resetSlidesTransition(const QVariantMap &slides)
{
    return editSlides(slides, [](QJsonObject &o) {
        overrides::resetTransition(o);
        return QString();
    });
}

QString SongLibrary::setSlidesBackground(const QVariantMap &slides, const QString &backgroundId)
{
    const std::optional<BackgroundRef> background = parseBackground(backgroundId);
    if (!background)
        return QStringLiteral("That isn't a background.");
    return editSlides(slides, [&background](QJsonObject &o) {
        overrides::setBackground(o, *background);
        return QString();
    });
}

QVariantMap SongLibrary::slideChoices(const QVariantMap &slides) const
{
    QSet<QUuid> templateIds;
    QSet<QString> backgrounds;
    QList<Transition> transitions;
    bool enabled = false, overridden = false;
    const TemplateSet &set = templates();
    for (const auto &[id, keys] : slides.asKeyValueRange()) {
        const std::optional<Song> song = loadSong(QUuid::fromString(id));
        if (!song)
            continue;
        const Template own = chooseTemplate(set, song->defaultTemplate).tmpl;
        for (const QString &key : keys.toStringList()) {
            const auto place = parseSlideKey(key);
            const Group *g = place ? song->group(place->first) : nullptr;
            if (!g)
                continue;
            const QJsonObject o = slideOverrideAsShown(g->slideOverride(place->second));
            templateIds << overrideTemplateId(o);
            backgrounds << overrideBackground(o).toString();
            enabled = enabled || overrides::slideEnabled(o);
            overridden = overridden || overrides::overridesTransition(o);
            transitions << effectiveTransition(chooseSlideTemplate(own, set, overrideTemplateId(o)).transitions.content, {o});
        }
    }
    const QUuid tmpl = templateIds.size() == 1 ? *templateIds.cbegin() : QUuid();
    return {
        {QStringLiteral("templateId"), tmpl.isNull() ? QString() : tmpl.toString(QUuid::WithoutBraces)},
        {QStringLiteral("templateMixed"), templateIds.size() > 1},
        {QStringLiteral("enabled"), enabled},
        {QStringLiteral("backgroundId"), backgrounds.size() == 1 ? *backgrounds.cbegin() : QString()},
        {QStringLiteral("transition"), transitions.isEmpty() ? QVariantMap() : transitionToJson(transitions.first()).toVariantMap()},
        {QStringLiteral("transitionOverridden"), overridden},
        {QStringLiteral("transitionMixed"), std::any_of(transitions.cbegin(), transitions.cend(), [&](const Transition &t) {
             return t != transitions.first();
         })},
    };
}

void SongLibrary::setReport(const QString &report)
{
    m_report = report;
    qCInfo(lcLibrary).noquote() << report;
    emit reportChanged();
}
