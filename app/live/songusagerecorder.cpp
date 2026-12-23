#include "live/songusagerecorder.h"

#include "library/songlibrary.h"
#include "live/livestate.h"
#include "live/songusagestore.h"
#include "output/outputcontroller.h"
#include "output/testpattern.h"

#include <QCoreApplication>
#include <QLoggingCategory>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcSongUsage, "visualis.songusage")

SongUsageRecorder::SongUsageRecorder(SongLibrary *songs, LiveState *live, int minimumMs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_live(live)
    , m_counter(minimumMs)
{
    m_due.setSingleShot(true);
    m_save.setSingleShot(true);
    connect(&m_due, &QTimer::timeout, this, &SongUsageRecorder::update);
    connect(&m_save, &QTimer::timeout, this, [this] { save(Library::Transaction::Lock::NowOrBusy); });
    noteLibraries();
    connect(live, &LiveState::changed, this, &SongUsageRecorder::update);
    // If a library was closed, for example by a restore, its entries are saved when it opens again.
    connect(songs, &SongLibrary::libraryChanged, this, [this] { m_save.start(m_saveMs); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SongUsageRecorder::finish);
}

void SongUsageRecorder::followOutputs(OutputController *outputs, TestPattern *pattern)
{
    const auto follow = [this, outputs, pattern] {
        const QString audience = QStringLiteral("audience");
        setAudienceShowing(outputs->isShowing(audience) && !(pattern && pattern->coveredRoles().contains(audience)));
    };
    connect(outputs, &OutputController::placementChanged, this, follow);
    connect(outputs, &OutputController::turnedOffChanged, this, follow);
    if (pattern)
        connect(pattern, &TestPattern::changed, this, follow);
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
    const QList<SongUsage> used = m_counter.update(shown, m_clock(), m_awakeClock());
    m_pending << used;
    if (!used.isEmpty() && !m_save.isActive())   // a retry that's waiting takes these too
        m_save.start(m_saveMs);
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
        return;
    }
    if (saved.error != m_loggedError) {
        m_loggedError = saved.error;
        qCInfo(lcSongUsage).noquote() << "song usage not saved yet, trying again:" << saved.error;
    }
    m_save.start(m_retryMs);
}

void SongUsageRecorder::finish()
{
    if (m_live)
        disconnect(m_live, nullptr, this, nullptr);
    update();
    save(Library::Transaction::Lock::Wait);
    m_due.stop();
    m_save.stop();
    if (m_pending.isEmpty())
        return;
    QStringList lost;
    for (const SongUsage &u : std::as_const(m_pending))
        lost << QStringLiteral("\"%1\" on %2").arg(u.song.title, u.day.toString(Qt::ISODate));
    qCWarning(lcSongUsage).noquote() << "these songs weren't saved for the usage report:" << lost.join(QStringLiteral(", "))
                                     << (m_loggedError.isEmpty() ? QStringLiteral("(their library isn't open)") : m_loggedError);
    m_pending.clear();
}
