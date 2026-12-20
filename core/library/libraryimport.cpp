#include "library/libraryimport.h"
#include "library/library.h"
#include "library/libraryexport.h"
#include "library/libraryfiles.h"
#include "media/mediafiles.h"
#include "media/mediajson.h"
#include "media/mediastore.h"
#include "presentation/presentationjson.h"
#include "presentation/presentationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace visualis {

namespace {

using namespace exportfiles;

// Each file is a few KB, or a few hundred KB for a long deck's notes or a big media list. Anything
// far bigger isn't one, and isn't read into memory.
constexpr qint64 kMaxItemBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxMediaListBytes = 64 * 1024 * 1024;

struct FileRead {
    QByteArray bytes;
    QString error;   // empty when read
};

FileRead readFile(const QString &path, qint64 maxBytes)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {{}, f.errorString()};
    QByteArray bytes = f.read(maxBytes + 1);   // bounded, in case it grew since it was listed
    if (bytes.size() > maxBytes)
        return {{}, QStringLiteral("it's too large")};
    return {std::move(bytes), {}};
}

QFileInfoList itemFiles(const QString &folder, const QString &suffix)
{
    return QDir(folder).entryInfoList({u'*' + suffix}, QDir::Files, QDir::Name | QDir::IgnoreCase);
}

// Reads each file in `folder` ending in `suffix` with `parse`, which returns the item or sets the
// error. A file that can't be read is reported in `problems` as "<kind> file <name>: <why>".
template <typename Item, typename Parse>
QList<Item> readItems(const QString &folder, const QString &suffix, const QString &kind, QStringList &problems,
                      QStringList &warnings, Parse parse)
{
    QList<Item> items;
    for (const QFileInfo &file : itemFiles(folder, suffix)) {
        const FileRead read = readFile(file.absoluteFilePath(), kMaxItemBytes);
        QString error = read.error;
        QStringList itemWarnings;
        std::optional<Item> item = error.isEmpty() ? parse(read.bytes, error, itemWarnings) : std::nullopt;
        for (const QString &w : std::as_const(itemWarnings))
            warnings << QStringLiteral("%1 file %2: %3").arg(kind, file.fileName(), w);
        if (!item) {
            problems << QStringLiteral("%1 file %2: %3").arg(kind, file.fileName(), error);
            continue;
        }
        items << std::move(*item);
    }
    return items;
}

// Why a transaction didn't open, for the report.
QString notOpened(const Library::Transaction &tx)
{
    return tx.busy() ? QStringLiteral("The library is in use by another program.") : tx.error();
}

// Why `folder` isn't an export this version can import, or empty when it is.
QString manifestError(const QString &folder)
{
    const QString path = QDir(folder).filePath(kManifest);
    if (!QFileInfo(path).isFile())
        return QStringLiteral("%1 isn't a finished library export: it has no %2. Choose the folder that "
                              "Export Library made, or export the library again.")
            .arg(QDir::toNativeSeparators(folder), kManifest);
    const FileRead read = readFile(path, kMaxItemBytes);
    const QJsonObject manifest = QJsonDocument::fromJson(read.bytes).object();
    if (manifest.value(u"format").toString() != QLatin1String(kFormat))
        return QStringLiteral("%1 can't be read as a library export.").arg(kManifest);
    if (manifest.value(u"version").toInt() > kVersion)
        return QStringLiteral("This export was made by a newer version of Visualis. Update Visualis to import it.");
    return {};
}

} // namespace

LibraryExportContents readLibraryExport(const QString &folder, const QString &mediaFolder, const std::atomic_bool *stop,
                                        const MakeThumbnail &thumbnail)
{
    LibraryExportContents out;
    auto stopped = [&] { return stop && *stop; };
    if (out.error = manifestError(folder); !out.error.isEmpty())
        return out;
    const QDir in(folder);

    QList<MediaAsset> assets;
    if (const QString list = in.filePath(kMediaList); QFileInfo(list).isFile()) {
        const FileRead read = readFile(list, kMaxMediaListBytes);
        MediaJsonResult media = read.error.isEmpty() ? mediaAssetsFromJson(read.bytes) : MediaJsonResult{{}, read.error, {}};
        if (!media.error.isEmpty())
            out.problems << QStringLiteral("The list of media, %1: %2. No media was imported.").arg(kMediaList, media.error);
        assets = media.assets;
        for (const QString &w : std::as_const(media.warnings))
            out.problems << QStringLiteral("%1: %2").arg(kMediaList, w);
    }
    out.templates = readItems<Template>(in.filePath(kTemplates), kTemplateSuffix, QStringLiteral("Template"), out.problems,
                                        out.warnings, [](const QByteArray &bytes, QString &error, QStringList &warnings) {
                                            TemplateJsonResult r = templateFromJson(bytes);
                                            error = r.error;
                                            warnings = r.warnings;
                                            return r.tmpl;
                                        });
    for (const QFileInfo &file : songFiles(in.filePath(kSongs)))
        out.songs << readSongFile(file);
    out.presentations = readItems<Presentation>(in.filePath(kPresentations), kPresentationSuffix,
                                                QStringLiteral("Presentation"), out.problems, out.warnings,
                                                [](const QByteArray &bytes, QString &error, QStringList &) {
                                                    PresentationJsonResult r = presentationFromJson(bytes);
                                                    error = r.error;
                                                    return r.presentation;
                                                });
    out.services = readItems<Service>(in.filePath(kServices), kServiceSuffix, QStringLiteral("Service"), out.problems,
                                      out.warnings, [](const QByteArray &bytes, QString &error, QStringList &warnings) {
                                          ServiceJsonResult r = serviceFromJson(bytes);
                                          error = r.error;
                                          warnings = r.warnings;
                                          return r.service;
                                      });
    if (stopped()) {
        out.cancelled = true;
        return out;
    }

    // The files to copy, each once, with the first item that uses it, for the report.
    const QString from = in.filePath(kMediaFolder);
    QList<MediaFile> files;
    QHash<QString, QString> owner;
    qint64 needed = 0;
    auto needFile = [&](const QString &file, const QString &whose) {
        if (owner.contains(file))
            return;
        owner.insert(file, whose);
        // Names are hashes, so a file the library has is the one the export lacks.
        const QFileInfo source(QDir(from).filePath(file));
        const MediaFile m{file, source.isFile() ? source.size() : QFileInfo(QDir(mediaFolder).filePath(file)).size()};
        files << m;
        if (!inPool(mediaFolder, m))
            needed += m.size;
    };
    for (const MediaAsset &a : std::as_const(assets))
        needFile(a.file, QStringLiteral("Media \"%1\"").arg(a.originalName));
    for (const Presentation &p : std::as_const(out.presentations)) {
        for (qsizetype i = 0; i < p.slides.size(); ++i)
            needFile(p.slides[i].file, QStringLiteral("Presentation \"%1\", slide %2").arg(p.title).arg(i + 1));
    }
    if (out.error = roomError(needed, mediaFolder); !out.error.isEmpty())
        return out;
    QSet<QString> failed;
    const MediaCopy copied = copyMedia(files, from, mediaFolder, true, stop,
                                       [&](const MediaFile &m, const QString &error, bool sourceFailed) {
                                           if (!sourceFailed) {
                                               out.error = QStringLiteral("couldn't copy %1 into the library: %2")
                                                               .arg(owner.value(m.file), error);
                                               return false;
                                           }
                                           out.problems << QStringLiteral("%1: %2").arg(owner.value(m.file), error);
                                           failed.insert(m.file);
                                           return true;
                                       });
    if (copied.cancelled) {
        out.cancelled = true;
        return out;
    }
    if (!out.error.isEmpty())
        return out;
    for (const MediaAsset &a : std::as_const(assets)) {
        if (failed.contains(a.file))
            continue;
        out.media << a;
        if (stopped()) {
            out.cancelled = true;
            return out;
        }
        if (thumbnail && !QFileInfo::exists(QDir(mediaFolder).filePath(thumbnailFile(a.contentHash)))) {
            if (const QString warning = thumbnail(a, mediaFolder); !warning.isEmpty())
                out.warnings << QStringLiteral("Media \"%1\": %2").arg(a.originalName, warning);
        }
    }
    return out;
}

struct LibraryImportWriter::State {
    enum class Step { Media, Templates, Songs, Presentations, Services, Done };

    explicit State(Library &library, LibraryExportContents contents)
        : library(library), contents(std::move(contents)), songs(library),
          songWriter(songs, ImportWriter::Duplicates::SkipSameIdWarnSameTitle)
    {
    }

    Library &library;
    LibraryExportContents contents;
    SongStore songs;
    ImportWriter songWriter;
    LibraryImportResult result;
    Step step = Step::Media;
    qsizetype next = 0;   // in the current step's list
    bool cancelled = false;
    QHash<QUuid, QUuid> remap;   // an export's asset id -> the library's asset with the same file

    // References to an export's asset, made to name the library's asset with the same file.
    QUuid remapped(const QUuid &asset) const { return remap.value(asset, asset); }
    BackgroundRef remapped(const BackgroundRef &background) const
    {
        const QUuid asset = remap.value(background.mediaAsset());
        return asset.isNull() ? background : BackgroundRef::media(asset);
    }
    void remapOverrides(QJsonObject &overrides) const
    {
        const BackgroundRef background = overrideBackground(overrides);
        if (const BackgroundRef mapped = remapped(background); mapped != background)
            overrides::setBackground(overrides, mapped);
    }

    void writeMedia(const MediaAsset &asset);
    void writeTemplate(Template tmpl);
    void writeSong(ImportFile file);
    void writePresentation(Presentation presentation);
    void writeService(Service service);
    void finishSongs();
};

void LibraryImportWriter::State::writeMedia(const MediaAsset &asset)
{
    const MediaStore media(library);
    if (media.load(asset.id)) {
        ++result.alreadyThere.media;
        return;
    }
    // The library has this file under another asset: the imported items use that one.
    if (const std::optional<MediaAsset> same = media.findByHash(asset.contentHash)) {
        remap.insert(asset.id, same->id);
        ++result.mediaReused;
        return;
    }
    // Deleting an item that used the same file may have removed it since it was copied.
    if (!QFileInfo(QDir(library.mediaPath()).filePath(asset.file)).isFile()) {
        result.problems << QStringLiteral("Media \"%1\": its file is no longer in the library's media folder")
                               .arg(asset.originalName);
        return;
    }
    if (const MediaStore::Result saved = MediaStore(library).insert(asset); !saved.ok) {
        result.problems << QStringLiteral("Media \"%1\": %2").arg(asset.originalName, saved.error);
        return;
    }
    ++result.imported.media;
}

void LibraryImportWriter::State::writeTemplate(Template tmpl)
{
    if (TemplateStore(library).load(tmpl.id)) {
        ++result.alreadyThere.templates;
        return;
    }
    tmpl.background = remapped(tmpl.background);
    if (const TemplateStore::Result saved = TemplateStore(library).save(tmpl, TemplateStore::Lock::NowOrBusy); !saved.ok) {
        result.problems << QStringLiteral("Template \"%1\": %2").arg(tmpl.name, saved.error);
        return;
    }
    ++result.imported.templates;
}

void LibraryImportWriter::State::writeSong(ImportFile file)
{
    if (file.song && songs.load(file.song->id)) {
        ++result.alreadyThere.songs;
        return;
    }
    if (Song *song = file.song ? &*file.song : nullptr) {
        song->defaultBackground = remapped(song->defaultBackground);
        song->artwork = remapped(song->artwork);
        for (Group &group : song->groups) {
            group.defaultBackground = remapped(group.defaultBackground);
            for (QJsonObject &slide : group.slideOverrides)
                remapOverrides(slide);
        }
    }
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    songWriter.startBatch();
    if (!tx.ok() && file.song) {
        file.song.reset();
        file.error = notOpened(tx);
    }
    songWriter.add(std::move(file));
    if (!tx.ok())
        return;
    if (const QString error = tx.commit(); !error.isEmpty())
        songWriter.batchFailed(error);
}

void LibraryImportWriter::State::finishSongs()
{
    const SongImportReport &report = songWriter.report();
    result.imported.songs = int(report.imported.size());
    for (const auto &[file, why] : report.skipped)
        result.problems << QStringLiteral("Song file %1: %2").arg(file, why);
    for (const auto &[file, why] : report.failed)
        result.problems << QStringLiteral("Song file %1: %2").arg(file, why);
    result.warnings << report.warnings;
}

void LibraryImportWriter::State::writePresentation(Presentation presentation)
{
    if (PresentationStore(library).load(presentation.id)) {
        ++result.alreadyThere.presentations;
        return;
    }
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    QString error = tx.ok() ? PresentationStore(library).write(presentation) : notOpened(tx);
    if (error.isEmpty())
        error = tx.commit();
    if (!error.isEmpty()) {
        result.problems << QStringLiteral("Presentation \"%1\": %2").arg(presentation.title, error);
        return;
    }
    ++result.imported.presentations;
}

void LibraryImportWriter::State::writeService(Service service)
{
    if (ServiceStore(library).load(service.id)) {
        ++result.alreadyThere.services;
        return;
    }
    service.defaultBackground = remapped(service.defaultBackground);
    for (ServiceItem &item : service.items) {
        if (item.kind == ServiceItem::Kind::Media)
            item.ref = remapped(item.ref);
        remapOverrides(item.overrides);
    }
    if (const ServiceStore::Result saved = ServiceStore(library).save(service, Library::Transaction::Lock::NowOrBusy);
        !saved.ok) {
        result.problems << QStringLiteral("Service \"%1\": %2").arg(service.title, saved.error);
        return;
    }
    ++result.imported.services;
}

LibraryImportWriter::LibraryImportWriter(Library &library, LibraryExportContents contents)
    : m_state(std::make_unique<State>(library, std::move(contents)))
{
    LibraryImportResult &r = m_state->result;
    r.error = m_state->contents.error;
    r.cancelled = m_state->contents.cancelled;
    r.problems = m_state->contents.problems;
    r.warnings = m_state->contents.warnings;
    if (!r.ok())
        m_state->step = State::Step::Done;
}

LibraryImportWriter::~LibraryImportWriter() = default;

bool LibraryImportWriter::writeNext()
{
    State &s = *m_state;
    const LibraryExportContents &c = s.contents;
    using Step = State::Step;
    // Moves to the next step once the current list is written.
    auto take = [&](qsizetype size, Step following) {
        if (s.next < size)
            return true;
        if (s.step == Step::Songs)
            s.finishSongs();
        s.step = following;
        s.next = 0;
        return false;
    };
    if (s.cancelled && s.step != Step::Done) {
        if (s.step == Step::Songs)
            s.finishSongs();
        s.step = Step::Done;
        s.result.cancelled = true;
    }
    while (s.step != Step::Done) {
        switch (s.step) {
        case Step::Media:
            if (take(c.media.size(), Step::Templates))
                return s.writeMedia(c.media[s.next++]), true;
            break;
        case Step::Templates:
            if (take(c.templates.size(), Step::Songs))
                return s.writeTemplate(c.templates[s.next++]), true;
            break;
        case Step::Songs:
            if (take(c.songs.size(), Step::Presentations))
                return s.writeSong(c.songs[s.next++]), true;
            break;
        case Step::Presentations:
            if (take(c.presentations.size(), Step::Services))
                return s.writePresentation(c.presentations[s.next++]), true;
            break;
        case Step::Services:
            if (take(c.services.size(), Step::Done))
                return s.writeService(c.services[s.next++]), true;
            break;
        case Step::Done:
            break;
        }
    }
    return false;
}

void LibraryImportWriter::cancel()
{
    m_state->cancelled = true;
}

LibraryImportResult LibraryImportWriter::result() const
{
    return m_state->result;
}

LibraryImportResult importLibrary(const QString &folder, Library &library, const std::atomic_bool *stop)
{
    LibraryImportWriter writer(library, readLibraryExport(folder, library.mediaPath(), stop));
    while (writer.writeNext()) {
    }
    return writer.result();
}

} // namespace visualis
