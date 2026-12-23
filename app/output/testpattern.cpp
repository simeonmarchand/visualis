#include "output/testpattern.h"

#include "live/livestate.h"
#include "output/livestreamlook.h"
#include "output/outputcontroller.h"

#include <QLocale>
#include <QQmlEngine>

using namespace visualis;

namespace {

// In TestPattern::Kind's order.
const QStringList kNames{"None", "Identify", "Focus grid", "Color bars", "Gray steps", "White"};

// "Audience and Stage"
QString listed(const QStringList &names)
{
    return QLocale(QLocale::English).createSeparatedList(names);
}

QStringList allRoles(const OutputController &outputs)
{
    QStringList roles;
    for (const QVariant &r : outputs.roles())
        roles << r.toMap().value("role").toString();
    return roles;
}

// What the output `role` draws from the live state now.
enum class OnAir { Nothing, Slide, Other };

OnAir onAir(const QString &role, const LiveState &live, const LivestreamLook &livestream)
{
    if (role == QLatin1String("stage")) {   // black and the logo don't cover the stage
        if (live.hasSlide() && !live.textCleared())
            return OnAir::Slide;
        return live.stageMessage()->live().isNull() && live.stageTimer()->live().isNull() ? OnAir::Nothing : OnAir::Other;
    }
    const bool audience = role == QLatin1String("audience");
    if (live.cover() != LiveState::Cover::None)
        return audience && live.cover() == LiveState::Cover::Logo ? OnAir::Other : OnAir::Nothing;
    const Content lowerThird = live.lowerThird();
    const bool shows = audience
        ? live.hasContent() || (!live.background().background.isNull() && !live.backgroundCleared())
              || (live.hasLowerThird() && lowerThird.showsOnMain())
        : (live.hasContent() && livestream.showsLyrics()) || (live.hasLowerThird() && lowerThird.showsOnLivestream());
    if (!shows)
        return OnAir::Nothing;
    return live.hasSlide() ? OnAir::Slide : OnAir::Other;
}

} // namespace

TestPattern::TestPattern(OutputController *outputs, LiveState *live, LivestreamLook *livestream, QObject *parent)
    : QObject(parent)
    , m_outputs(outputs)
    , m_live(live)
    , m_livestream(livestream)
{
    connect(live, &LiveState::slideWentLive, this, &TestPattern::stop);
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
    const QStringList covered = coveredRoles();
    QStringList asking;
    bool onlySlides = true;
    for (const QString &r : role.isEmpty() ? allRoles(*m_outputs) : QStringList{role}) {
        if (covered.contains(r) || !m_outputs->isShowing(r))
            continue;
        const OnAir now = onAir(r, *m_live, *m_livestream);
        if (now == OnAir::Nothing)
            continue;
        asking << r;
        onlySlides = onlySlides && now == OnAir::Slide;
    }
    if (asking.isEmpty())
        return {};
    return QStringLiteral("The %1 will see the pattern instead of %2.")
        .arg(listed(asking), onlySlides ? QStringLiteral("the slide") : QStringLiteral("what's on now"));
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
    if (m_kind == None || !m_outputs)
        return {};
    return m_role.isEmpty() ? allRoles(*m_outputs) : QStringList{m_role};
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
