#include "output/airquestions.h"

#include "background/backgroundplayer.h"
#include "live/audienceview.h"
#include "live/livemark.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"
#include "output/testpattern.h"
#include "ui/sessionend.h"

#include <QCoreApplication>
#include <QEvent>
#include <QLocale>
#include <QQmlEngine>

using namespace visualis;

namespace {

// The arrangement that Song::playOrder plays for `id`, or null if the song has none.
QUuid arrangementPlayed(const Song &song, const QUuid &id)
{
    for (const QUuid &wanted : {id, song.defaultArrangement}) {
        if (const Arrangement *a = song.arrangement(wanted))
            return a->id;
    }
    return song.arrangements.isEmpty() ? QUuid() : song.arrangements.first().id;
}

} // namespace

AirQuestions::AirQuestions(OutputController *outputs, LiveState *live, TestPattern *pattern, StageLayout *stage,
                           LivestreamLook *livestream, std::function<bool()> sessionEnding, QObject *parent)
    : QObject(parent)
    , m_outputs(outputs)
    , m_live(live)
    , m_pattern(pattern)
    , m_stage(stage)
    , m_sessionEnding(std::move(sessionEnding))
{
    connect(live, &LiveState::changed, this, &AirQuestions::update);
    connect(live->stageMessage(), &StageMessageState::changed, this, &AirQuestions::update);
    connect(live->stageTimer(), &StageTimerState::changed, this, &AirQuestions::update);
    connect(outputs, &OutputController::placementChanged, this, &AirQuestions::update);
    connect(outputs, &OutputController::turnedOffChanged, this, &AirQuestions::update);
    connect(pattern, &TestPattern::changed, this, &AirQuestions::update);
    connect(stage, &StageLayout::changed, this, &AirQuestions::update);
    connect(livestream, &LivestreamLook::changed, this, &AirQuestions::update);
    qApp->installEventFilter(this);
    update();
}

AirQuestions *AirQuestions::create(QQmlEngine *qml, QJSEngine *)
{
    return new AirQuestions(qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"),
                            qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                            qml->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern"),
                            qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout"),
                            qml->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook"),
                            systemIsEndingSession);
}

bool AirQuestions::mayQuit()
{
    if (m_quitting)
        return true;
    update();   // a video's time left on the stage has no signal here
    if (!m_quitTitle.isEmpty() && !m_sessionEnding()) {
        emit quitAsked();
        return false;
    }
    m_quitting = true;
    return true;
}

bool AirQuestions::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::Quit || watched != qApp || mayQuit())
        return QObject::eventFilter(watched, event);
    event->ignore();   // tells macOS that the app isn't quitting
    return true;
}

bool AirQuestions::deletingChangesAir(const QString &songId, const QString &slideKey) const
{
    return layersUp() && m_live->removingChangesAir(songId, slideKey);
}

bool AirQuestions::disablingChangesAir(const QString &songId, const QStringList &slideKeys) const
{
    return isLiveSong(songId) && slideKeys.contains(m_live->slideKey());
}

bool AirQuestions::removingGroupChangesAir(const QString &songId, const QString &groupId) const
{
    return isLiveSong(songId) && m_live->currentSlide()->groupId == QUuid::fromString(groupId);
}

bool AirQuestions::removingStepChangesAir(const QString &songId, const QString &arrangementId, const QString &groupId) const
{
    if (!removingGroupChangesAir(songId, groupId))
        return false;
    const Song &song = m_live->song();
    const QUuid group = QUuid::fromString(groupId);
    return arrangementPlayed(song, m_live->item().arrangement) == arrangementPlayed(song, QUuid::fromString(arrangementId))
           && song.playOrder(m_live->item().arrangement).count(group) == 1;
}

void AirQuestions::update()
{
    const QStringList roles = liveRoles();
    QString quitTitle, quitMessage, offTitle, offMessage;
    if (!roles.isEmpty()) {
        QStringList names;
        for (const QString &role : roles)
            names << m_outputs->role(role).value("title").toString();
        quitTitle = QStringLiteral("Quit while %1 is on screen?").arg(whatsOn(roles));
        quitMessage = (roles.size() == 1 ? QStringLiteral("The %1 output closes, and its display goes back to the desktop.")
                                         : QStringLiteral("The %1 outputs close, and their displays go back to the desktop."))
                          .arg(QLocale(QLocale::English).createSeparatedList(names));
    }
    if (const QString audience = QStringLiteral("audience"); roles.contains(audience)) {
        const QString on = whatsOn({audience});
        offTitle = QStringLiteral("Turn off the audience output?");
        offMessage = QStringLiteral("%1 is on screen. The audience sees %2 until you turn the output back on.")
                         .arg(on.first(1).toUpper() + on.sliced(1), m_outputs->role(audience).value("offShows").toString());
    }
    m_quitTitle = quitTitle;
    m_quitMessage = quitMessage;
    m_audienceOffTitle = offTitle;
    m_audienceOffMessage = offMessage;
    ++m_revision;
    emit changed();
}

QStringList AirQuestions::liveRoles() const
{
    QStringList roles = m_outputs->roleNames();
    roles.removeIf([this](const QString &role) {
        if (!m_pattern->showsLive(role))
            return true;
        // The stage keeps a cleared slide up, dimmed, so it counts only while something is live on it.
        if (role != QLatin1String("stage") || layersUp())
            return false;
        const QList<RegionSource> boxes = m_stage->sources();
        const bool message = !m_live->stageMessage()->live().isNull() && boxes.contains(RegionSource::Message);
        const bool timer = !m_live->stageTimer()->live().isNull() && boxes.contains(RegionSource::Timer);
        return !message && !timer;
    });
    return roles;
}

QString AirQuestions::whatsOn(const QStringList &roles) const
{
    if (roles.contains("audience") && audienceCover(*m_live) == LiveState::Cover::Logo)
        return QStringLiteral("the logo");
    if (LiveMark::uncoveredStateOf(*m_live) != LiveMark::Cleared && !m_live->songTitle().isEmpty())
        return QStringLiteral("\"%1\"").arg(m_live->songTitle());
    if (!m_live->backgroundCleared() && !m_live->background().background.isNull())
        return QStringLiteral("a background");
    if (layersUp())   // left up by an earlier slide
        return QStringLiteral("text");
    return m_live->stageMessage()->live().isNull() ? QStringLiteral("a stage timer") : QStringLiteral("a stage message");
}

bool AirQuestions::layersUp() const
{
    return LiveMark::uncoveredOutputStateOf(*m_live) != LiveMark::Cleared;
}

bool AirQuestions::isLiveSong(const QString &songId) const
{
    // The live slide has a key only if it is a song's.
    return layersUp() && !m_live->slideKey().isEmpty() && songId == m_live->songId();
}
