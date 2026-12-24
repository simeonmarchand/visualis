#include "background/backgroundsequence.h"

#include "background/backgroundplayer.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"
#include "media/mediasequence.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

BackgroundSequence::BackgroundSequence(LiveState *live, BackgroundPlayer *player, FilesIn filesIn, TitleOf titleOf,
                                       QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_player(player)
    , m_filesIn(std::move(filesIn))
    , m_titleOf(std::move(titleOf))
{
    for (QTimer *timer : {&m_dueTimer, &m_textTimer}) {
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
    }
    connect(&m_dueTimer, &QTimer::timeout, this, &BackgroundSequence::advanceIfDue);
    connect(&m_textTimer, &QTimer::timeout, this, &BackgroundSequence::update);
    if (!m_live || !m_player)
        return;
    connect(m_live, &LiveState::changed, this, &BackgroundSequence::update);
    connect(m_player, &BackgroundPlayer::transportChanged, this, &BackgroundSequence::update);
    connect(m_player, &BackgroundPlayer::videoEnded, this, &BackgroundSequence::videoEnded);
    update();
}

BackgroundSequence *BackgroundSequence::create(QQmlEngine *qml, QJSEngine *)
{
    const QPointer media = qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
    const QPointer playlists = qml->singletonInstance<MediaPlaylists *>("Visualis.Ui", "MediaPlaylists");
    auto *sequence = new BackgroundSequence(
        qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
        qml->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer"),
        [playlists](const QUuid &playlist) {
            QList<QUuid> files;
            if (playlists) {
                for (const QString &id : playlists->mediaIn(playlist.toString(QUuid::WithoutBraces)))
                    files << QUuid::fromString(id);
            }
            return files;
        },
        [media](const QUuid &asset) { return media ? media->asset(asset.toString()).value("title").toString() : QString(); });
    // The library's change covers a new length, a new end action, a deleted file and another library.
    if (media)
        connect(media, &MediaLibrary::snapshotChanged, sequence, &BackgroundSequence::update);
    if (playlists)
        connect(playlists, &MediaPlaylists::listChanged, sequence, &BackgroundSequence::update);
    return sequence;
}

qint64 BackgroundSequence::elapsed() const
{
    return m_elapsed + (m_since ? m_clock() - *m_since : 0);
}

void BackgroundSequence::runClock(bool run)
{
    if (run == m_since.has_value())
        return;
    m_elapsed = elapsed();
    m_since = run ? std::optional(m_clock()) : std::nullopt;
}

void BackgroundSequence::resetClock()
{
    m_elapsed = 0;
    m_since.reset();
}

void BackgroundSequence::startOver()
{
    resetClock();
    m_videoDone = false;
    m_asked = {};
    m_failed.clear();
    m_skipped.reset();
}

void BackgroundSequence::noteChanges()
{
    const BackgroundLayer &layer = m_live->storedBackground();
    const QUuid wanted = layer.background.mediaAsset();
    const QUuid front = m_player->showing().mediaAsset();
    const QString why = m_live->backgroundAlert();

    if (!m_asked.isNull() && wanted != m_asked && wanted == front && layer.playlist == m_playlist && !why.isEmpty()) {
        // The file this asked for couldn't be shown, so the layer is back to the one on screen.
        m_failed << m_asked;
        m_skipped = Skipped{m_asked, QStringLiteral("\"%1\" was skipped. %2").arg(m_titleOf(m_asked), why)};
        m_asked = {};
    } else if (layer.playlist != m_playlist || (wanted != m_wanted && wanted != m_asked)
               // The operator picked the file on screen again, which clears the last failure's alert.
               || (!m_failed.isEmpty() && m_asked.isNull() && why.isEmpty())) {
        startOver();
    }
    m_wanted = wanted;
    m_playlist = layer.playlist;

    if (front != m_front) {
        m_front = front;
        resetClock();
        m_videoDone = false;
        m_failed.clear();
        if (m_asked == front)
            m_asked = {};
        if (m_skipped && m_skipped->asset == front)
            m_skipped.reset();
    }

    if (layer.cleared)
        resetClock();   // shown again, a still gets its full time
    if (!m_player->hasEnded())
        m_videoDone = false;
    else if (m_cleared && !layer.cleared)
        m_videoDone = true;   // a video that ended while cleared goes on now
    m_cleared = layer.cleared;
}

QUuid BackgroundSequence::findNext()
{
    return nextInSequence(m_filesIn(m_playlist), m_front, [this](const QUuid &file) {
        if (m_failed.contains(file))
            return false;
        const MediaCheck check = m_live->checkMedia(file);
        if (!check.ok())
            m_skipped = Skipped{file, check.message};
        return check.ok();
    });
}

void BackgroundSequence::update()
{
    if (!m_live || !m_player)
        return;
    noteChanges();
    const BackgroundLayer &layer = m_live->storedBackground();
    const bool onScreen = !m_playlist.isNull() && !m_front.isNull() && m_wanted == m_front;
    const MediaCheck file = onScreen ? m_live->checkMedia(m_front) : MediaCheck{};
    const bool still = file.kind == MediaAsset::Kind::Image;
    const bool goesOn = onScreen
                        && (still ? file.stillMs > 0
                                  : file.atEnd == MediaAsset::AtEnd::Next && (!m_player->hasEnded() || m_videoDone));
    m_next = goesOn ? findNext() : QUuid();
    if (onScreen && m_next.isNull() && !layer.cleared)
        m_videoDone = false;   // it holds its last frame, also if a file is added later

    const bool waits = m_next.isNull() || layer.cleared;
    runClock(!waits && still && !layer.paused);
    const qint64 left = still ? std::max<qint64>(0, file.stillMs - elapsed()) : 0;
    m_due = !waits && (still ? !layer.paused && left == 0 : m_videoDone);
    if (m_due || m_since)
        m_dueTimer.start(int(left));
    else
        m_dueTimer.stop();

    Shown shown;
    if (m_skipped)
        shown.alert = m_skipped->why;
    if (!waits) {
        shown.active = true;
        shown.nextTitle = m_titleOf(m_next);
        if (still)
            shown.timeText = durationText((left + 999) / 1000 * 1000);   // rounded up
    } else if (!m_asked.isNull() && m_wanted == m_asked && !layer.cleared) {
        // The next file is loading. The line stays as it is, so the rail doesn't jump.
        shown.active = true;
        shown.nextTitle = m_shown.nextTitle;
        shown.timeText = m_shown.timeText;
    }
    if (m_since && left > 0)
        m_textTimer.start(int((left - 1) % 1000 + 1));
    else
        m_textTimer.stop();
    if (shown == m_shown)
        return;
    m_shown = shown;
    emit changed();
}

void BackgroundSequence::advanceIfDue()
{
    update();   // the timer can be early, for example after the computer slept
    if (!m_due)
        return;
    m_asked = m_next;
    m_live->pickBackground(m_next.toString(QUuid::WithoutBraces), m_playlist.toString(QUuid::WithoutBraces));
    update();
}

void BackgroundSequence::videoEnded(const QUuid &asset)
{
    if (!m_live || asset != m_live->storedBackground().background.mediaAsset())
        return;
    m_videoDone = m_live->checkMedia(asset).atEnd == MediaAsset::AtEnd::Next;
    update();
}
