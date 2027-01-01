#include "scripture/apibiblestore.h"

#include "pco/poolcall.h"

#include <QLoggingCategory>

#include <chrono>
#include <utility>

using namespace visualis;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(lcApiBibleStore, "visualis.bible.store")

namespace {

constexpr int kFirstReads = 4;   // before the store opens without the text in the file
constexpr int kLastTries = 3;   // each can wait a second for another program's lock, and quitting waits for them

// Writes a file for the last time. Nothing retries this write if it fails.
void writeLast(const QString &path, const FetchedChapters &chapters, int tries = kLastTries)
{
    QString error;
    for (int i = 0; i < tries; ++i) {
        error = writeApiBibles(path, chapters, QDateTime::currentDateTimeUtc());
        if (error.isEmpty())
            return;
    }
    qCWarning(lcApiBibleStore).noquote() << error;
}

} // namespace

bool ApiBibleStore::Removal::applyTo(FetchedChapters &chapters) const
{
    return chapters.removeIf([this](const auto &it) { return all || bibles.contains(it.key().bibleId); }) > 0;
}

ApiBibleStore::ApiBibleStore(QObject *parent)
    : QObject(parent)
{
    m_files.setMaxThreadCount(1);
    m_tryAgain.setSingleShot(true);
    m_tryAgain.setInterval(30s);
    m_tryAgain.callOnTimeout(this, [this] { m_read ? save() : read(); });
}

ApiBibleStore::~ApiBibleStore()
{
    close();
}

void ApiBibleStore::open(const QString &path)
{
    close();
    m_path = path;
    read();
}

void ApiBibleStore::close()
{
    if (!m_read && (!m_removal.isEmpty() || !m_chapters.isEmpty())) {
        m_files.start([path = m_path, removal = m_removal, fetched = m_chapters] {
            ApiBiblesFile file = readApiBibles(path);
            for (int i = 1; i < kLastTries && file.state == ApiBiblesFile::State::Unreadable; ++i)
                file = readApiBibles(path);
            // What can't be read may be good text. It's given up only when some of it has to go.
            const bool unreadable = file.state == ApiBiblesFile::State::Unreadable;
            if (unreadable && removal.isEmpty())
                return;
            removal.applyTo(file.chapters);
            file.chapters.insert(fetched);
            writeLast(path, file.chapters, unreadable ? 1 : kLastTries);   // one that was unreadable may be readable by now
        });
    } else if ((m_unsaved || m_saving) && !m_readOnly) {   // the save that is running may still fail
        m_files.start([path = m_path, chapters = m_chapters] { writeLast(path, chapters); });
    }
    ++m_opening;
    m_path.clear();
    m_open = m_read = false;
    m_reads = 0;
    m_removal = {};
    m_chapters.clear();
    m_unsaved = m_saving = m_readOnly = m_damaged = false;
    m_tryAgain.stop();
}

void ApiBibleStore::read()
{
    callOnPool(m_files, this, [path = m_path] { return readApiBibles(path); },
               [this, opening = m_opening](const ApiBiblesFile &file) {
                   if (opening == m_opening)
                       wasRead(file);
               });
}

void ApiBibleStore::wasRead(const ApiBiblesFile &file)
{
    const bool unreadable = file.state == ApiBiblesFile::State::Unreadable;
    if (unreadable && ++m_reads < kFirstReads) {
        QTimer::singleShot(500ms * m_reads, this, [this, opening = m_opening] {
            if (opening == m_opening)
                read();
        });
        return;
    }
    if (file.state != ApiBiblesFile::State::Ok && !m_open)
        qCWarning(lcApiBibleStore) << "the fetched Bible text couldn't be read:" << int(file.state);
    if (unreadable) {
        m_tryAgain.start();
        if (!std::exchange(m_open, true))
            emit opened();
        return;
    }
    m_open = m_read = true;
    m_readOnly = file.state == ApiBiblesFile::State::TooNew;
    m_damaged = file.state == ApiBiblesFile::State::Damaged;
    FetchedChapters chapters = file.chapters;
    const bool removed = m_removal.applyTo(chapters) || (m_damaged && !m_removal.isEmpty());
    chapters.insert(m_chapters);   // fetched since, so they're newer
    m_chapters = chapters;
    if (!deleteOld() && (removed || m_unsaved))
        changed();
    emit opened();
}

void ApiBibleStore::keep(const ChapterId &id, const FetchedChapter &chapter)
{
    m_chapters.insert(id, chapter);
    changed();
}

void ApiBibleStore::remove(const QString &bibleId)
{
    remove(Removal{false, {bibleId}});
}

void ApiBibleStore::removeAll()
{
    remove(Removal{true, {}});
}

void ApiBibleStore::remove(const Removal &removal)
{
    if (!m_read) {
        m_removal.all |= removal.all;
        m_removal.bibles |= removal.bibles;
    }
    if (removal.applyTo(m_chapters) || m_damaged)
        changed();
}

bool ApiBibleStore::deleteOld()
{
    if (!deleteOldText(m_chapters, QDateTime::currentDateTimeUtc()))
        return false;
    changed();
    return true;
}

void ApiBibleStore::changed()
{
    m_unsaved = true;
    save();
}

void ApiBibleStore::save()
{
    if (!m_unsaved || m_saving || !m_read || m_readOnly)
        return;
    m_unsaved = false;
    m_saving = true;
    callOnPool(m_files, this, [path = m_path, chapters = m_chapters] {
        return writeApiBibles(path, chapters, QDateTime::currentDateTimeUtc());
    }, [this, opening = m_opening](const QString &error) {
        if (opening != m_opening)   // close() wrote it again
            return;
        m_saving = false;
        if (error.isEmpty()) {
            m_damaged = false;   // it was replaced
            return save();       // what changed meanwhile
        }
        qCWarning(lcApiBibleStore).noquote() << error;
        m_unsaved = true;
        m_tryAgain.start();
    });
}
