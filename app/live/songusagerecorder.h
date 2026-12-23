#pragma once

#include "library/library.h"
#include "live/awakeclock.h"
#include "live/songusage.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class OutputController;
class SongLibrary;
class TestPattern;

namespace visualis {
class LiveState;
}

// Records in the library which songs the audience was shown (#378), for the song usage report. It
// watches LiveState and never changes it. SongUsageCounter decides what counts as a use.
//
// A write never waits for another program. If the library can't take an entry yet, the recorder keeps
// it and tries again. Quitting waits once for the library, then logs any entry that still isn't saved.
class SongUsageRecorder : public QObject
{
    Q_OBJECT

public:
    SongUsageRecorder(SongLibrary *songs, visualis::LiveState *live,
                      int minimumMs = visualis::SongUsageCounter::kMinimumMs, QObject *parent = nullptr);

    // Counts only while the audience output is on a display, not turned off, and not under a test
    // pattern (#426).
    void followOutputs(OutputController *outputs, TestPattern *pattern = nullptr);
    void setAudienceShowing(bool showing);

    // Counts the time up to now, and saves the songs that are due shortly afterwards. It runs inside
    // every slide change, so it never writes to the library itself.
    void update();
    // Saves the pending entries before the app quits. This may wait for the library.
    void finish();

    // For tests.
    void setClock(std::function<QDateTime()> clock) { m_clock = std::move(clock); }
    void setAwakeClock(std::function<qint64()> clock) { m_awakeClock = std::move(clock); }
    void setDelays(int saveMs, int retryMs)
    {
        m_saveMs = saveMs;
        m_retryMs = retryMs;
    }

private:
    // Saves the open library's pending entries, and tries again later if that fails.
    void save(visualis::Library::Transaction::Lock lock);
    // Records which library the songs in the live layers came from.
    void noteLibraries();

    QPointer<SongLibrary> m_songs;
    QPointer<visualis::LiveState> m_live;
    std::function<QDateTime()> m_clock = [] { return QDateTime::currentDateTime(); };
    std::function<qint64()> m_awakeClock = awakeMs;
    int m_saveMs = 250;
    int m_retryMs = 5'000;
    visualis::SongUsageCounter m_counter;
    bool m_showing = false;
    // The songs in the live layers, even while the layers are cleared. A song that stays up while
    // another library opens still belongs to the library it came from.
    QList<visualis::ShownSong> m_layers;
    QList<visualis::SongUsage> m_pending;
    QString m_loggedError;   // so a failing retry logs once
    QTimer m_due;    // when the next song counts
    QTimer m_save;   // the next save, soon after a song counts, or the retry after a failed one
};
