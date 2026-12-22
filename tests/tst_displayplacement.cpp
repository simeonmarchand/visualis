#include "output/displaykeys.h"
#include "output/displayplacement.h"
#include "output/displaysettle.h"

#include <QSignalSpy>
#include <QThread>
#include <QTimer>
#include <QtTest>

#include <optional>

using namespace visualis;
using namespace std::chrono_literals;
using Status = OutputPlacement::Status;

namespace {

const QStringList kRoles{"audience", "stage"};

DisplayInfo display(const QString &key, int x, bool isOperator = false)
{
    return DisplayInfo{key, "Display " + key, QRect(x, 0, 1920, 1080), isOperator};
}

DisplayChoice at(const QString &key, int x)
{
    return {key, QPoint(x, 0)};
}

Status statusOf(const QString &role, const QMap<QString, DisplayChoice> &choices, const QList<DisplayInfo> &displays)
{
    return placeOutputs(kRoles, choices, displays).value(role).status;
}

} // namespace

class DisplayPlacementTest : public QObject
{
    Q_OBJECT

private slots:
    // The Displays page and the pre-service check (#354) show the same text for each status. Only
    // an output that takes a free display looks for another one.
    void placementTextForEachStatus()
    {
        const auto text = [](Status status, bool takesFreeDisplay) {
            return placementText({status, display("A", 0)}, takesFreeDisplay);
        };
        QCOMPARE(text(Status::Placed, true), QStringLiteral("On Display A"));
        QCOMPARE(text(Status::PlacedInstead, true),
                 QStringLiteral("On Display A for now: the chosen display is the operator screen"));
        QCOMPARE(text(Status::NoDisplayChosen, true), QStringLiteral("Waiting: no free display"));
        QCOMPARE(text(Status::NoDisplayChosen, false), QStringLiteral("Not in use: no display chosen"));
        QCOMPARE(text(Status::DisplayMissing, false), QStringLiteral("Waiting: display not connected"));
        QCOMPARE(text(Status::OperatorScreen, true),
                 QStringLiteral("Waiting: chosen display is the operator screen, and no other is free"));
        QCOMPARE(text(Status::OperatorScreen, false), QStringLiteral("Waiting: chosen display is the operator screen"));
    }

    void placesOnTheChosenDisplay()
    {
        const auto p = placeOutputs(kRoles, {{"audience", at("B", 1920)}}, {display("A", 0, true), display("B", 1920)});
        QCOMPARE(p.value("audience").status, Status::Placed);
        QCOMPARE(p.value("audience").display.key, QStringLiteral("B"));
        QCOMPARE(p.value("audience").display.geometry, QRect(1920, 0, 1920, 1080));
        QCOMPARE(p.value("stage").status, Status::NoDisplayChosen);
    }

    void aUniqueDisplayIsFoundWhereverItMoved()
    {
        // Saved at x=1920; the displays were rearranged since.
        const auto p = placeOutputs(kRoles, {{"audience", at("B", 1920)}}, {display("A", 0, true), display("B", 5000)});
        QCOMPARE(p.value("audience").display.geometry.x(), 5000);
    }

    void waitsForAMissingDisplayInsteadOfMoving()
    {
        QCOMPARE(statusOf("audience", {{"audience", at("gone", 1920)}}, {display("A", 0, true), display("B", 1920)}),
                 Status::DisplayMissing);
    }

    // #20: a choice on the operator screen used to leave the output waiting forever.
    void operatorScreenChoiceFallsBackToAFreeDisplay()
    {
        const QList<DisplayInfo> displays{display("op", 0, true), display("right", 3840), display("left", 1920)};
        const auto p = placeOutputs(kRoles, {{"audience", at("op", 0)}}, displays);
        QCOMPARE(p.value("audience").status, Status::PlacedInstead);
        QCOMPARE(p.value("audience").display.key, QStringLiteral("left"));
    }

    void operatorScreenFallbackSkipsDisplaysOtherOutputsUse()
    {
        const QList<DisplayInfo> displays{display("op", 0, true), display("B", 1920), display("C", 3840)};
        const auto p = placeOutputs(kRoles, {{"audience", at("op", 0)}, {"stage", at("B", 1920)}}, displays);
        QCOMPARE(p.value("stage").display.key, QStringLiteral("B"));
        QCOMPARE(p.value("audience").display.key, QStringLiteral("C"));
    }

    void operatorScreenChoiceWaitsWhenNothingIsFree()
    {
        QCOMPARE(statusOf("audience", {{"audience", at("op", 0)}, {"stage", at("B", 1920)}},
                          {display("op", 0, true), display("B", 1920)}),
                 Status::OperatorScreen);
    }

    // #20: identical monitors without serials share a key; position tells them apart.
    void identicalDisplaysAreToldApartByPosition()
    {
        const QList<DisplayInfo> twins{display("op", 0, true), display("W156", 1920), display("W156", 3840)};
        const auto p = placeOutputs(kRoles, {{"audience", at("W156", 3840)}, {"stage", at("W156", 1920)}}, twins);
        QCOMPARE(p.value("audience").display.geometry.x(), 3840);
        QCOMPARE(p.value("stage").display.geometry.x(), 1920);
    }

    void withOneTwinUnpluggedTheOtherOutputStaysPut()
    {
        // The right-hand twin (stage's) is unplugged. Audience keeps the left one; stage
        // waits instead of taking it.
        const QList<DisplayInfo> displays{display("op", 0, true), display("W156", 1920)};
        const auto p = placeOutputs(kRoles, {{"audience", at("W156", 1920)}, {"stage", at("W156", 3840)}}, displays);
        QCOMPARE(p.value("audience").status, Status::Placed);
        QCOMPARE(p.value("stage").status, Status::DisplayMissing);
    }

    void twinsMovedTogetherKeepTheirOrder()
    {
        // Both moved 500 px right: each still goes to the nearer one.
        const QList<DisplayInfo> twins{display("op", 0, true), display("W156", 2420), display("W156", 4340)};
        const auto p = placeOutputs(kRoles, {{"audience", at("W156", 1920)}, {"stage", at("W156", 3840)}}, twins);
        QCOMPARE(p.value("audience").display.geometry.x(), 2420);
        QCOMPARE(p.value("stage").display.geometry.x(), 4340);
    }

    void sharedKeysFindsIdenticalDisplays()
    {
        QCOMPARE(sharedKeys({display("op", 0, true), display("W156", 1920), display("W156", 3840), display("B", 5760)}),
                 QStringList{"W156"});
        QVERIFY(sharedKeys({display("op", 0, true), display("B", 1920)}).isEmpty());
    }

    void defaultsGoToFreeDisplaysLeftToRight()
    {
        // Listed out of screen order on purpose: the left-hand display comes first.
        const QList<DisplayInfo> displays{display("op", 0, true), display("right", 3840), display("left", 1920)};
        const auto c = withDefaultDisplays(kRoles, {}, displays);
        QCOMPARE(c.value("audience"), at("left", 1920));
        QCOMPARE(c.value("stage"), at("right", 3840));
    }

    void defaultsGiveIdenticalDisplaysOneEach()
    {
        const QList<DisplayInfo> twins{display("op", 0, true), display("W156", 3840), display("W156", 1920)};
        const auto c = withDefaultDisplays(kRoles, {}, twins);
        QCOMPARE(c.value("audience"), at("W156", 1920));
        QCOMPARE(c.value("stage"), at("W156", 3840));
    }

    void defaultsKeepExistingChoicesAndSkipTakenDisplays()
    {
        const QList<DisplayInfo> displays{display("op", 0, true), display("B", 1920), display("C", 3840)};
        const auto c = withDefaultDisplays(kRoles, {{"audience", at("B", 1920)}}, displays);
        QCOMPARE(c.value("audience"), at("B", 1920));
        QCOMPARE(c.value("stage"), at("C", 3840));
    }

    void defaultsNeverShareADisplayOrUseTheOperatorScreen()
    {
        const auto c = withDefaultDisplays(kRoles, {}, {display("op", 0, true), display("B", 1920)});
        QCOMPARE(c.value("audience"), at("B", 1920));
        QVERIFY(!c.contains("stage"));
    }

    void defaultsSkipADisplayUsedAsAFallback()
    {
        // Audience chose the operator screen and is on B instead; stage mustn't stack on it.
        const auto c = withDefaultDisplays(kRoles, {{"audience", at("op", 0)}}, {display("op", 0, true), display("B", 1920)});
        QVERIFY(!c.contains("stage"));
    }

    // The livestream output takes no default (#386), but the display chosen for it is still taken,
    // so the audience and stage don't default onto it.
    void defaultsSkipADisplayChosenForARoleWithNoDefault()
    {
        const QList<DisplayInfo> displays{display("op", 0, true), display("B", 1920), display("C", 3840)};
        const auto c = withDefaultDisplays(kRoles, {{"livestream", at("B", 1920)}}, displays);
        QCOMPARE(c.value("audience"), at("C", 3840));
        QVERIFY(!c.contains("stage"));
        QCOMPARE(c.value("livestream"), at("B", 1920));
    }

    // Only roles that take a free display get a stand-in for the operator screen (#386). The
    // livestream's chosen display is the operator's, so it waits rather than take the projector,
    // and the audience gets the projector as its default.
    void aRoleWithNoDefaultWaitsInsteadOfTakingAStandIn()
    {
        const QList<DisplayInfo> displays{display("X", 0, true), display("P", 1920)};
        const auto c = withDefaultDisplays(kRoles, {{"livestream", at("X", 0)}}, displays);
        QCOMPARE(c.value("audience"), at("P", 1920));
        const auto placed = placeOutputs(kRoles + QStringList{"livestream"}, c, displays, kRoles);
        QCOMPARE(placed.value("livestream").status, Status::OperatorScreen);
        QCOMPARE(placed.value("audience").status, Status::Placed);
        QCOMPARE(placed.value("audience").display.key, QStringLiteral("P"));
    }

    void choosingATakenDisplayFreesItFromTheOtherRole()
    {
        const QList<DisplayInfo> displays{display("op", 0, true), display("B", 1920), display("C", 3840)};
        const auto c = withDisplayChosen({{"audience", at("B", 1920)}, {"stage", at("C", 3840)}}, "stage", at("B", 1920), displays);
        QCOMPARE(c.value("stage"), at("B", 1920));
        QVERIFY(!c.contains("audience"));
    }

    void choosingADisplayFreesItEvenIfItMoved()
    {
        // Audience saved B at 1920, but B is now at 5000; choosing it for stage takes it.
        const QList<DisplayInfo> displays{display("op", 0, true), display("B", 5000)};
        const auto c = withDisplayChosen({{"audience", at("B", 1920)}}, "stage", at("B", 5000), displays);
        QVERIFY(!c.contains("audience"));
    }

    void choosingOneTwinLeavesTheOtherAlone()
    {
        const QList<DisplayInfo> twins{display("op", 0, true), display("W156", 1920), display("W156", 3840)};
        const auto c = withDisplayChosen({{"audience", at("W156", 1920)}}, "stage", at("W156", 3840), twins);
        QCOMPARE(c.value("audience"), at("W156", 1920));
    }

    void settleWaitsForQuietThenFiresOnce()
    {
        DisplaySettle settle(100ms);
        QSignalSpy settled(&settle, &DisplaySettle::settled);
        QSignalSpy settling(&settle, &DisplaySettle::settlingChanged);

        // A flickering display: changes 30 ms apart, for longer than the quiet time. Sleeping runs no
        // events, so the timer can't fire here even if a loaded machine stretches a sleep (#561).
        for (int i = 0; i < 5; ++i) {
            settle.changed();
            QThread::sleep(30ms);
        }

        // Qt fires due timers in deadline order, however late it gets to them. The last change moves
        // the settle deadline past this check's; without a restart, the settle would fire first.
        std::optional<bool> stillSettling;
        QTimer::singleShot(50ms, Qt::PreciseTimer, &settle,
                           [&] { stillSettling = settle.isSettling() && settled.isEmpty(); });
        settle.changed();

        QVERIFY(settled.wait(1000));
        QCOMPARE(stillSettling, true);
        QCOMPARE(settled.count(), 1);
        QVERIFY(!settle.isSettling());
        QCOMPARE(settling.count(), 2);
        QCOMPARE(settling.at(0).at(0).toBool(), true);
        QCOMPARE(settling.at(1).at(0).toBool(), false);
    }

    // The display has left the system's list, but Qt still has its screen (#276).
    void aDisplayKeepsItsIdentityWhenItCanNoLongerBeRead()
    {
        QObject stage;
        DisplayKeys keys;
        keys.update(&stage, "30313:20529:2");
        keys.update(&stage, std::nullopt);
        QCOMPARE(keys.key(&stage, "Fake Stage"), "30313:20529:2");
    }

    // A just-added display's geometry isn't final yet (P1 virtual-displays finding 6). An early
    // read may be wrong, and a later read replaces it.
    void aNewReadReplacesTheIdentity()
    {
        QObject stage;
        DisplayKeys keys;
        keys.update(&stage, "30313:20529:1");
        keys.update(&stage, "30313:20529:2");
        QCOMPARE(keys.key(&stage, "Fake Stage"), "30313:20529:2");
    }

    void aRemovedDisplayGivesItsIdentityAndIsForgotten()
    {
        QObject audience;
        DisplayKeys keys;
        keys.update(&audience, "30313:20529:1");
        QCOMPARE(keys.take(&audience, "Fake Audience"), "30313:20529:1");
        // Qt can reuse a removed screen's address for the next screen.
        QCOMPARE(keys.key(&audience, "Other Monitor"), "Other Monitor");
    }

    // A display asleep when it was first seen is read again once it can be (#296 review).
    void aDisplayNeverReadIsFilledButAKnownOneIsNotReplaced()
    {
        QObject stage, audience;
        DisplayKeys keys;
        keys.update(&stage, std::nullopt);
        QVERIFY(!keys.has(&stage));
        keys.fill(&stage, "30313:20529:2");
        QVERIFY(keys.has(&stage));
        QCOMPARE(keys.key(&stage, "Fake Stage"), "30313:20529:2");

        keys.update(&audience, "30313:20529:1");
        keys.fill(&audience, "30313:20529:2");
        QCOMPARE(keys.key(&audience, "Fake Audience"), "30313:20529:1");
    }

    // Unplugging audience: macOS has moved stage into audience's place, and the stage screen
    // isn't found where Qt still has it.
    void aReadOfAllDisplaysIsKeptOnlyIfEveryOneWasFound()
    {
        QObject audience, stage;
        DisplayKeys keys;
        keys.update(&audience, "30313:20529:1");
        keys.update(&stage, "30313:20529:2");

        keys.updateAll({{&audience, "30313:20529:2"}, {&stage, std::nullopt}});
        QCOMPARE(keys.key(&audience, "Fake Audience"), "30313:20529:1");

        keys.updateAll({{&audience, "30313:20529:3"}, {&stage, "30313:20529:4"}});
        QCOMPARE(keys.key(&audience, "Fake Audience"), "30313:20529:3");
        QCOMPARE(keys.key(&stage, "Fake Stage"), "30313:20529:4");
    }

    void aScreenIsKeyedByTheDisplayAtItsBounds()
    {
        const QList<SystemDisplay> listed{
            {.bounds = QRect(0, 0, 1440, 900), .vendor = 1552, .model = 41031, .serial = 7},
            {.bounds = QRect(1440, 0, 1920, 1080), .vendor = 30313, .model = 20529, .serial = 2}};
        QCOMPARE(displayKeyAt(listed, QRect(1440, 0, 1920, 1080), "Fake Stage"), "30313:20529:2");
        QCOMPARE(displayKeyAt(listed, QRect(3360, 0, 1920, 1080), "Fake Stage"), std::nullopt);
    }

    // The system lists a mirror, but Qt makes no screen for it, and the mirror can sit at its
    // primary's bounds (#294).
    void aMirrorIsNotTakenForTheScreenItMirrors()
    {
        const SystemDisplay mirror{.bounds = QRect(0, 0, 1920, 1080), .mirrorsAnother = true,
                                   .vendor = 30313, .model = 20529, .serial = 9};
        const SystemDisplay primary{.bounds = QRect(0, 0, 1920, 1080), .vendor = 30313, .model = 20529, .serial = 1};
        QCOMPARE(displayKeyAt({mirror, primary}, QRect(0, 0, 1920, 1080), "Fake Audience"), "30313:20529:1");
        QCOMPARE(displayKeyAt({primary, mirror}, QRect(0, 0, 1920, 1080), "Fake Audience"), "30313:20529:1");
    }

    // AirPlay and Sidecar report no vendor or model.
    void aDisplayWithoutEdidIsKeyedByName()
    {
        const QList<SystemDisplay> listed{{.bounds = QRect(0, 0, 1920, 1080)}};
        QCOMPARE(displayKeyAt(listed, QRect(0, 0, 1920, 1080), "Sidecar Display"), "Sidecar Display");
    }

    // Only a display with neither a vendor nor a model falls back to its name.
    void aDisplayWithAModelButNoVendorIsKeyedByItsEdid()
    {
        const QList<SystemDisplay> listed{{.bounds = QRect(0, 0, 1920, 1080), .model = 5, .serial = 3}};
        QCOMPARE(displayKeyAt(listed, QRect(0, 0, 1920, 1080), "Fake Stage"), "0:5:3");
    }
};

QTEST_GUILESS_MAIN(DisplayPlacementTest)
#include "tst_displayplacement.moc"
