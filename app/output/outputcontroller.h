#pragma once

#include "live/preservicecheck.h"
#include "output/displaykeys.h"
#include "output/displayplacement.h"
#include "output/displaysettle.h"
#include "output/latencyprobe.h"
#include "output/platformdisplay.h"

#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

Q_DECLARE_LOGGING_CATEGORY(lcOutput)

class QScreen;

// Keeps the audience, stage and livestream output windows borderless, each on its chosen display.
// Choices are saved by display identity, so they survive restarts, replugs, and the OS renumbering
// displays (plan 5.5). An output is never put on the operator screen; when its display is
// missing it hides until that same display returns.
//
// Display changes wait for the setup to settle before outputs move (DisplaySettle), except
// that an output whose display goes away hides at once, so it can't land on the operator
// screen in the meantime.
class OutputController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Displays an output can go on: every connected display except the operator screen,
    // as {ref, label}. A ref names one connected display, even among identical ones.
    Q_PROPERTY(QVariantList displays READ displays NOTIFY displaysChanged)
    // Every output, in order, as {role, title, takesFreeDisplay, offShows}. `takesFreeDisplay` is
    // false for the livestream (#386), which shows only once a display is chosen for it. `offShows`
    // completes the sentence "its display shows …" for an output that's turned off.
    Q_PROPERTY(QVariantList roles READ roles CONSTANT)
    // Roles whose output is on a display, either its chosen display or a stand-in. Code that
    // reports whether an output is showing reads this.
    Q_PROPERTY(QStringList onDisplay READ onDisplay NOTIFY placementChanged)
    // Roles the operator chose a display for, whether connected or not. Defaults aren't included.
    // Until the operator chooses, the audience and stage take a free display, and the livestream
    // output (#386) isn't used.
    Q_PROPERTY(QStringList chosen READ chosen NOTIFY placementChanged)
    // These give the displays that the operator can choose for each output, and the current choice, by role (#572).
    // The pickers on the Displays page and the toolbar's menus use them. `displayChoices` has a list of {id, name} for
    // each role. An output that doesn't take a free display has None first, with the id "". The displays come after it.
    // `displayChoice` has the id of the current choice. The id is undefined while the chosen display is missing or the
    // output is on a stand-in display.
    Q_PROPERTY(QVariantMap displayChoices READ displayChoices NOTIFY displaysChanged)
    Q_PROPERTY(QVariantMap displayChoice READ displayChoice NOTIFY placementChanged)
    // For each role, the displays that other outputs are on, as {id: the output's title}. An output that's turned off
    // keeps its display. The toolbar doesn't offer these displays, because choosing one takes it from that output.
    Q_PROPERTY(QVariantMap otherDisplayUsers READ otherDisplayUsers NOTIFY placementChanged)
    // Role -> a line for the operator, e.g. "On W156F1" or "Waiting: display not connected".
    Q_PROPERTY(QVariantMap status READ status NOTIFY placementChanged)
    Q_PROPERTY(bool settling READ settling NOTIFY settlingChanged)
    // True while an output is showing, so the displays are kept from sleeping (#26).
    Q_PROPERTY(bool keepingDisplaysAwake READ keepingDisplaysAwake NOTIFY placementChanged)
    // Names of identical connected displays (same identity, told apart only by position)
    // that the operator hasn't yet confirmed are on the right outputs.
    Q_PROPERTY(QStringList identicalDisplays READ identicalDisplays NOTIFY displaysChanged)
    // {role, reason}: outputs whose chosen display can't be used, so they aren't showing; a
    // warning for the operator. `reason` finishes "Audience isn't showing: …", e.g. "its display
    // isn't connected". Not a role that was never given a display and has none free.
    Q_PROPERTY(QVariantList missingOutputs READ missingOutputs NOTIFY placementChanged)
    // Roles the operator turned off (#422). An output that's off stays on its display and shows
    // black, so the display never shows the desktop. Off is set per output, unlike go to black
    // (#360), which is part of the live state. Off isn't saved, so a relaunch turns every output back on.
    Q_PROPERTY(QStringList turnedOff READ turnedOff NOTIFY turnedOffChanged)
    // The audience display's width divided by its height. The stage's picture boxes use this shape
    // (#392). While the audience output waits for its display, this is the ratio of the last display
    // it was on. It is 16:9 until the audience output has first been on a display, and it is kept
    // from one launch to the next.
    // ServiceList splits readings for this shape too (#509). OutputController keeps the last
    // display's shape instead of going back to 16:9. A projector that drops out mid-service then
    // doesn't make ServiceList split the readings again.
    Q_PROPERTY(qreal audienceAspect READ audienceAspect NOTIFY placementChanged)
    // The aspect ratio of each output's display, width divided by height, by role. A window that shows
    // the output uses it (#424). Every role has an entry. Like audienceAspect, an entry keeps the last
    // display's ratio while the output waits for a display, and is 16:9 before the first display. Every
    // ratio is saved for the next launch.
    Q_PROPERTY(QVariantMap aspects READ aspects NOTIFY placementChanged)

public:
    explicit OutputController(QObject *parent = nullptr);

    Q_INVOKABLE void setOperatorWindow(QQuickWindow *window);
    Q_INVOKABLE void addOutput(const QString &role, QQuickWindow *window);
    // A command is about to change the live state: time it to each output's next frame.
    void markCommand(const QString &command);

    // Applies the operator's choice from `displayChoices`. It calls unassign() for None and assign() for a display.
    Q_INVOKABLE void chooseDisplay(const QString &role, const QString &id);
    // Saves the choice. A role that had this display loses it. Choosing confirms identical displays.
    void assign(const QString &role, const QString &displayRef);
    // Forgets the choice. The audience or stage then takes a free display. An output that takes no
    // free display hides, and is turned back on so it doesn't come back off with its next display.
    void unassign(const QString &role);
    // The entry of `roles` for `name`, or an empty entry if no output has that name.
    Q_INVOKABLE QVariantMap role(const QString &name) const;
    // The operator checked that identical displays carry the right outputs; don't ask again.
    Q_INVOKABLE void confirmIdenticalDisplays();
    void setTurnedOff(const QString &role, bool off);
    Q_INVOKABLE void toggle(const QString &role);

    QVariantList displays();
    QVariantList roles() const;
    // Returns the `role` of each entry of `roles`, in order.
    QStringList roleNames() const;
    // Maps each role to the ref of the display that the operator chose for its output. The ref is "" while the output
    // isn't on that display. An output on a stand-in display (#456) has "", because its chosen display is the operator
    // screen, which `displays` leaves out.
    QVariantMap assignments() const;
    QVariantMap displayChoices();
    QVariantMap displayChoice() const;
    QVariantMap otherDisplayUsers() const;
    QStringList onDisplay() const;
    // True when the output is on a display and not turned off, so the audience or the stage sees it.
    bool isShowing(const QString &role) const { return m_placements.value(role).isPlaced() && !m_turnedOff.contains(role); }
    QStringList chosen() const;
    QVariantMap status() const { return m_status; }
    bool settling() const { return m_settle.isSettling(); }
    bool keepingDisplaysAwake() const { return m_sleepBlocker.isActive(); }
    QStringList identicalDisplays();
    QVariantList missingOutputs() const;
    QStringList turnedOff() const { return m_turnedOff; }
    qreal audienceAspect() const { return m_aspects.value("audience").toReal(); }
    QVariantMap aspects() const { return m_aspects; }
    // Each output, in order, for the pre-service check (#354).
    QList<visualis::OutputCheck> outputChecks() const;

signals:
    void displaysChanged();
    void placementChanged();
    void settlingChanged();
    void turnedOffChanged();
    void latencyMeasured(const QString &role, const QString &command, double ms);

private:
    QList<visualis::DisplayInfo> currentDisplays();
    QScreen *operatorScreen() const;
    // Reads the display's identity now. keyOf returns the identity from the last read, and
    // reads one only for a display no read has found yet (asleep when first seen).
    QString readKey(const QScreen *screen);
    QString keyOf(const QScreen *screen);
    void rereadKeys();
    void watchScreen(QScreen *screen);
    void onDisplaysChanged(const char *what, QScreen *screen, const QString &key);
    void onScreenRemoved(QScreen *screen);
    void placeAll();
    void place(const QString &role, QQuickWindow *window, const visualis::OutputPlacement &p);
    // `missingReason` is why the output isn't showing although a display was chosen; else empty.
    void setStatus(const QString &role, const QString &status, const QString &missingReason = {});
    void saveChoices() const;
    // The choices that placement uses, which are the operator's choices plus this session's
    // defaults for the other roles.
    QMap<QString, visualis::DisplayChoice> placementChoices() const;
    void updateSleepBlocker();

    visualis::DisplaySettle m_settle;
    // Updated on Qt's display events, and once the displays settle if every one is found.
    // keyOf also fills in a display no read has found yet.
    // macOS drops an unplugged display before Qt notices. A read in that gap finds nothing, or
    // finds another display that moved into its place.
    visualis::DisplayKeys m_keys;
    QPointer<QQuickWindow> m_operator;
    QMap<QString, QPointer<QQuickWindow>> m_outputs;
    QList<LatencyProbe *> m_probes;
    DisplaySleepBlocker m_sleepBlocker;
    QMap<QString, visualis::DisplayChoice> m_choices;    // the operator's choices; saved
    QMap<QString, visualis::DisplayChoice> m_defaults;   // this session's defaults for the others; not saved
    QMap<QString, visualis::OutputPlacement> m_placements;
    QStringList m_confirmedIdentical;   // display keys
    QStringList m_loggedShared;
    QVariantMap m_status;
    QMap<QString, QString> m_missing;   // role -> reason, as missingOutputs
    QStringList m_turnedOff;
    QVariantMap m_aspects;   // role -> qreal, for every role
};
