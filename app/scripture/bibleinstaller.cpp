#include "scripture/bibleinstaller.h"

#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/translationstore.h"

#include <QFileInfo>
#include <QLocale>
#include <QQmlEngine>

#include <utility>

using namespace visualis;

BibleInstaller::BibleInstaller(SongLibrary *songs, BibleLibrary *bibles, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_bibles(bibles)
{
    if (!m_songs)
        return;
    // The job applies only to the library it started in.
    connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
        if (m_status == Status::Idle)
            return;
        stop();
        setState(Status::Idle, tr("Nothing was changed, because another library was opened."), true);
    });
}

// Quitting stops the job and waits for it, as LibraryWorker describes. The next install replaces
// the file it was writing.
BibleInstaller::~BibleInstaller() = default;

BibleInstaller *BibleInstaller::create(QQmlEngine *qml, QJSEngine *)
{
    return new BibleInstaller(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                              qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"));
}

void BibleInstaller::start(Status status, LibraryWorker::Job job, std::function<void(bool stopped)> done)
{
    stop();
    if (m_worker)
        m_next = [this, job = std::move(job), done = std::move(done)] { launch(job, done); };
    else
        launch(std::move(job), std::move(done));
    setState(status);
}

void BibleInstaller::launch(LibraryWorker::Job job, std::function<void(bool stopped)> done)
{
    m_worker = std::make_unique<LibraryWorker>(std::move(job), m_before);
    connect(m_worker.get(), &LibraryWorker::finished, this, [this, done = std::move(done)] {
        const bool stopped = m_worker->stopping();
        m_worker.reset();   // the job has returned: no wait
        done(stopped);
        if (m_next)
            std::exchange(m_next, {})();
    });
}

void BibleInstaller::stop()
{
    m_next = {};
    if (m_worker)
        m_worker->stop();
}

void BibleInstaller::setState(Status status, const QString &report, bool failed)
{
    m_status = status;
    m_report = report;
    m_failed = failed;
    if (status == Status::Idle)
        m_file.reset();
    emit changed();
}

bool BibleInstaller::read(const QUrl &file)
{
    const bool busy = m_status == Status::Installing || m_status == Status::Removing;
    if (busy || !file.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    m_file.reset();
    m_fileName = QFileInfo(file.toLocalFile()).fileName();
    const auto result = std::make_shared<BibleFile>();
    start(Status::Reading,
          [result, path = file.toLocalFile()](const std::atomic_bool &stop) { *result = readBibleFile(path, &stop); },
          [this, result](bool stopped) {
              if (stopped)
                  return;
              if (!result->ok()) {
                  setState(Status::Idle, result->error, true);
                  return;
              }
              m_file = result;
              setState(Status::Ready);
          });
    return true;
}

QString BibleInstaller::found() const
{
    if (!m_file)
        return {};
    return tr("%1 of the Bible's 66 books, %2")
        .arg(m_file->books)
        .arg(m_file->verses == 1 ? tr("1 verse") : tr("%1 verses").arg(QLocale().toString(m_file->verses)));
}

BundledTranslation BibleInstaller::translation(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                               const QString &attribution) const
{
    // The same letters can be typed as different characters: "é", or "e" and an accent.
    const QString typed = abbrev.trimmed().normalized(QString::NormalizationForm_C);
    return {typed, name.simplified(), licenseBasis, typed, attribution.simplified(),
            m_file ? m_file->source : QString()};
}

// This runs on every keystroke, so it reads BibleLibrary's list. commit() checks the library itself.
QString BibleInstaller::problem(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                const QString &attribution) const
{
    return installProblem(m_bibles ? m_bibles->registered() : QList<BibleTranslation>(),
                          translation(abbrev, name, licenseBasis, attribution));
}

QString BibleInstaller::replaces(const QString &abbrev) const
{
    const auto found = findTranslation(m_bibles ? m_bibles->registered() : QList<BibleTranslation>(),
                                       translation(abbrev, {}, {}, {}).abbrev);
    return found && found->installed() ? found->name : QString();
}

bool BibleInstaller::install(const QString &abbrev, const QString &name, const QString &licenseBasis,
                             const QString &attribution)
{
    if (m_status != Status::Ready || !problem(abbrev, name, licenseBasis, attribution).isEmpty())
        return false;
    const BundledTranslation t = translation(abbrev, name, licenseBasis, attribution);
    change(Status::Installing, t.abbrev, tr("%1 is installed.").arg(t.abbrev), Status::Ready,
           [t, file = m_file](const QString &path, const std::atomic_bool &stop) {
               return StagedBibles::withTranslation(path, t, file->text, &stop);
           });
    return true;
}

QVariant BibleInstaller::usedBy(const QString &abbrev) const
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    const std::optional<QStringList> services = library ? TranslationStore(*library).usedBy(abbrev) : std::nullopt;
    return services ? QVariant(*services) : QVariant();
}

bool BibleInstaller::remove(const QString &abbrev)
{
    if (m_status != Status::Idle || !m_songs || !m_songs->library())
        return false;
    change(Status::Removing, abbrev, tr("%1 was removed.").arg(abbrev), Status::Idle,
           [abbrev](const QString &path, const std::atomic_bool &stop) { return StagedBibles::without(path, abbrev, &stop); });
    return true;
}

void BibleInstaller::change(Status status, const QString &abbrev, const QString &success, Status afterFailure, const Stage &stage)
{
    const auto staged = std::make_shared<std::unique_ptr<StagedBibles>>();
    start(status,
          [staged, stage, path = installedBiblesPath(m_songs->folder())](const std::atomic_bool &stop) {
              *staged = stage(path, stop);
          },
          [this, staged, abbrev, success, afterFailure](bool stopped) {
              // Its files are removed now, before the next job uses the same names.
              const std::unique_ptr<StagedBibles> ready = std::move(*staged);
              if (stopped)
                  return;
              const TranslationStore::Result result = ready->commit(*m_songs->library());
              if (!result.ok) {
                  setState(afterFailure, result.error + (result.busy ? tr(" Try again in a moment.") : QString()), true);
                  return;
              }
              if (m_bibles)
                  m_bibles->installedChanged(abbrev);
              setState(Status::Idle, success);
          });
}

void BibleInstaller::cancel()
{
    if (m_status == Status::Removing || (m_status == Status::Idle && !m_failed))
        return;
    stop();
    setState(Status::Idle, m_status == Status::Installing ? tr("The install was cancelled. Nothing was changed.") : QString());
}
