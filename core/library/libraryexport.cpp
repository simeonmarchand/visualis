#include "library/libraryexport.h"
#include "library/library.h"
#include "library/libraryfiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>

namespace visualis {

namespace {

const QString kPartialSuffix = QStringLiteral(".partial");
const QString kManifestFile = QStringLiteral("library.visualis-export.json");
const QString kMediaListFile = QStringLiteral("media.json");
const QString kMediaFolder = QStringLiteral("media");
constexpr int kFormatVersion = 1;

QString idText(const QUuid &id)
{
    return id.toString(QUuid::WithoutBraces);
}

QString timeText(const QDateTime &time)
{
    return time.isValid() ? time.toUTC().toString(Qt::ISODateWithMs) : QString();
}

// Writes one folder of an export: each file named after its item's title, and a title used twice
// gets " (2)", as exportSongs does.
class FolderWriter
{
public:
    FolderWriter(const QString &folder, const QString &suffix) : m_folder(folder), m_suffix(suffix) {}

    // Empty when written; otherwise why not.
    QString write(const QString &title, const QByteArray &json)
    {
        if (!QDir().mkpath(m_folder))
            return QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(m_folder));
        const QString stem = fileNameStem(title);
        QString name = stem + m_suffix;
        for (int n = 2; m_used.contains(name.toLower()); ++n)
            name = stem + QStringLiteral(" (%1)").arg(n) + m_suffix;
        m_used.insert(name.toLower());
        QSaveFile f(QDir(m_folder).filePath(name));   // written whole or not at all
        if (!f.open(QIODevice::WriteOnly) || f.write(json) < 0 || !f.commit())
            return f.errorString();
        return {};
    }

private:
    QString m_folder;
    QString m_suffix;
    QSet<QString> m_used;
};

QByteArray presentationToJson(const Presentation &p)
{
    QJsonArray slides;
    for (const PresentationSlide &s : p.slides) {
        slides.append(QJsonObject{{"hash", s.contentHash}, {"file", s.file}, {"width", s.size.width()},
                                  {"height", s.size.height()}, {"notes", s.notes}});
    }
    const QJsonObject o{{"format", "visualis-presentation"}, {"version", kFormatVersion},
                        {"id", idText(p.id)},              {"title", p.title},
                        {"sourcePath", p.sourcePath},      {"slides", slides},
                        {"created", timeText(p.created)},  {"updated", timeText(p.updated)}};
    return QJsonDocument(o).toJson();
}

QJsonObject mediaAssetToJson(const MediaAsset &a)
{
    return QJsonObject{{"id", idText(a.id)},
                       {"hash", a.contentHash},
                       {"file", a.file},
                       {"originalName", a.originalName},
                       {"kind", kindName(a.kind)},
                       {"width", a.width},
                       {"height", a.height},
                       {"durationMs", a.durationMs},
                       {"frameRate", a.frameRate},
                       {"codec", a.codec},
                       {"endAction", atEndName(a.atEnd)},
                       {"created", timeText(a.created)}};
}

} // namespace

LibraryExportResult exportLibrary(const QString &databasePath, const QString &mediaFolder,
                                  const QString &parentFolder, const QDateTime &now, const std::atomic_bool *stop)
{
    LibraryExportResult result;
    // Never create the chosen folder. If its drive is unplugged, creating the path would put the
    // export on the Mac's own disk.
    if (!QFileInfo(parentFolder).isDir()) {
        result.error = QStringLiteral("the folder %1 isn't there. If it's on a drive, plug the drive in.")
                           .arg(QDir::toNativeSeparators(parentFolder));
        return result;
    }
    const QDir parent(parentFolder);
    const QString stamp =
        QStringLiteral("Visualis Library ") + now.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    QString name = stamp;
    for (int n = 2; QFileInfo::exists(parent.filePath(name)) || QFileInfo::exists(parent.filePath(name + kPartialSuffix)); ++n)
        name = stamp + QStringLiteral(" %1").arg(n);
    const QString partial = parent.filePath(name + kPartialSuffix);
    if (!QDir().mkpath(partial)) {
        result.error = QStringLiteral("couldn't create %1").arg(QDir::toNativeSeparators(partial));
        return result;
    }
    QDir out(partial);
    // No early return leaves part of this export behind.
    auto fail = [&](const QString &error) {
        out.removeRecursively();
        result.error = error;
        return result;
    };
    auto stopped = [&] { return stop && *stop; };
    auto cancel = [&] {
        out.removeRecursively();
        result.cancelled = true;
        return result;
    };
    if (stopped())
        return cancel();

    // The export reads a snapshot, so it sees one moment of the library while the operator keeps
    // editing. The snapshot isn't part of the export.
    QTemporaryDir snapshotFolder;
    if (!snapshotFolder.isValid())
        return fail(QStringLiteral("couldn't make a folder for a copy of the library: %1").arg(snapshotFolder.errorString()));
    const DatabaseCopy copy = copyDatabase(databasePath, Library::databasePath(snapshotFolder.path()));
    if (!copy.error.isEmpty())
        return fail(copy.error);
    Library::OpenResult opened = Library::open(snapshotFolder.path());
    if (!opened.library)
        return fail(QStringLiteral("couldn't read the copy of the library: %1").arg(opened.message));
    Library &library = *opened.library;
    if (stopped())
        return cancel();

    SongStore songs(library);
    const SongExportReport songReport = exportSongs(songs, out.filePath(QStringLiteral("songs")));
    result.songs = int(songReport.written.size());
    for (const auto &[title, error] : songReport.failed)
        result.problems << QStringLiteral("Song \"%1\": %2").arg(title, error);

    ServiceStore services(library);
    FolderWriter serviceFiles(out.filePath(QStringLiteral("services")), QStringLiteral(".visualis-service.json"));
    for (const ServiceSummary &summary : services.list()) {
        const std::optional<Service> service = services.load(summary.id);
        const QString title = summary.date.isValid()
                                  ? summary.date.toString(Qt::ISODate) + u' ' + summary.title : summary.title;
        const QString error = service ? serviceFiles.write(title, serviceToJson(*service))
                                      : QStringLiteral("couldn't be read from the library");
        if (error.isEmpty())
            ++result.services;
        else
            result.problems << QStringLiteral("Service \"%1\": %2").arg(title, error);
    }

    TemplateStore templates(library);
    FolderWriter templateFiles(out.filePath(QStringLiteral("templates")), QStringLiteral(".visualis-template.json"));
    for (const TemplateSummary &summary : templates.list()) {
        if (summary.builtIn)
            continue;
        const std::optional<Template> tmpl = templates.load(summary.id);
        const QString error = tmpl ? templateFiles.write(summary.name, templateToJson(*tmpl))
                                   : QStringLiteral("couldn't be read from the library");
        if (error.isEmpty())
            ++result.templates;
        else
            result.problems << QStringLiteral("Template \"%1\": %2").arg(summary.name, error);
    }
    if (stopped())
        return cancel();

    // The media files to copy, each once, with whose they are for the report.
    QList<MediaFile> media;
    QHash<QString, QString> owner;
    qint64 needed = 0;
    auto needFile = [&](const QString &file, const QString &whose) {
        if (owner.contains(file))
            return;
        const QFileInfo info(QDir(mediaFolder).filePath(file));
        if (file.isEmpty() || !info.isFile()) {
            result.problems << QStringLiteral("%1: its file is missing from the media folder").arg(whose);
            return;
        }
        owner.insert(file, whose);
        media << MediaFile{file, info.size()};
        needed += info.size();
    };

    PresentationStore presentations(library);
    FolderWriter presentationFiles(out.filePath(QStringLiteral("presentations")),
                                   QStringLiteral(".visualis-presentation.json"));
    for (const PresentationStore::Summary &summary : presentations.list()) {
        const std::optional<Presentation> p = presentations.load(summary.id);
        const QString error = p ? presentationFiles.write(summary.title, presentationToJson(*p))
                                : QStringLiteral("couldn't be read from the library");
        if (!error.isEmpty()) {
            result.problems << QStringLiteral("Presentation \"%1\": %2").arg(summary.title, error);
            continue;
        }
        ++result.presentations;
        for (int i = 0; i < p->slides.size(); ++i)
            needFile(p->slides[i].file, QStringLiteral("Presentation \"%1\", slide %2").arg(p->title).arg(i + 1));
    }

    QJsonArray assets;
    for (const MediaAsset &asset : MediaStore(library).list()) {
        assets.append(mediaAssetToJson(asset));
        needFile(asset.file, QStringLiteral("Media \"%1\"").arg(asset.originalName));
    }
    result.media = int(assets.size());
    const QJsonObject mediaList{{"format", "visualis-media"}, {"version", kFormatVersion}, {"assets", assets}};
    if (!writeSynced(out.filePath(kMediaListFile), QJsonDocument(mediaList).toJson()))
        return fail(QStringLiteral("couldn't write the list of media"));
    if (stopped())
        return cancel();

    if (const QString full = roomError(needed, parentFolder); !full.isEmpty())
        return fail(full);
    const QString mediaOut = out.filePath(kMediaFolder);
    const MediaCopy copied = copyMedia(media, mediaFolder, mediaOut, true, stop,
                                       [&](const MediaFile &m, const QString &error) {
                                           result.problems << QStringLiteral("%1: %2").arg(owner.value(m.file), error);
                                           return true;
                                       });
    if (copied.cancelled)
        return cancel();
    QDir(mediaOut).rmdir(QStringLiteral(".partial"));   // where copyMedia stages each file

    const QJsonObject manifest{
        {"format", "visualis-library-export"},
        {"version", kFormatVersion},
        {"created", now.toUTC().toString(Qt::ISODate)},
        {"schemaVersion", copy.schemaVersion},
        {"counts", QJsonObject{{"songs", result.songs},
                               {"services", result.services},
                               {"templates", result.templates},
                               {"presentations", result.presentations},
                               {"media", result.media}}},
    };
    if (!writeSynced(out.filePath(kManifestFile), QJsonDocument(manifest).toJson()))
        return fail(QStringLiteral("couldn't write the export's summary file"));
    syncFolder(partial);
    const QString final = parent.filePath(name);
    if (!QDir().rename(partial, final))
        return fail(QStringLiteral("couldn't finish the export in %1").arg(QDir::toNativeSeparators(final)));
    syncFolder(parentFolder);
    result.folder = final;
    return result;
}

} // namespace visualis
