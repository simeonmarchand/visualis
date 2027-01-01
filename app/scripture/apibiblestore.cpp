#include "scripture/apibiblestore.h"

#include "pco/poolcall.h"

#include <QLoggingCategory>

#include <chrono>
#include <utility>

using namespace visualis;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(lcApiBibleStore, "visualis.bible.store")

namespace {

constexpr int kMaxReads = 4;
constexpr int kLastTries = 3;   // each can wait a second for another program's lock, and quitting waits for them

// Writes a file for the last time. Nothing retries this write if it fails.
void writeLast(const QString &path, const FetchedChapters &chapters)
{
    QString error;
    for (int i = 0; i < kLastTries; ++i) {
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
    m_saveAgain.setSingleShot(true);
    m_saveAgain.setInterval(30s);
    m_saveAgain.callOnTimeout(this, &ApiBibleStore::save);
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
    if (!m_open && (m_removal.all || !m_removal.bibles.isEmpty())) {
        m_files.start([path = m_path, removal = m_removal] {
            ApiBiblesFile file = readApiBibles(path);
            if (removal.applyTo(file.chapters) || file.state == ApiBiblesFile::State::Unreadable)
                writeLast(path, file.chapters);
        });
    } else if ((m_unsaved || m_saving) && !m_readOnly) {   // the save that is running may still fail
        m_files.start([path = m_path, chapters = m_chapters] { writeLast(path, chapters); });
    }
    ++m_opening;
    m_path.clear();
    m_open = false;
    m_reads = 0;
    m_removal = {};
    m_chapters.clear();
    m_unsaved = m_saving = m_readOnly = false;
    m_saveAgain.stop();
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
    if (file.state == ApiBiblesFile::State::Unreadable && ++m_reads < kMaxReads) {
        QTimer::singleShot(500ms * m_reads, this, [this, opening = m_opening] {
            if (opening == m_opening)
                read();
        });
        return;
    }
    if (file.state != ApiBiblesFile::State::Ok)
        qCWarning(lcApiBibleStore) << "the fetched Bible text couldn't be read:" << int(file.state);
    m_open = true;
    m_readOnly = file.state == ApiBiblesFile::State::TooNew;
    m_chapters = file.chapters;
    const Removal removal = std::exchange(m_removal, {});
    const bool removed = removal.applyTo(m_chapters);
    // An unreadable file may still contain the removed text, so the new file is written without its contents.
    const bool unseen = file.state == ApiBiblesFile::State::Unreadable && (removal.all || !removal.bibles.isEmpty());
    if (!deleteOld() && (removed || unseen))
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
    const Removal removal{false, {bibleId}};
    if (!m_open)
        m_removal.bibles << bibleId;
    else if (removal.applyTo(m_chapters))
        changed();
}

void ApiBibleStore::removeAll()
{
    if (!m_open)
        m_removal.all = true;
    else if (Removal{true, {}}.applyTo(m_chapters))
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
    if (!m_unsaved || m_saving || m_readOnly)
        return;
    m_unsaved = false;
    m_saving = true;
    callOnPool(m_files, this, [path = m_path, chapters = m_chapters] {
        return writeApiBibles(path, chapters, QDateTime::currentDateTimeUtc());
    }, [this, opening = m_opening](const QString &error) {
        if (opening != m_opening)   // close() wrote it again
            return;
        m_saving = false;
        if (error.isEmpty())
            return save();   // what changed meanwhile
        qCWarning(lcApiBibleStore).noquote() << error;
        m_unsaved = true;
        m_saveAgain.start();
    });
}
