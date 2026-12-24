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

// Takes the background on to the next file in its media playlist (#574): a still when it has been up
// for its length, and a video whose end action is Next when it ends. The background layer says which
// playlist that is. A background without one stays, and so does one with no other file to go to.
//
// The operator always wins. A pick ends the run or starts another, and a cleared or paused background
// waits. This never clears or shows the layer, and never touches black, the logo or a test pattern. It
// changes the background only with LiveState::pickBackground(), as a click in the media pane does.
//
// Files and the playlist are looked at only when another file comes on screen, a run starts, a file
// fails, or the library or a playlist changes. A slide change or a tick of the countdown never waits for
// the disk.
class BackgroundSequence : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Whether the background will go on by itself. True also while it's paused, and while the next
    // file loads.
    Q_PROPERTY(bool active READ active NOTIFY changed)
    // The title of the file it goes on to. Empty unless active.
    Q_PROPERTY(QString nextTitle READ nextTitle NOTIFY changed)
    // A still's time left, for example "0:07". Empty for a video, whose time the transport shows.
    Q_PROPERTY(QString timeText READ timeText NOTIFY changed)
    // Why the last file that this skipped couldn't be shown. LiveState.backgroundAlert goes away when
    // the file after it shows, so this keeps the reason until that file shows, leaves the playlist or is
    // put back, or the run ends.
    Q_PROPERTY(QString alert READ alert NOTIFY changed)

public:
    // Returns a playlist's files in order, or none when it's gone.
    using FilesIn = std::function<QList<QUuid>(const QUuid &playlist)>;
    using TitleOf = std::function<QString(const QUuid &asset)>;

    BackgroundSequence(visualis::LiveState *live, BackgroundPlayer *player, FilesIn filesIn, TitleOf titleOf,
                       QObject *parent = nullptr);
    static BackgroundSequence *create(QQmlEngine *qml, QJSEngine *);

    bool active() const { return m_shown.active; }
    QString nextTitle() const { return m_shown.nextTitle; }
    QString timeText() const { return m_shown.timeText; }
    QString alert() const { return m_shown.alert; }

    // The library or a playlist changed: looks at the files again.
    void refresh();
    // Goes on if the file on screen is done. The timer calls this, and so do tests, which replace the
    // clock.
    void advanceIfDue();
    void setClock(std::function<qint64()> awakeMs) { m_clock = std::move(awakeMs); }

signals:
    void changed();

private:
    // What the operator sees.
    struct Shown {
        bool active = false;
        QString nextTitle;
        QString timeText;
        QString alert;
        bool operator==(const Shown &) const = default;
    };
    struct Skipped {
        QUuid asset;
        QString why;
        // For a file that is there but wouldn't load: when it was last modified, to see that it was
        // replaced. None for a missing file.
        std::optional<QDateTime> modified;
    };
    struct Next {
        QUuid file;   // null when there's nowhere to go
        std::optional<Skipped> skipped;   // the last file passed over on the way
    };

    void picked();
    void loadFailed(const QUuid &asset, const QString &why);
    void videoEnded(const QUuid &asset);
    // Takes in the layer and the player, and sets the clock and the timers. It never changes the
    // background itself, because it runs inside their signals: the timer does that.
    void update();
    // Forgets the run so far.
    void startOver();
    // Remembers that `asset` can't be shown, so it isn't tried again until another file shows.
    void fail(const QUuid &asset, const QString &why);
    // Checks the file on screen and finds the one after it.
    void look();
    Next findNext(const QList<QUuid> &files) const;
    // Whether the skipped file could be shown by now, because it was put back or replaced.
    bool isBack(const Skipped &skipped) const;
    // Works out what the operator sees. The countdown calls only this.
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

    // The layer and the player as last seen.
    QUuid m_playlist;
    QUuid m_front;
    bool m_cleared = false;

    qint64 m_elapsed = 0;            // up to m_since
    std::optional<qint64> m_since;   // when the clock started; none while it's stopped
    bool m_videoDone = false;        // the video on screen ended and has yet to go on
    bool m_goesOn = false;           // it will go on by itself, though it may be paused
    bool m_due = false;              // the file on screen is done and there's one to go on to
    bool m_going = false;            // inside this object's own pick
    // look()'s answers, until something it depends on changes.
    bool m_stale = true;
    visualis::MediaCheck m_file;
    QUuid m_next;
    QString m_nextTitle;
    QUuid m_asked;                   // the file this asked for, until it's on screen or fails
    QSet<QUuid> m_failed;            // files that failed since one last showed
    std::optional<Skipped> m_skipped;
    Shown m_shown;
    QTimer m_dueTimer;
    QTimer m_textTimer;   // the next change of timeText
};
