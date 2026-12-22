#pragma once

#include "library/library.h"
#include "live/songusage.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class OutputController;
class SongLibrary;

namespace visualis {
class LiveState;
}

// Records which songs the audience was shown in the library (#378), for the song usage report. It
// watches LiveState and never changes it. SongUsageCounter has the rule for what counts.
//
// A write never waits on another program. An entry the library can't take yet stays here and is
// tried again, and quitting waits once for it. What still isn't saved then goes to the log.
class SongUsageRecorder : public QObject
{
    Q_OBJECT

public:
    SongUsageRecorder(SongLibrary *songs, visualis::LiveState *live,
                      int minimumMs = visualis::SongUsageCounter::kMinimumMs, QObject *parent = nullptr);

    // Counts only while the audience output is on a display and not turned off.
    void followOutputs(OutputController *outputs);
    void setAudienceShowing(bool showing);

    // Counts the time up to now and saves what's due. Runs on every change and when a song is due.
    void update();
    // Saves what's pending before the app quits. This may wait for the library.
    void finish();

    // For tests.
    void setClock(std::function<QDateTime()> clock) { m_clock = std::move(clock); }
    void setRetryMs(int ms) { m_retry.setInterval(ms); }

private:
    void count();
    // Saves the open library's pending entries, and tries again later if that fails.
    void save(visualis::Library::Transaction::Lock lock);
    // Notes which library the songs in the live layers came from.
    void noteLibraries();

    QPointer<SongLibrary> m_songs;
    QPointer<visualis::LiveState> m_live;
    std::function<QDateTime()> m_clock = [] { return QDateTime::currentDateTime(); };
    visualis::SongUsageCounter m_counter;
    bool m_showing = false;
    // The songs in the live layers, even while cleared. A song that stays up while another library
    // opens still belongs to its own.
    QList<visualis::ShownSong> m_layers;
    QList<visualis::SongUsage> m_pending;
    QString m_loggedError;   // so a failing retry logs once
    QTimer m_due;
    QTimer m_retry;
};
