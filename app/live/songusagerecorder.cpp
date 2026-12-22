#include "live/songusagerecorder.h"

#include "library/songlibrary.h"
#include "live/livestate.h"
#include "live/songusagestore.h"
#include "output/outputcontroller.h"

#include <QCoreApplication>
#include <QLoggingCategory>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcSongUsage, "visualis.songusage")

namespace {
constexpr int kRetryMs = 5'000;
}

SongUsageRecorder::SongUsageRecorder(SongLibrary *songs, LiveState *live, int minimumMs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_live(live)
    , m_counter(minimumMs)
{
    m_due.setSingleShot(true);
    m_retry.setSingleShot(true);
    m_retry.setInterval(kRetryMs);
    connect(&m_due, &QTimer::timeout, this, &SongUsageRecorder::update);
    connect(&m_retry, &QTimer::timeout, this, [this] { save(Library::Transaction::Lock::NowOrBusy); });
    noteLibraries();
    connect(live, &LiveState::changed, this, &SongUsageRecorder::update);
    // If a library was closed, for example by a restore, its entries are saved when it opens again.
    connect(songs, &SongLibrary::libraryChanged, this, [this] { save(Library::Transaction::Lock::NowOrBusy); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SongUsageRecorder::finish);
}

void SongUsageRecorder::followOutputs(OutputController *outputs)
{
    const auto follow = [this, outputs] { setAudienceShowing(outputs->isShowing(QStringLiteral("audience"))); };
    connect(outputs, &OutputController::placementChanged, this, follow);
    connect(outputs, &OutputController::turnedOffChanged, this, follow);
    follow();
}

void SongUsageRecorder::setAudienceShowing(bool showing)
{
    if (m_showing == showing)
        return;
    m_showing = showing;
    update();
}

void SongUsageRecorder::update()
{
    count();
    save(Library::Transaction::Lock::NowOrBusy);
}

void SongUsageRecorder::count()
{
    if (!m_live)
        return;
    noteLibraries();
    QList<ShownSong> shown;
    if (m_showing) {
        for (const LayerSong &song : readableSongs(*m_live)) {
            shown << *std::find_if(m_layers.cbegin(), m_layers.cend(),
                                   [&song](const ShownSong &s) { return sameSong(s.song, song); });
        }
    }
    m_pending << m_counter.update(shown, m_clock());
    if (const std::optional<int> ms = m_counter.msToNext())
        m_due.start(*ms);
    else
        m_due.stop();
}

void SongUsageRecorder::noteLibraries()
{
    const Library *library = m_songs ? m_songs->library() : nullptr;
    QList<ShownSong> layers;
    for (const std::optional<LayerSong> &song : {m_live->content().song, m_live->lowerThird().song}) {
        if (!song)
            continue;
        const auto before = std::find_if(m_layers.cbegin(), m_layers.cend(), [&song](const ShownSong &s) {
            return sameSong(s.song, *song) && !s.library.isEmpty();
        });
        layers << ShownSong{before != m_layers.cend() ? before->library : library ? library->folder() : QString(), *song};
    }
    m_layers = layers;
}

void SongUsageRecorder::save(Library::Transaction::Lock lock)
{
    Library *library = m_songs ? m_songs->library() : nullptr;
    if (!library)
        return;
    const auto belongs = [library](const SongUsage &u) { return u.library == library->folder(); };
    QList<SongUsage> mine;
    std::copy_if(m_pending.cbegin(), m_pending.cend(), std::back_inserter(mine), belongs);
    if (mine.isEmpty())
        return;
    const Library::WriteNow saved = addSongUsage(*library, mine, lock);
    if (saved.ok()) {
        m_pending.removeIf(belongs);
        m_loggedError.clear();
        m_retry.stop();
        return;
    }
    if (saved.error != m_loggedError) {
        m_loggedError = saved.error;
        qCInfo(lcSongUsage).noquote() << "song usage not saved yet, trying again:" << saved.error;
    }
    m_retry.start();
}

void SongUsageRecorder::finish()
{
    if (m_live)
        disconnect(m_live, nullptr, this, nullptr);
    count();
    save(Library::Transaction::Lock::Wait);
    m_due.stop();
    m_retry.stop();
    if (m_pending.isEmpty())
        return;
    QStringList lost;
    for (const SongUsage &u : std::as_const(m_pending))
        lost << QStringLiteral("\"%1\" on %2").arg(u.song.title, u.day.toString(Qt::ISODate));
    qCWarning(lcSongUsage).noquote() << "these songs weren't saved for the usage report:" << lost.join(QStringLiteral(", "))
                                     << (m_loggedError.isEmpty() ? QStringLiteral("(their library isn't open)") : m_loggedError);
    m_pending.clear();
}
