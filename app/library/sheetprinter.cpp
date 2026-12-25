#include "library/sheetprinter.h"

#include "library/libraryfiles.h"
#include "library/servicelist.h"
#include "library/sheetpdf.h"
#include "library/songlibrary.h"
#include "print/printsheet.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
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

// Returns a path in `folder` for a new PDF named after `title`.
QString newPdfPath(const QDir &folder, const QString &title)
{
    return folder.filePath(freeFileName(fileNameStem(title), QStringLiteral(".pdf"),
                                        [&folder](const QString &name) { return folder.exists(name); }));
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

std::optional<PrintSheet> SheetPrinter::sheetFor(Kind kind, const QUuid &id, bool withWords, QString *problem) const
{
    if (kind == Kind::Service) {
        if (const auto rendered = m_services->renderedService(id))
            return servicePrintSheet(rendered->service, rendered->items, rendered->media, withWords);
        *problem = tr("The service isn't in the library any more.");
        return std::nullopt;
    }
    const std::optional<Song> song = m_songs->loadSong(id);
    if (!song) {
        *problem = tr("The song isn't in the library any more.");
        return std::nullopt;
    }
    const LiveItem live = liveSong(*song, {}, m_songs->templates(), m_songs->ccliLicense());
    if (!live.error.isEmpty()) {   // over the size limits, so it has no slides
        *problem = tr("The song can't be printed: %1").arg(live.error);
        return std::nullopt;
    }
    return songPrintSheet(live, m_songs->templates());
}

bool SheetPrinter::print(Kind kind, const QString &id, bool withWords)
{
    if (running())
        return false;
    if (!m_songs->library()) {
        set(Status::Failed, tr("The library isn't open."));
        return false;
    }
    const QHash<QUuid, QString> unsaved = m_songs->unsavedEdits();   // first, because it can save typing
    QString problem;
    const std::optional<PrintSheet> sheet = sheetFor(kind, QUuid::fromString(id), withWords, &problem);
    if (!sheet) {
        set(Status::Failed, problem);
        return false;
    }
    m_notInPdf = sheet->problems;
    for (const QUuid &song : sheet->songs) {
        if (unsaved.contains(song))
            m_notInPdf << tr("%1: the newest typing isn't saved yet").arg(unsaved.value(song));
    }
    m_notInPdf.removeDuplicates();   // a service can have the same song twice
    start(*sheet);
    return true;
}

void SheetPrinter::reset()
{
    if (m_worker)
        m_worker->stop();   // finish() makes it Idle
    set(m_worker ? Status::Running : Status::Idle);
}

void SheetPrinter::set(Status status, const QString &report)
{
    m_status = status;
    m_report = report;
    emit changed();
}

void SheetPrinter::start(const PrintSheet &sheet)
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
    set(Status::Running);
}

void SheetPrinter::finish(const QString &path, const QString &error)
{
    const bool stopped = m_worker->stopping();
    m_worker.reset();   // the job has returned: no wait
    if (stopped) {
        QFile::remove(path);   // the operator cancelled just after it was written
        set(Status::Idle);
        return;
    }
    if (!error.isEmpty()) {
        set(Status::Failed, tr("The PDF couldn't be made: %1").arg(error));
        return;
    }
    QStringList report;
    const bool opened = m_open(path);
    if (!opened)
        report << tr("No app opened the PDF. It's at %1").arg(QDir::toNativeSeparators(path));
    if (!m_notInPdf.isEmpty())
        report << tr("Some things aren't in the PDF:") << m_notInPdf;
    set(opened ? Status::Done : Status::Failed, report.join(u'\n'));
}
