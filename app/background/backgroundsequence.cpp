#include "background/backgroundsequence.h"

#include "background/backgroundplayer.h"
#include "library/medialibrary.h"
#include "library/mediaplaylists.h"
#include "live/stagetimer.h"
#include "media/mediasequence.h"

#include <QFileInfo>
#include <QQmlEngine>
#include <QScopedValueRollback>

#include <algorithm>
#include <utility>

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
    connect(&m_textTimer, &QTimer::timeout, this, &BackgroundSequence::show);
    if (!m_live || !m_player)
        return;
    m_live->setStepBackground([self = QPointer(this)](SequenceStep step) { return self && self->step(step); });
    connect(m_live, &LiveState::changed, this, &BackgroundSequence::update);
    connect(m_live, &LiveState::backgroundPicked, this, &BackgroundSequence::picked);
    connect(m_player, &BackgroundPlayer::loadFailed, this, &BackgroundSequence::loadFailed);
    connect(m_player, &BackgroundPlayer::transportChanged, this, &BackgroundSequence::update);
    connect(m_player, &BackgroundPlayer::videoEnded, this, &BackgroundSequence::videoEnded);
    connect(m_player, &BackgroundPlayer::slotsChanged, this, [this] {   // each frame of a change
        if (m_awaitsPicture)
            update();
    });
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
    // The library's change signal covers a new length, a new end action, a deleted file and another library.
    if (media)
        connect(media, &MediaLibrary::snapshotChanged, sequence, &BackgroundSequence::refresh);
    if (playlists)
        connect(playlists, &MediaPlaylists::listChanged, sequence, &BackgroundSequence::refresh);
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

qint64 BackgroundSequence::left() const
{
    return std::max<qint64>(0, m_file.stillMs - elapsed());
}

void BackgroundSequence::startOver()
{
    resetClock();
    m_videoDone = false;
    m_asked.reset();
    m_failedStep.reset();
    m_failed.clear();
    m_skipped.reset();
    m_file = {};
    m_next = QUuid();
    m_stale = true;
}

void BackgroundSequence::refresh()
{
    if (!m_playlist.isNull())
        m_files = m_filesIn(m_playlist);
    m_stale = true;
    update();
}

void BackgroundSequence::picked()
{
    if (m_picking)
        return;   // step() started the run over before it picked
    startOver();
    update();
}

void BackgroundSequence::loadFailed(const QUuid &asset, const QString &why)
{
    if (!m_asked || asset != m_asked->file)
        return;   // the operator's own pick failed, which LiveState reports
    const Asked asked = *m_asked;
    fail(asset, why);
    if (asked.paused)
        m_videoDone = false;   // the operator stopped the run while the file loaded
    if (asked.step && !asked.paused && !asked.cleared)
        m_failedStep = FailedStep{asset, *asked.step, m_live->storedBackground()};
    update();
}

void BackgroundSequence::videoEnded(const QUuid &asset)
{
    if (asset != m_front)
        return;
    m_videoDone = true;
    update();
}

void BackgroundSequence::fail(const QUuid &asset, const QString &why)
{
    m_skipped = Skipped{asset, QStringLiteral("\"%1\" was skipped. %2").arg(m_titleOf(asset), why),
                        QFileInfo(m_live->checkMedia(asset).path).lastModified()};
    m_failed << asset;
    m_asked.reset();
    m_stale = true;
}

BackgroundSequence::Next BackgroundSequence::findNext(const QUuid &from, SequenceStep direction,
                                                      const QSet<QUuid> &failed) const
{
    Next next;
    next.file = stepInSequence(m_files, from, direction, [&](const QUuid &file) {
        if (failed.contains(file))
            return false;
        const MediaCheck check = m_live->checkMedia(file);
        if (!check.ok())
            next.skipped = Skipped{file, check.message, std::nullopt};
        return check.ok();
    });
    return next;
}

bool BackgroundSequence::isBack(const Skipped &skipped) const
{
    const MediaCheck check = m_live->checkMedia(skipped.asset);
    return check.ok() && (!skipped.modified || QFileInfo(check.path).lastModified() != *skipped.modified);
}

void BackgroundSequence::look()
{
    m_stale = false;
    m_file = m_live->checkMedia(m_front);
    if (m_skipped && (!m_files.contains(m_skipped->asset) || isBack(*m_skipped)))
        m_skipped.reset();
    const bool goesOn = m_file.kind == MediaAsset::Kind::Image ? m_file.stillMs > 0
                                                               : m_file.atEnd == MediaAsset::AtEnd::Next;
    const Next next = goesOn ? findNext(m_front, SequenceStep::Next, m_failed) : Next{};
    if (next.skipped)
        m_skipped = next.skipped;
    m_next = next.file;
    m_nextTitle = m_next.isNull() ? QString() : m_titleOf(m_next);
}

void BackgroundSequence::update()
{
    if (!m_live || !m_player)
        return;
    const BackgroundLayer &layer = m_live->storedBackground();
    if (layer.playlist != m_playlist) {   // a pick, or a slide with its own background
        startOver();
        m_playlist = layer.playlist;
        m_files = m_playlist.isNull() ? QList<QUuid>() : m_filesIn(m_playlist);
    }
    if (const QUuid front = m_player->showing().mediaAsset(); front != m_front) {
        m_front = front;
        resetClock();
        m_videoDone = false;
        m_failed.clear();
        if (m_skipped && m_skipped->asset == front)
            m_skipped.reset();
        m_stale = true;
    }
    if (m_asked && m_asked->file == m_front)
        m_asked.reset();
    // Kept after the layer goes back to the old file, for loadFailed().
    if (m_asked && layer.background.mediaAsset() == m_asked->file) {
        m_asked->paused = layer.paused;
        m_asked->cleared = layer.cleared;
    }
    const bool onScreen = !m_playlist.isNull() && !m_front.isNull() && layer.background.mediaAsset() == m_front;
    if (onScreen && m_stale)
        look();

    // Shown again, or given somewhere to go, a still gets its full time.
    if (layer.cleared || (onScreen && m_next.isNull()))
        resetClock();
    if (!m_player->hasEnded())
        m_videoDone = false;
    if (m_next.isNull() && !layer.cleared)
        m_videoDone = false;   // it holds its last frame, also if a file is added later

    const bool still = m_file.kind == MediaAsset::Kind::Image;
    m_goesOn = onScreen && !layer.cleared && !m_next.isNull() && (still || !m_player->hasEnded() || m_videoDone);
    const bool timed = m_goesOn && still && !layer.paused;
    m_awaitsPicture = timed && !m_player->frontOnScreen();
    runClock(timed && !m_awaitsPicture);
    m_due = m_goesOn && (still ? m_since && left() == 0 : m_videoDone);
    if (m_failedStep)
        m_dueTimer.start(0);
    else if (m_due || m_since)
        m_dueTimer.start(still ? int(left()) : 0);
    else
        m_dueTimer.stop();
    show();
}

void BackgroundSequence::show()
{
    const bool still = m_file.kind == MediaAsset::Kind::Image;
    const BackgroundLayer &layer = m_live->storedBackground();
    Shown shown;
    shown.canStep = m_files.size() > 1 && m_files.contains(layer.background.mediaAsset());
    if (m_skipped)
        shown.alert = m_skipped->why;
    if (m_goesOn) {
        shown.active = true;
        shown.nextTitle = m_nextTitle;
        if (still)
            shown.timeText = formatReading(left(), true);
    } else if (m_asked && !m_asked->step && layer.background.mediaAsset() == m_asked->file && !layer.cleared) {
        // The run's next file is loading. The line keeps its text, so the rail's layout doesn't move.
        shown.active = true;
        shown.nextTitle = m_shown.nextTitle;
        shown.timeText = m_shown.timeText;
    }
    if (m_since && left() > 0)
        m_textTimer.start(int((left() - 1) % 1000 + 1));
    else
        m_textTimer.stop();
    if (shown == m_shown)
        return;
    m_shown = shown;
    emit changed();
}

bool BackgroundSequence::step(SequenceStep direction)
{
    if (!m_live || !m_player)
        return false;
    update();   // in a macro, the layer can have changed without a signal yet
    // Starts from the layer's file, not the file on screen, so two quick presses move two files. A press
    // also retries the files that failed to load.
    const Next next = findNext(m_live->storedBackground().background.mediaAsset(), direction, {});
    if (next.file.isNull()) {
        if (next.skipped) {
            m_skipped = next.skipped;
            show();
        }
        return false;
    }
    startOver();
    pickStep(next, direction);
    return true;
}

void BackgroundSequence::pickStep(const Next &next, SequenceStep direction)
{
    if (next.skipped)
        m_skipped = next.skipped;
    // This is set before the pick because the player can refuse the file during the pick.
    m_asked = Asked{next.file, direction};
    {
        const QScopedValueRollback picking(m_picking, true);
        // This checks the file again, so a file that went missing after findNext() fails here.
        if (!m_live->pickBackground(next.file.toString(QUuid::WithoutBraces), m_playlist.toString(QUuid::WithoutBraces)))
            loadFailed(next.file, m_live->backgroundAlert());
    }
    update();
}

void BackgroundSequence::continueFailedStep()
{
    const std::optional<FailedStep> step = std::exchange(m_failedStep, std::nullopt);
    const BackgroundLayer &layer = m_live->storedBackground();
    const Next next = layer == step->layer ? findNext(step->file, step->direction, m_failed) : Next{};
    // The list wraps, so the search can return to the file on screen. That ends the step.
    if (next.file.isNull() || next.file == layer.background.mediaAsset())
        update();
    else
        pickStep(next, step->direction);
}

void BackgroundSequence::advance()
{
    m_asked = Asked{m_next, std::nullopt};
    // This checks the file again. A file that went missing since look() fails here.
    if (!m_live->advanceBackground(m_next))
        fail(m_next, m_live->backgroundAlert());
    update();
}

void BackgroundSequence::advanceIfDue()
{
    if (!m_live || !m_player)
        return;
    update();   // the timer can be early, for example after the computer slept
    if (m_failedStep)
        continueFailedStep();
    else if (m_due)
        advance();
}
