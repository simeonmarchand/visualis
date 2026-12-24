#pragma once

#include "live/awakeclock.h"
#include "live/livestate.h"
#include "media/mediaresolve.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>

class BackgroundPlayer;
class QJSEngine;
class QQmlEngine;

// Moves the background to the next file in its media playlist (#574). A still moves on when its length
// is over. A video whose end action is Next moves on when it ends. The background layer holds the
// playlist. A background stays if it has no playlist, or if the playlist has no other file to show.
//
// The operator's actions always take priority. A pick ends the run or starts another. A cleared or
// paused background waits. This never clears or shows the layer, and never changes black, the logo or
// a test pattern. It changes the background only with LiveState::advanceBackground().
//
// It also does the operator's own steps through the playlist (#423, step()). A step is a pick, so unlike
// the run, it shows a cleared background.
//
// This checks the files and the playlist only when another file comes on screen, a run starts, a file
// fails, or the library or a playlist changes. A slide change or a countdown tick never waits for the
// disk.
class BackgroundSequence : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether the background will move to the next file by itself. Also true while it is paused and
    // while the next file loads.
    Q_PROPERTY(bool active READ active NOTIFY changed)
    // The title of the next file. Empty unless active.
    Q_PROPERTY(QString nextTitle READ nextTitle NOTIFY changed)
    // A still's time left, for example "0:07". Empty for a video, because the transport shows its time.
    Q_PROPERTY(QString timeText READ timeText NOTIFY changed)
    // Why the last skipped file couldn't be shown. LiveState.backgroundAlert clears when the next file
    // shows, so this keeps the reason. It clears when the skipped file shows, leaves the playlist or is
    // put back, or when the run ends.
    Q_PROPERTY(QString alert READ alert NOTIFY changed)
    // Whether the background is from a playlist that has another file to show, so next_background and
    // prev_background have somewhere to go (#423).
    Q_PROPERTY(bool canStep READ canStep NOTIFY changed)

public:
    // Returns a playlist's files in order, or none if the playlist no longer exists.
    using FilesIn = std::function<QList<QUuid>(const QUuid &playlist)>;
    using TitleOf = std::function<QString(const QUuid &asset)>;

    BackgroundSequence(visualis::LiveState *live, BackgroundPlayer *player, FilesIn filesIn, TitleOf titleOf,
                       QObject *parent = nullptr);
    static BackgroundSequence *create(QQmlEngine *qml, QJSEngine *);

    bool active() const { return m_shown.active; }
    QString nextTitle() const { return m_shown.nextTitle; }
    QString timeText() const { return m_shown.timeText; }
    QString alert() const { return m_shown.alert; }
    bool canStep() const { return m_shown.canStep; }

    // Picks the next or the previous file in the layer's playlist (#423), as a click on it would.
    // LiveState::stepBackground() calls this. Returns false, and changes nothing, when there's no other
    // file to show.
    bool step(visualis::SequenceStep direction);

    // The library or a playlist changed. Checks the files again.
    void refresh();
    // Moves to the next file if the file on screen is done. The timer calls this. Tests also call it,
    // with their own clock.
    void advanceIfDue();
    void setClock(std::function<qint64()> awakeMs) { m_clock = std::move(awakeMs); }

signals:
    void changed();

private:
    // The values the operator sees.
    struct Shown {
        bool active = false;
        QString nextTitle;
        QString timeText;
        QString alert;
        bool canStep = false;
        bool operator==(const Shown &) const = default;
    };
    struct Skipped {
        QUuid asset;
        QString why;
        // When a file that exists but wouldn't load was last modified. A different time means the file was
        // replaced. None for a missing file.
        std::optional<QDateTime> modified;
    };
    struct Next {
        QUuid file;   // null when there's nowhere to go
        std::optional<Skipped> skipped;   // the last file passed over on the way
    };
    // A step whose file wouldn't load, which goes on from that file.
    struct FailedStep {
        QUuid file;
        visualis::SequenceStep direction;
        visualis::BackgroundLayer layer;   // as the failure left it; any change since ends the step
    };

    void picked();
    void loadFailed(const QUuid &asset, const QString &why);
    void videoEnded(const QUuid &asset);
    // Reads the layer and the player, then sets the clock and the timers. It runs inside their signals,
    // so it never changes the background itself. The timer does that.
    void update();
    // Clears the state of the current run.
    void startOver();
    // Records that `asset` can't be shown, so it isn't tried again until another file shows.
    void fail(const QUuid &asset, const QString &why);
    // Checks the file on screen and finds the one after it.
    void look();
    Next findNext(const QList<QUuid> &files, const QUuid &from, visualis::SequenceStep direction,
                  const QSet<QUuid> &failed) const;
    // Picks the file beside `from`. `failed` holds the files that wouldn't load since the operator's
    // press, and `skipped` the last of them.
    bool stepFrom(QUuid from, visualis::SequenceStep direction, QSet<QUuid> failed, std::optional<Skipped> skipped);
    // Whether the skipped file may load now, because it was put back or replaced.
    bool isBack(const Skipped &skipped) const;
    // Updates the values the operator sees. The countdown calls only this.
    void show();
    qint64 left() const;
    // The still's time on screen so far, not counting the time it was paused.
    qint64 elapsed() const;
    void runClock(bool run);
    void resetClock();

    QPointer<visualis::LiveState> m_live;
    QPointer<BackgroundPlayer> m_player;
    FilesIn m_filesIn;
    TitleOf m_titleOf;
    std::function<qint64()> m_clock = awakeMs;

    // The layer and the player as last read.
    QUuid m_playlist;
    QUuid m_front;

    qint64 m_elapsed = 0;            // up to m_since
    std::optional<qint64> m_since;   // when the clock started; none while it's stopped
    bool m_videoDone = false;        // the video on screen ended and has yet to go on
    bool m_goesOn = false;           // it will go on by itself, though it may be paused
    bool m_due = false;              // the file on screen is done and there's one to go on to
    bool m_awaitsPicture = false;    // the still's time starts once a dip shows it
    // The results of look(), kept until something they depend on changes.
    bool m_stale = true;
    visualis::MediaCheck m_file;
    QUuid m_next;
    QString m_nextTitle;
    bool m_canStep = false;
    QUuid m_asked;                   // the file this asked for, until it's on screen or fails
    std::optional<visualis::SequenceStep> m_askedStep;   // the direction, when a step asked for it
    bool m_askedPaused = false;      // the operator paused while that file loaded
    bool m_askedCleared = false;     // or cleared it
    std::optional<FailedStep> m_failedStep;   // goes on when the timer fires
    QSet<QUuid> m_failed;            // files that failed since one last showed
    std::optional<Skipped> m_skipped;
    Shown m_shown;
    QTimer m_dueTimer;
    QTimer m_textTimer;   // the next change of timeText
};
