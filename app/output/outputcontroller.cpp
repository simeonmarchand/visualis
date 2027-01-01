#include "output/outputcontroller.h"
#include "output/platformdisplay.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSettings>

#include <cmath>

using namespace visualis;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(lcOutput, "visualis.output")

namespace {

struct Role
{
    QString role;
    QString title;
    // Takes a free display until the operator chooses one.
    bool takesFreeDisplay;
    // What its display shows while the output is off (#422). It completes the sentence
    // "its display shows …".
    QString offShows;
};

// The livestream output (#386) waits until the operator chooses a display for it, because a spare
// display may be a lobby screen, not the stream encoder. When off, it shows its own background,
// because black over a keyed stream would hide the camera.
const QList<Role> kRoleTable{
    {"audience", "Audience", true, "black"},
    {"stage", "Stage", true, "black"},
    {"livestream", "Livestream", false, "only its background"},
};

QStringList rolesWhere(bool (*keep)(const Role &))
{
    QStringList roles;
    for (const Role &r : kRoleTable) {
        if (keep(r))
            roles.append(r.role);
    }
    return roles;
}

const QStringList kRoles = rolesWhere([](const Role &) { return true; });
const QStringList kDefaultedRoles = rolesWhere([](const Role &r) { return r.takesFreeDisplay; });

QVariantMap roleMap(const Role &r)
{
    return {{"role", r.role}, {"title", r.title}, {"takesFreeDisplay", r.takesFreeDisplay}, {"offShows", r.offShows}};
}
const QString kNotConnected = QStringLiteral("its display isn't connected");
// The shape of the output's last display. It is saved for the next launch (#509, #437).
QString aspectKey(const QString &role) { return "outputs/" + role + "-aspect"; }

// About 2 s with no display change: long enough to ride out a monitor that reconnects
// every second after wake (#4), short enough that a replug feels prompt.
constexpr auto kSettleTime = 2s;

QString describe(const QScreen *s)
{
    return QStringLiteral("%1 (%2x%3)").arg(s->name()).arg(s->geometry().width()).arg(s->geometry().height());
}

QString refOf(const DisplayInfo &d)
{
    return QStringLiteral("%1@%2,%3").arg(d.key).arg(d.geometry.x()).arg(d.geometry.y());
}

QString sizeLabel(const DisplayInfo &d)
{
    return QStringLiteral("%1 (%2x%3)").arg(d.name).arg(d.geometry.width()).arg(d.geometry.height());
}

// Identical displays get their position in the name: "W156F1 (1920x1080), left".
QString labelOf(const DisplayInfo &d, const QList<DisplayInfo> &displays)
{
    QList<int> xs;
    for (const DisplayInfo &other : displays) {
        if (other.key == d.key)
            xs.append(other.geometry.x());
    }
    if (xs.size() < 2)
        return sizeLabel(d);
    std::sort(xs.begin(), xs.end());
    const int n = int(xs.indexOf(d.geometry.x()));
    if (xs.size() == 2)
        return sizeLabel(d) + (n == 0 ? ", left" : ", right");
    return sizeLabel(d) + QStringLiteral(", %1 of %2 from left").arg(n + 1).arg(xs.size());
}

} // namespace

OutputController::OutputController(QObject *parent)
    : QObject(parent)
    , m_settle(kSettleTime)
{
    QSettings settings;
    for (const QString &role : kRoles) {
        const qreal aspect = settings.value(aspectKey(role)).toReal();
        m_aspects[role] = std::isfinite(aspect) && aspect > 0 ? aspect : 16.0 / 9.0;
        const QString key = settings.value("outputs/" + role).toString();
        if (!key.isEmpty())
            m_choices[role] = {key, settings.value("outputs/" + role + "-position").toPoint()};
    }
    m_confirmedIdentical = settings.value("outputs/confirmed-identical").toStringList();

    connect(&m_settle, &DisplaySettle::settlingChanged, this, [this](bool settling) {
        qCInfo(lcOutput) << (settling ? "displays settling" : "displays settled");
        emit settlingChanged();
    });
    connect(&m_settle, &DisplaySettle::settled, this, [this] {
        rereadKeys();
        placeAll();
        emit displaysChanged();
    });

    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen *s) {
        watchScreen(s);
        // The name arrives a moment later with a geometry change, so this isn't final.
        onDisplaysChanged("added", s, readKey(s));
    });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &OutputController::onScreenRemoved);
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this,
            [this](QScreen *s) { onDisplaysChanged("primary changed", s, readKey(s)); });
    for (QScreen *s : QGuiApplication::screens()) {
        watchScreen(s);
        qCInfo(lcOutput).noquote() << "display present:" << describe(s) << "key" << readKey(s);
    }
}

void OutputController::watchScreen(QScreen *screen)
{
    connect(screen, &QScreen::geometryChanged, this,
            [this, screen] { onDisplaysChanged("changed", screen, readKey(screen)); });
}

void OutputController::setOperatorWindow(QQuickWindow *window)
{
    m_operator = window;
    // If the operator moves their window onto an output's display, that output must get out
    // of the way now, not after a settle.
    connect(window, &QWindow::screenChanged, this, [this] {
        if (!m_settle.isSettling())
            placeAll();
        emit displaysChanged();
    });
}

void OutputController::addOutput(const QString &role, QQuickWindow *window)
{
    m_outputs[role] = window;
    auto *probe = new LatencyProbe(window, role, this);
    connect(probe, &LatencyProbe::measured, this, &OutputController::latencyMeasured);
    m_probes.append(probe);
    if (!m_settle.isSettling())
        placeAll();
}

void OutputController::markCommand(const QString &command)
{
    for (LatencyProbe *probe : std::as_const(m_probes))
        probe->arm(command);
}

void OutputController::assign(const QString &role, const QString &ref)
{
    const QList<DisplayInfo> displays = currentDisplays();
    const auto it = std::find_if(displays.cbegin(), displays.cend(), [&](const DisplayInfo &d) { return refOf(d) == ref; });
    if (it == displays.cend()) {
        qCWarning(lcOutput).noquote() << "assign" << role << ": no display" << ref;   // unplugged meanwhile
        emit placementChanged();
        return;
    }
    // A role that had this display loses it, whether the operator chose it or it was a default.
    const QMap<QString, DisplayChoice> kept =
        withDisplayChosen(placementChoices(), role, {it->key, it->geometry.topLeft()}, displays);
    m_choices.removeIf([&](const auto &c) { return !kept.contains(c.key()); });
    m_defaults.removeIf([&](const auto &c) { return !kept.contains(c.key()); });
    m_choices[role] = kept.value(role);
    m_defaults.remove(role);
    saveChoices();
    qCInfo(lcOutput).noquote() << "assign" << role << "->" << ref;
    // Picking a display while identical ones are connected is the operator telling them apart.
    if (!identicalDisplays().isEmpty())
        confirmIdenticalDisplays();
    if (m_settle.isSettling())
        emit placementChanged();   // placed once the displays settle
    else
        placeAll();
}

void OutputController::confirmIdenticalDisplays()
{
    for (const QString &key : sharedKeys(currentDisplays())) {
        if (!m_confirmedIdentical.contains(key))
            m_confirmedIdentical.append(key);
    }
    QSettings().setValue("outputs/confirmed-identical", m_confirmedIdentical);
    emit displaysChanged();
}

void OutputController::unassign(const QString &role)
{
    if (!m_choices.remove(role))
        return;
    saveChoices();
    qCInfo(lcOutput).noquote() << "unassign" << role;
    // An output that takes no free display hides now, and its toolbar pill hides too. If it stayed
    // off, it would come back off, unseen, when the operator next chooses a display for it.
    if (!kDefaultedRoles.contains(role))
        setTurnedOff(role, false);
    if (m_settle.isSettling())
        emit placementChanged();   // hidden once the displays settle
    else
        placeAll();
}

QVariantList OutputController::roles() const
{
    QVariantList list;
    for (const Role &r : kRoleTable)
        list.append(roleMap(r));
    return list;
}

QStringList OutputController::roleNames() const
{
    return kRoles;
}

QList<visualis::OutputCheck> OutputController::outputChecks() const
{
    QList<visualis::OutputCheck> outputs;
    for (const Role &r : kRoleTable) {
        outputs.append({.title = r.title,
                        .placement = m_placements.value(r.role),
                        .takesFreeDisplay = r.takesFreeDisplay,
                        .turnedOff = m_turnedOff.contains(r.role),
                        .offShows = r.offShows});
    }
    return outputs;
}

QVariantMap OutputController::role(const QString &name) const
{
    for (const Role &r : kRoleTable) {
        if (r.role == name)
            return roleMap(r);
    }
    return {};
}

QStringList OutputController::chosen() const
{
    QStringList roles;
    for (const QString &role : kRoles) {
        if (m_choices.contains(role))
            roles.append(role);
    }
    return roles;
}

void OutputController::setTurnedOff(const QString &role, bool off)
{
    if (!kRoles.contains(role)) {
        qCWarning(lcOutput).noquote() << "no output" << role << "to turn on or off";
        return;
    }
    if (m_turnedOff.contains(role) == off)
        return;
    if (off)
        m_turnedOff.append(role);
    else
        m_turnedOff.removeAll(role);
    qCInfo(lcOutput).noquote() << role << (off ? "turned off" : "turned on");
    emit turnedOffChanged();
}

void OutputController::toggle(const QString &role)
{
    setTurnedOff(role, !m_turnedOff.contains(role));
}

QStringList OutputController::identicalDisplays()
{
    const QList<DisplayInfo> displays = currentDisplays();
    QStringList names;
    for (const QString &key : sharedKeys(displays)) {
        if (m_confirmedIdentical.contains(key))
            continue;
        for (const DisplayInfo &d : displays) {
            if (d.key == key) {
                names.append(d.name);
                break;
            }
        }
    }
    return names;
}

void OutputController::saveChoices() const
{
    // Only explicit choices are saved; defaults are recomputed each session.
    QSettings settings;
    for (const QString &r : kRoles) {
        if (m_choices.contains(r)) {
            settings.setValue("outputs/" + r, m_choices.value(r).key);
            settings.setValue("outputs/" + r + "-position", m_choices.value(r).position);
        } else {
            settings.remove("outputs/" + r);
            settings.remove("outputs/" + r + "-position");
        }
    }
}

QMap<QString, DisplayChoice> OutputController::placementChoices() const
{
    QMap<QString, DisplayChoice> choices = m_defaults;
    choices.insert(m_choices);
    return choices;
}

QScreen *OutputController::operatorScreen() const
{
    return m_operator && m_operator->screen() ? m_operator->screen() : QGuiApplication::primaryScreen();
}

QString OutputController::readKey(const QScreen *screen)
{
    m_keys.update(screen, displayKey(screen));
    return keyOf(screen);
}

QString OutputController::keyOf(const QScreen *screen)
{
    if (!m_keys.has(screen)) {
        m_keys.fill(screen, displayKey(screen));
        if (m_keys.has(screen))
            qCInfo(lcOutput).noquote() << "display" << describe(screen) << "key" << screen->name() << "->"
                                       << m_keys.key(screen, screen->name());
    }
    return m_keys.key(screen, screen->name());
}

void OutputController::rereadKeys()
{
    const QList<QScreen *> screens = QGuiApplication::screens();
    QList<std::pair<const QObject *, std::optional<QString>>> reads;
    QStringList before;
    for (const QScreen *s : screens) {
        before.append(keyOf(s));
        reads.append({s, displayKey(s)});
    }
    m_keys.updateAll(reads);
    for (qsizetype i = 0; i < screens.size(); ++i) {
        if (const QString after = keyOf(screens[i]); after != before[i])
            qCInfo(lcOutput).noquote() << "display" << describe(screens[i]) << "key" << before[i] << "->" << after;
    }
}

QList<DisplayInfo> OutputController::currentDisplays()
{
    const QScreen *op = operatorScreen();
    QList<DisplayInfo> list;
    for (QScreen *s : QGuiApplication::screens())
        list.append(DisplayInfo{keyOf(s), s->name(), s->geometry(), s == op});
    return list;
}

QVariantList OutputController::displays()
{
    const QList<DisplayInfo> all = currentDisplays();
    QVariantList list;
    for (const DisplayInfo &d : all) {
        if (!d.isOperator)
            list.append(QVariantMap{{"ref", refOf(d)}, {"label", labelOf(d, all)}});
    }
    return list;
}

QVariantMap OutputController::assignments() const
{
    QVariantMap map;
    for (const QString &role : kRoles) {
        const OutputPlacement p = m_placements.value(role);
        map[role] = p.status == OutputPlacement::Status::Placed ? refOf(p.display) : QString();
    }
    return map;
}

QVariantMap OutputController::displayChoices()
{
    QVariantList displayed;
    for (const QVariant &display : displays())
        displayed.append(QVariantMap{{"id", display.toMap().value("ref")}, {"name", display.toMap().value("label")}});
    QVariantMap map;
    for (const Role &r : kRoleTable) {
        QVariantList choices = displayed;
        if (!r.takesFreeDisplay)
            choices.prepend(QVariantMap{{"id", QString()}, {"name", tr("None")}});
        map[r.role] = choices;
    }
    return map;
}

QVariantMap OutputController::displayChoice() const
{
    const QVariantMap assigned = assignments();
    QVariantMap map;
    for (const Role &r : kRoleTable) {
        const QString ref = assigned.value(r.role).toString();
        const bool none = !r.takesFreeDisplay && !m_choices.contains(r.role);
        map[r.role] = none || !ref.isEmpty() ? QVariant(none ? QString() : ref) : QVariant();
    }
    return map;
}

QVariantMap OutputController::otherDisplayUsers() const
{
    QVariantMap map;
    for (const Role &role : kRoleTable) {
        QVariantMap users;
        for (const Role &other : kRoleTable) {
            const OutputPlacement p = m_placements.value(other.role);
            if (other.role != role.role && p.isPlaced())
                users[refOf(p.display)] = other.title;
        }
        map[role.role] = users;
    }
    return map;
}

void OutputController::chooseDisplay(const QString &role, const QString &id)
{
    if (id.isEmpty())
        unassign(role);
    else
        assign(role, id);
}

QStringList OutputController::onDisplay() const
{
    QStringList roles;
    for (const QString &role : kRoles) {
        if (m_placements.value(role).isPlaced())
            roles.append(role);
    }
    return roles;
}

void OutputController::onDisplaysChanged(const char *what, QScreen *screen, const QString &key)
{
    qCInfo(lcOutput).noquote() << "display" << what << describe(screen) << "key" << key;
    m_settle.changed();
}

void OutputController::onScreenRemoved(QScreen *screen)
{
    // Qt moves a removed display's windows to another display, possibly the operator's.
    // Hide them first; where they go next is decided once the displays settle.
    for (auto it = m_outputs.cbegin(); it != m_outputs.cend(); ++it) {
        QQuickWindow *window = it.value();
        if (window && window->isVisible() && window->screen() == screen) {
            m_placements[it.key()] = {OutputPlacement::Status::DisplayMissing, {}};
            place(it.key(), window, m_placements.value(it.key()));
        }
    }
    updateSleepBlocker();
    emit placementChanged();
    onDisplaysChanged("removed", screen, m_keys.take(screen, screen->name()));
}

void OutputController::placeAll()
{
    const QList<DisplayInfo> displays = currentDisplays();
    // Defaults aren't saved. Until the operator chooses a display, an output keeps its default display
    // for the session and waits for it if it's unplugged. An output with no default takes the next
    // free display, including one plugged in later.
    const QMap<QString, DisplayChoice> choices = withDefaultDisplays(kDefaultedRoles, placementChoices(), displays);
    for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
        if (!m_choices.contains(it.key()))
            m_defaults.insert(it.key(), it.value());
    }
    m_placements = placeOutputs(kRoles, choices, displays, kDefaultedRoles);
    if (const QStringList shared = sharedKeys(displays); shared != m_loggedShared) {
        m_loggedShared = shared;
        if (!shared.isEmpty())
            qCInfo(lcOutput).noquote() << "identical displays:" << identicalDisplays().join(", ");
    }
    for (const QString &role : kRoles) {
        if (QQuickWindow *window = m_outputs.value(role))
            place(role, window, m_placements.value(role));
    }
    updateSleepBlocker();
    emit placementChanged();
}

void OutputController::place(const QString &role, QQuickWindow *window, const OutputPlacement &p)
{
    const QString status = placementText(p, kDefaultedRoles.contains(role));
    switch (p.status) {
    case OutputPlacement::Status::Placed:
    case OutputPlacement::Status::PlacedInstead:
        break;
    case OutputPlacement::Status::NoDisplayChosen:
        window->hide();
        setStatus(role, status);
        return;
    case OutputPlacement::Status::DisplayMissing:
        window->hide();
        setStatus(role, status, kNotConnected);
        return;
    case OutputPlacement::Status::OperatorScreen:
        window->hide();
        setStatus(role, status, QStringLiteral("its display is the operator screen"));
        return;
    }

    const QList<QScreen *> screens = QGuiApplication::screens();
    const auto it = std::find_if(screens.cbegin(), screens.cend(),
                                 [&](QScreen *s) { return s->geometry() == p.display.geometry; });
    if (it == screens.cend())
        return;
    const bool moved = !window->isVisible() || window->screen() != *it || window->geometry() != (*it)->geometry();
    window->setScreen(*it);
    window->setGeometry((*it)->geometry());
    if (const QRect g = (*it)->geometry(); !g.isEmpty()) {
        const qreal aspect = qreal(g.width()) / g.height();
        if (aspect != m_aspects.value(role).toReal())
            QSettings().setValue(aspectKey(role), aspect);
        m_aspects[role] = aspect;
    }
    window->show();
    raiseAboveMenuBar(window);
    setStatus(role, status);
    if (moved)
        qCInfo(lcOutput).noquote() << role << "placed on" << describe(*it);
}

void OutputController::updateSleepBlocker()
{
    const bool anyShowing = std::any_of(m_outputs.cbegin(), m_outputs.cend(),
                                        [](const QPointer<QQuickWindow> &w) { return w && w->isVisible(); });
    if (anyShowing == m_sleepBlocker.isActive())
        return;
    if (!m_sleepBlocker.setActive(anyShowing))
        qCWarning(lcOutput) << "the system refused to keep the displays awake; they may sleep mid-service";
    else
        qCInfo(lcOutput) << (anyShowing ? "keeping displays awake: an output is showing"
                                        : "displays may sleep: no output is showing");
}

QVariantList OutputController::missingOutputs() const
{
    QVariantList missing;
    for (const QString &role : kRoles) {
        if (m_missing.contains(role))
            missing << QVariantMap{{"role", role}, {"reason", m_missing.value(role)}};
    }
    return missing;
}

void OutputController::setStatus(const QString &role, const QString &status, const QString &missingReason)
{
    if (missingReason.isEmpty())
        m_missing.remove(role);
    else
        m_missing.insert(role, missingReason);
    if (m_status.value(role).toString() == status)
        return;
    m_status[role] = status;
    qCInfo(lcOutput).noquote() << role + ":" << status;
}
