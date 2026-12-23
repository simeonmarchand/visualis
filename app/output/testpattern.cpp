#include "output/testpattern.h"

#include "live/livestate.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"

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

// Whether the output `role` draws anything live now. This must match what StageView, SlideImage and
// LivestreamDisplay draw.
bool showsSomething(const QString &role, const LiveState &live, const LivestreamLook &livestream)
{
    // The stage still shows the slide, dimmed, when its text is cleared. Black and the logo don't cover it.
    if (role == QLatin1String("stage"))
        return live.hasSlide() || !live.stageMessage()->live().isNull() || !live.stageTimer()->live().isNull();

    const bool audience = role == QLatin1String("audience");
    if (live.cover() != LiveState::Cover::None)
        return audience && live.cover() == LiveState::Cover::Logo;
    const Content content = live.content(), lowerThird = live.lowerThird();
    if (!live.lowerThirdCleared() && hasText(lowerThird)
        && (audience ? lowerThird.showsOnMain() : lowerThird.showsOnLivestream()))
        return true;
    const bool showsText = !live.textCleared() && hasText(content);
    if (!audience)
        return showsText && livestream.showsLyrics();
    return showsText || (!live.textCleared() && !content.image.isEmpty())
           || (!live.backgroundCleared() && !live.background().background.isNull());
}

} // namespace

TestPattern::TestPattern(OutputController *outputs, LiveState *live, LivestreamLook *livestream, QObject *parent)
    : QObject(parent)
    , m_outputs(outputs)
    , m_live(live)
    , m_livestream(livestream)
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
                           qml->singletonInstance<LivestreamLook *>("Visualis.Ui", "LivestreamLook"));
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
    if (kind == None || !m_outputs || !m_live || !m_livestream)
        return {};
    QStringList asking = role.isEmpty() ? m_outputs->roleNames() : QStringList{role};
    asking.removeIf([this](const QString &r) {
        return covers(r) || !m_outputs->isShowing(r) || !showsSomething(r, *m_live, *m_livestream);
    });
    if (asking.isEmpty())
        return {};
    return QStringLiteral("The %1 will see the pattern instead of what's on now.").arg(listed(asking));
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
