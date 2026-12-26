#include "scripture/bibleinstaller.h"

#include "library/library.h"
#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/installedbibles.h"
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
    // The job is for the library it started in.
    connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
        if (m_status == Status::Idle)
            return;
        m_next.clear();
        if (m_worker)
            m_worker->stop();
        end(Status::Idle, tr("Nothing was changed, because another library was opened."), true);
    });
}

// Quitting stops the job and waits for it, as LibraryWorker describes. The file it was writing is
// replaced by the next install.
BibleInstaller::~BibleInstaller() = default;

BibleInstaller *BibleInstaller::create(QQmlEngine *qml, QJSEngine *)
{
    return new BibleInstaller(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                              qml->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary"));
}

void BibleInstaller::start(Status status, LibraryWorker::Job job, std::function<void()> done)
{
    m_worker = std::make_unique<LibraryWorker>(std::move(job), m_before);
    connect(m_worker.get(), &LibraryWorker::finished, this, [this, done = std::move(done)] {
        const bool stopped = m_worker->stopping();
        m_worker.reset();   // the job has returned: no wait
        if (!stopped)
            done();
        else if (!m_next.isEmpty())
            startReading(std::exchange(m_next, {}));
    });
    end(status, {}, false);
}

void BibleInstaller::end(Status status, const QString &report, bool failed)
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
    if (m_worker) {   // cancelled, or reading another file
        m_worker->stop();
        m_next = file;
        end(Status::Reading, {}, false);
    } else {
        startReading(file);
    }
    return true;
}

void BibleInstaller::startReading(const QUrl &file)
{
    const auto result = std::make_shared<BibleFile>();
    start(Status::Reading,
          [result, path = file.toLocalFile()](const std::atomic_bool &stop) { *result = readBibleFile(path, &stop); },
          [this, result] {
              if (!result->ok()) {
                  end(Status::Idle, result->error, true);
                  return;
              }
              m_file = result;
              end(Status::Ready, {}, false);
          });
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
    return {abbrev.trimmed(), name.simplified(), licenseBasis, abbrev.trimmed(), attribution.simplified(),
            m_file ? m_file->source : QString()};
}

QString BibleInstaller::problem(const QString &abbrev, const QString &name, const QString &licenseBasis,
                                const QString &attribution) const
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return tr("The library isn't open.");
    return installProblem(TranslationStore(*library).list(), translation(abbrev, name, licenseBasis, attribution));
}

QString BibleInstaller::replaces(const QString &abbrev) const
{
    const QVariantList all = m_bibles ? m_bibles->translations() : QVariantList();
    for (const QVariant &v : all) {
        const QVariantMap t = v.toMap();
        if (t.value("installed").toBool() && t.value("abbrev").toString().compare(abbrev.trimmed(), Qt::CaseInsensitive) == 0)
            return t.value("name").toString();
    }
    return {};
}

bool BibleInstaller::install(const QString &abbrev, const QString &name, const QString &licenseBasis,
                             const QString &attribution)
{
    if (m_status != Status::Ready || !problem(abbrev, name, licenseBasis, attribution).isEmpty())
        return false;
    const auto staged = std::make_shared<std::unique_ptr<StagedBibles>>();
    const BundledTranslation t = translation(abbrev, name, licenseBasis, attribution);
    start(Status::Installing,
          [staged, t, file = m_file, path = installedBiblesPath(m_songs->folder())](const std::atomic_bool &stop) {
              *staged = StagedBibles::withTranslation(path, t, file->text, &stop);
          },
          [this, staged, t] { commit(**staged, tr("%1 is installed.").arg(t.abbrev), Status::Ready); });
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
    if (m_worker) {   // a cancelled job that hasn't ended yet
        end(Status::Idle, tr("%1 wasn't removed. Try again in a moment.").arg(abbrev), true);
        return false;
    }
    const auto staged = std::make_shared<std::unique_ptr<StagedBibles>>();
    start(Status::Removing,
          [staged, abbrev, path = installedBiblesPath(m_songs->folder())](const std::atomic_bool &stop) {
              *staged = StagedBibles::without(path, abbrev, &stop);
          },
          [this, staged, abbrev] { commit(**staged, tr("%1 was removed.").arg(abbrev), Status::Idle); });
    return true;
}

void BibleInstaller::commit(StagedBibles &staged, const QString &success, Status afterFailure)
{
    const TranslationStore::Result result = staged.commit(*m_songs->library());
    if (!result.ok) {
        end(afterFailure, result.error + (result.busy ? tr(" Try again in a moment.") : QString()), true);
        return;
    }
    if (m_bibles)
        m_bibles->installedChanged();
    end(Status::Idle, success, false);
}

void BibleInstaller::cancel()
{
    if (m_status == Status::Removing || (m_status == Status::Idle && !m_failed))
        return;
    m_next.clear();
    if (m_worker)
        m_worker->stop();
    end(Status::Idle, m_status == Status::Installing ? tr("The install was cancelled. Nothing was changed.") : QString(),
        false);
}
