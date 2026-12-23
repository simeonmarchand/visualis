#include "output/testpattern.h"

#include "background/backgroundplayer.h"
#include "live/livestate.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"
#include "output/stagelayout.h"

#include <QLocale>
#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

// These are in the order of TestPattern::Kind.
const QStringList kNames{"None", "Identify", "Focus grid", "Color bars", "Gray steps", "White"};

// Returns a list such as "Audience and Stage".
QString listed(const QStringList &names)
{
    return QLocale(QLocale::English).createSeparatedList(names);
}

// Whether any of the layer's boxes has text. An empty box draws nothing.
bool hasText(const Content &layer)
{
    return std::any_of(layer.regions.cbegin(), layer.regions.cend(), [](const ContentRegion &r) { return !r.text.isEmpty(); });
}

// What each output draws from the live state. These must match SlideImage, LivestreamDisplay and
// StageView.
bool audienceDrawsSomething(const LiveState &live)
{
    if (live.cover() != LiveState::Cover::None)   // a logo with no file shows black
        return live.cover() == LiveState::Cover::Logo && !live.logoSource().isEmpty();
    const Content content = live.content(), lowerThird = live.lowerThird();
    return (!live.textCleared() && (hasText(content) || !content.image.isEmpty()))
           || (!live.backgroundCleared() && !live.background().background.isNull())
           || (!live.lowerThirdCleared() && lowerThird.showsOnMain() && hasText(lowerThird));
}

bool livestreamDrawsSomething(const LiveState &live, const LivestreamLook &look)
{
    if (live.cover() != LiveState::Cover::None)
        return false;
    const Content lowerThird = live.lowerThird();
    return (look.showsLyrics() && !live.textCleared() && hasText(live.content()))
           || (!live.lowerThirdCleared() && lowerThird.showsOnLivestream() && hasText(lowerThird));
}

// Whether a stage box with this source draws something live. Black, the logo and cleared text matter
// only to the audience mirror. The other boxes keep showing the slide, dimmed when its text is cleared.
// This switch has no default, so a source it leaves out is a compile error (app/CMakeLists.txt).
bool stageBoxDrawsSomething(RegionSource source, const LiveState &live, const OutputController &outputs,
                            const BackgroundPlayer &player)
{
    switch (source) {
    case RegionSource::CurrentSlide: return !live.currentText().isEmpty();
    case RegionSource::CurrentSlideImage:
    case RegionSource::NextSlideImage: return live.hasSlide();
    case RegionSource::NextSlide:   // at the end, it says so
        return live.hasSlide() && (live.nextSlideIndex() < 0 || !live.nextText().isEmpty());
    case RegionSource::AudienceOutput: return !outputs.turnedOff().contains("audience") && audienceDrawsSomething(live);
    case RegionSource::ItemTitle: return !live.songTitle().isEmpty();
    case RegionSource::GroupName: return !live.groupLabel().isEmpty();
    case RegionSource::NextSlideGroup: return !live.nextSlideGroupLabel().isEmpty();
    case RegionSource::NextArrangementGroup: return !live.nextArrangementGroupLabel().isEmpty();
    case RegionSource::Notes: return !live.currentNotes().isEmpty();
    case RegionSource::NextSlideNotes: return !live.nextSlideNotes().isEmpty();
    case RegionSource::Message: return !live.stageMessage()->live().isNull();
    case RegionSource::Timer: return !live.stageTimer()->live().isNull();
    case RegionSource::ItemTime: return !live.itemTiming().isNull();
    case RegionSource::VideoTimeLeft: return !player.timeLeft().isEmpty();
    case RegionSource::Clock:
    case RegionSource::FixedText:
    case RegionSource::Unknown: return false;
    }
    return false;
}

} // namespace

TestPattern::TestPattern(OutputController *outputs, LiveState *live, StageLayout *stage, LivestreamLook *livestream,
                         BackgroundPlayer *player, QObject *parent)
    : QObject(parent)
    , m_outputs(outputs)
    , m_live(live)
    , m_stage(stage)
    , m_livestream(livestream)
    , m_player(player)
{
    connect(live, &LiveState::slideWentLive, this, &TestPattern::stop);
    connect(live, &LiveState::allCleared, this, &TestPattern::stop);
    const auto outputsChanged = [this] {
        if (m_kind != None)
            emit changed();
    };
    connect(outputs, &OutputController::placementChanged, this, outputsChanged);
    connect(outputs, &OutputController::turnedOffChanged, this, outputsChanged);
}

TestPattern *TestPattern::create(QQmlEngine *qml, QJSEngine *)
{
    return new TestPattern(qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"),
                           qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"),
                           qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout"),
                           qml->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook"),
                           qml->singletonInstance<BackgroundPlayer *>("Visualis.Ui", "BackgroundPlayer"));
}

void TestPattern::choose(Kind kind, const QString &role)
{
    if (kind < None || kind >= kNames.size()) {
        qCWarning(lcOutput) << "no test pattern" << int(kind);
        return;
    }
    if (!role.isEmpty() && (!m_outputs || m_outputs->role(role).isEmpty())) {
        qCWarning(lcOutput).noquote() << "no output" << role << "for a test pattern";
        return;
    }
    if (kind == m_kind && role == m_role)
        return;
    if (kind != None)
        qCInfo(lcOutput).noquote() << "test pattern:" << kNames[kind] << "on" << (role.isEmpty() ? "all outputs" : role);
    else if (m_kind != None)
        qCInfo(lcOutput) << "test pattern ended";
    m_kind = kind;
    m_role = role;
    emit changed();
}

void TestPattern::stop()
{
    choose(None, m_role);
}

QString TestPattern::question(Kind kind, const QString &role) const
{
    if (kind == None || !m_outputs)
        return {};
    QStringList asking = role.isEmpty() ? m_outputs->roleNames() : QStringList{role};
    asking.removeIf([this](const QString &r) {
        return covers(r) || !m_outputs->isShowing(r) || !drawsSomething(r);
    });
    if (asking.isEmpty())
        return {};
    return QStringLiteral("The %1 will see the pattern instead of what's on now.").arg(listed(asking));
}

bool TestPattern::drawsSomething(const QString &role) const
{
    if (!m_outputs || !m_live || !m_stage || !m_livestream || !m_player)
        return false;
    if (role == QLatin1String("audience"))
        return audienceDrawsSomething(*m_live);
    if (role == QLatin1String("livestream"))
        return livestreamDrawsSomething(*m_live, *m_livestream);
    const QList<RegionSource> boxes = m_stage->sources();
    return std::any_of(boxes.cbegin(), boxes.cend(), [this](RegionSource source) {
        return stageBoxDrawsSomething(source, *m_live, *m_outputs, *m_player);
    });
}

QVariantList TestPattern::kinds() const
{
    QVariantList list;
    for (int i = 0; i < kNames.size(); ++i)
        list.append(QVariantMap{{"kind", i}, {"name", kNames[i]}});
    return list;
}

QStringList TestPattern::coveredRoles() const
{
    QStringList roles = m_outputs ? m_outputs->roleNames() : QStringList();
    roles.removeIf([this](const QString &role) { return !covers(role); });
    return roles;
}

QStringList TestPattern::shownOn() const
{
    QStringList roles = coveredRoles();
    roles.removeIf([this](const QString &role) { return !m_outputs->isShowing(role); });
    return roles;
}

QString TestPattern::status() const
{
    if (m_kind == None)
        return {};
    QStringList titles;
    for (const QString &role : shownOn())
        titles << m_outputs->role(role).value("title").toString();
    const QString pattern = QStringLiteral("The %1 test pattern is ").arg(kNames[m_kind]);
    return pattern + (titles.isEmpty() ? QStringLiteral("on, but no output it's for is showing.")
                                       : QStringLiteral("up on %1.").arg(listed(titles)));
}
