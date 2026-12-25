#include "library/sheetprinter.h"

#include "library/libraryfiles.h"
#include "library/servicelist.h"
#include "library/sheetpdf.h"
#include "library/songlibrary.h"
#include "print/printsheet.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QStandardPaths>
#include <QUrl>

using namespace visualis;

namespace {

void removeOldPdfs(const QDir &folder)
{
    const QDateTime dayAgo = QDateTime::currentDateTime().addDays(-1);
    for (const QFileInfo &file : folder.entryInfoList(QDir::Files | QDir::Hidden)) {
        if (file.lastModified() < dayAgo)
            QFile::remove(file.filePath());
    }
}

// A path in `folder` for a new PDF named after `title`.
QString newPdfPath(const QDir &folder, const QString &title)
{
    const QString stem = fileNameStem(title);
    QString path = folder.filePath(stem + QStringLiteral(".pdf"));
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = folder.filePath(QStringLiteral("%1 (%2).pdf").arg(stem).arg(n));
    return path;
}

} // namespace

SheetPrinter::SheetPrinter(SongLibrary *songs, ServiceList *services, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_services(services)
    , m_folder(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/print"))
    , m_open([](const QString &path) { return QDesktopServices::openUrl(QUrl::fromLocalFile(path)); })
{
}

SheetPrinter::~SheetPrinter() = default;

SheetPrinter *SheetPrinter::create(QQmlEngine *qml, QJSEngine *)
{
    return new SheetPrinter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                            qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"));
}

bool SheetPrinter::printService(const QString &id, bool withWords)
{
    if (running())
        return false;
    if (!m_songs->library())
        return fail(tr("The library isn't open."));
    const QHash<QUuid, QString> unsaved = m_songs->unsavedEdits();   // first, because it can save typing
    const std::optional<ServiceList::RenderedService> rendered = m_services->renderedService(QUuid::fromString(id));
    if (!rendered)
        return fail(tr("The service isn't in the library any more."));
    QStringList behind;
    for (const ServiceItem &item : rendered->service.items) {
        if (item.kind == ServiceItem::Kind::Song && unsaved.contains(item.ref))
            behind << unsaved.value(item.ref);
    }
    behind.removeDuplicates();
    start(servicePrintSheet(rendered->service, rendered->items, rendered->media, withWords), behind);
    return true;
}

bool SheetPrinter::printSong(const QString &id)
{
    if (running())
        return false;
    if (!m_songs->library())
        return fail(tr("The library isn't open."));
    const QUuid songId = QUuid::fromString(id);
    const QHash<QUuid, QString> unsaved = m_songs->unsavedEdits();   // first, because it can save typing
    const std::optional<Song> song = m_songs->loadSong(songId);
    if (!song)
        return fail(tr("The song isn't in the library any more."));
    const LiveItem live = liveSong(*song, {}, m_songs->templates(), m_songs->ccliLicense());
    if (!live.error.isEmpty())   // over the size limits, so it has no slides
        return fail(live.error);
    start(songPrintSheet(live), unsaved.contains(songId) ? QStringList{unsaved.value(songId)} : QStringList());
    return true;
}

void SheetPrinter::reset()
{
    if (m_worker)
        m_worker->stop();
    m_problem.clear();
    m_note.clear();
    emit changed();
}

bool SheetPrinter::fail(const QString &problem)
{
    m_problem = problem;
    m_note.clear();
    emit changed();
    return false;
}

void SheetPrinter::start(const PrintSheet &sheet, const QStringList &unsaved)
{
    struct Result {
        QString path;
        QString error;
    };
    auto result = std::make_shared<Result>();
    m_worker = std::make_unique<LibraryWorker>(
        [result, sheet, folder = QDir(m_folder), paper = paperFor(QLocale::system().measurementSystem()),
         font = QGuiApplication::font()](const std::atomic_bool &stop) {
            folder.mkpath(QStringLiteral("."));   // the write reports a folder that isn't there
            removeOldPdfs(folder);
            result->path = newPdfPath(folder, sheet.title);
            result->error = writeSheetPdf(sheet, result->path, paper, font, stop);
        },
        m_beforePrint);
    connect(m_worker.get(), &LibraryWorker::finished, this, [this, result] { finish(result->path, result->error); });
    m_problem.clear();
    m_note = unsaved.isEmpty() ? QString()
                               : tr("The PDF doesn't have the newest typing in %1, because it isn't saved yet.")
                                     .arg(unsaved.join(QStringLiteral(", ")));
    emit changed();
}

void SheetPrinter::finish(const QString &path, const QString &error)
{
    const bool stopped = m_worker->stopping();
    m_worker.reset();   // the job has returned: no wait
    if (stopped) {
        QFile::remove(path);   // the operator cancelled just after it was written
    } else if (!error.isEmpty()) {
        m_problem = tr("The PDF couldn't be made: %1").arg(error);
    } else if (!m_open(path)) {
        m_problem = tr("No app opened the PDF. It's at %1").arg(QDir::toNativeSeparators(path));
    } else {
        emit changed();
        emit opened(path);
        return;
    }
    emit changed();
}
