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

#include <algorithm>

using namespace visualis;

AirQuestions::AirQuestions(const OutputContent &content, TestPattern *pattern, std::function<bool()> sessionEnding,
                           QObject *parent)
    : QObject(parent)
    , m_content(content)
    , m_pattern(pattern)
    , m_sessionEnding(std::move(sessionEnding))
{
    const LiveState *live = content.live;
    connect(live, &LiveState::changed, this, &AirQuestions::update);
    connect(live->stageMessage(), &StageMessageState::changed, this, &AirQuestions::update);
    connect(live->stageTimer(), &StageTimerState::changed, this, &AirQuestions::update);
    connect(live->props(), &PropState::changed, this, &AirQuestions::update);
    connect(content.outputs, &OutputController::placementChanged, this, &AirQuestions::update);
    connect(content.outputs, &OutputController::turnedOffChanged, this, &AirQuestions::update);
    connect(pattern, &TestPattern::changed, this, &AirQuestions::update);
    connect(content.stage, &StageLayout::changed, this, &AirQuestions::update);
    connect(content.livestream, &LivestreamLook::changed, this, &AirQuestions::update);
    qApp->installEventFilter(this);
    update();
}

AirQuestions *AirQuestions::create(QQmlEngine *qml, QJSEngine *)
{
    const OutputContent content{qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"),
                                qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                                qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout"),
                                qml->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook"),
                                qml->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer")};
    return new AirQuestions(content, qml->singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern"),
                            systemIsEndingSession);
}

bool AirQuestions::requestQuit()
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
    if (event->type() != QEvent::Quit || watched != qApp || requestQuit())
        return QObject::eventFilter(watched, event);
    event->ignore();   // tells macOS that the app isn't quitting
    return true;
}

void AirQuestions::update()
{
    const QStringList roles = liveRoles();
    QString quitTitle, quitMessage, offTitle, offMessage;
    if (!roles.isEmpty()) {
        QStringList names;
        for (const QString &role : roles)
            names << m_content.outputs->role(role).value("title").toString();
        quitTitle = QStringLiteral("Quit while %1 is on screen?").arg(whatsOn(roles));
        quitMessage = (roles.size() == 1 ? QStringLiteral("The %1 output closes, and its display goes back to the desktop.")
                                         : QStringLiteral("The %1 outputs close, and their displays go back to the desktop."))
                          .arg(QLocale(QLocale::English).createSeparatedList(names));
    }
    if (const QString audience = QStringLiteral("audience"); roles.contains(audience)) {
        const QString on = whatsOn({audience});
        offTitle = QStringLiteral("Turn off the audience output?");
        offMessage = QStringLiteral("%1 is on screen. The audience sees %2 until you turn the output back on.")
                         .arg(on.first(1).toUpper() + on.sliced(1), m_content.outputs->role(audience).value("offShows").toString());
    }
    m_quitTitle = quitTitle;
    m_quitMessage = quitMessage;
    m_audienceOffTitle = offTitle;
    m_audienceOffMessage = offMessage;
    emit changed();
}

QStringList AirQuestions::liveRoles() const
{
    if (!m_content.outputs || !m_pattern)   // the engine is being destroyed
        return {};
    QStringList roles = m_content.outputs->roleNames();
    roles.removeIf([this](const QString &role) {
        return m_pattern->covers(role) || !m_content.outputs->isShowing(role) || !m_content.hasSomethingLive(role);
    });
    return roles;
}

QString AirQuestions::whatsOn(const QStringList &roles) const
{
    const LiveState &live = *m_content.live;
    if (roles.contains("audience") && audienceCover(live) == LiveState::Cover::Logo)
        return QStringLiteral("the logo");
    // A lower third that goes only to the livestream isn't what the audience sees, and neither is a blank
    // slide, which still counts as live.
    const bool audienceOnly = roles == QStringList{"audience"};
    const auto shows = [audienceOnly, &live](LiveMark::State state) {
        return audienceOnly ? state == LiveMark::Live && audienceDrawsLayers(live) : state != LiveMark::Cleared;
    };
    if (shows(LiveMark::uncoveredStateOf(live)) && !live.songTitle().isEmpty())
        return QStringLiteral("\"%1\"").arg(live.songTitle());
    if (!live.backgroundCleared() && !live.background().background.isNull())
        return QStringLiteral("a background");
    if (shows(LiveMark::uncoveredLayersStateOf(live)))   // left up by an earlier slide
        return QStringLiteral("text");
    if (std::ranges::any_of(roles, [this](const QString &role) { return m_content.showsProps(role); })) {
        return live.props()->count() == 1 ? QStringLiteral("the prop \"%1\"").arg(live.props()->live().first().prop.name)
                                          : QStringLiteral("a prop");
    }
    return live.stageMessage()->live().isNull() ? QStringLiteral("a stage timer") : QStringLiteral("a stage message");
}
