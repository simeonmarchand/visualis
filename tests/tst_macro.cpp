#include "live/commands.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "template/overrides.h"

#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

QString text(const QUuid &id)
{
    return id.toString(QUuid::WithoutBraces);
}

// Three slides: "one", "two", "three".
LiveItem threeSlides()
{
    Song s;
    s.title = "Three";
    s.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"one", "two", "three"}}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id}, {}}};
    return liveSong(s, {}, templateSet({}), {});
}

Prop words(const QString &name)
{
    return Prop{.id = QUuid::createUuid(), .name = name, .text = name};
}

} // namespace

class TestMacro : public QObject
{
    Q_OBJECT

private slots:
    void aPropIsPutUpAndTakenOff()
    {
        LiveState live;
        const Prop prop = words("Giving");
        live.props()->setSaved({prop});
        QVERIFY(!runCommand(live, "hide_prop", text(prop.id)));
        QVERIFY(runCommand(live, "show_prop", text(prop.id)));
        QCOMPARE(live.props()->upIds(), QStringList{text(prop.id)});
        QVERIFY2(!runCommand(live, "show_prop", text(prop.id)), "it's up already");
        QCOMPARE(live.props()->upIds(), QStringList{text(prop.id)});
        QVERIFY(runCommand(live, "hide_prop", text(prop.id)));
        QCOMPARE(live.props()->count(), 0);
        QVERIFY(!runCommand(live, "show_prop", text(QUuid::createUuid())));
        QVERIFY(!runCommand(live, "show_prop"));
    }

    void theCoversAreSetNotFlipped()
    {
        LiveState live;
        live.show(threeSlides());
        QVERIFY(!runCommand(live, "uncover"));
        QVERIFY(runCommand(live, "show_black"));
        QVERIFY(!runCommand(live, "show_black"));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY2(!runCommand(live, "show_logo"), "no logo is set");
        QCOMPARE(live.cover(), LiveState::Cover::Black);

        live.setLogo(QUuid::createUuid());
        QVERIFY(runCommand(live, "show_logo"));
        QVERIFY(!runCommand(live, "show_logo"));
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
        QVERIFY(runCommand(live, "show_black"));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY(runCommand(live, "uncover"));
        QCOMPARE(live.cover(), LiveState::Cover::None);
    }

    void aBackgroundIsSetByIdOrColor()
    {
        LiveState live;
        const QUuid asset = QUuid::createUuid(), missing = QUuid::createUuid();
        live.setMediaCheck([missing](const QUuid &id) {
            MediaCheck c;
            c.status = id == missing ? MediaStatus::Missing : MediaStatus::Ok;
            return c;
        });
        QVERIFY(runCommand(live, "set_background", "#102030"));
        QCOMPARE(live.background().background, BackgroundRef::solid("#102030"));
        QVERIFY(runCommand(live, "set_background", text(asset)));
        QCOMPARE(live.background().background.mediaAsset(), asset);
        QVERIFY(!runCommand(live, "set_background", text(missing)));
        QVERIFY(!runCommand(live, "set_background", "blue-ish"));
        QVERIFY2(!runCommand(live, "set_background"), "clear_background empties the layer");
        QVERIFY(!runCommand(live, "set_background", ""));
        QCOMPARE(live.background().background.mediaAsset(), asset);
    }

    void aStageLayoutIsChosenByTheApp()
    {
        LiveState live;
        const QUuid layout = QUuid::createUuid();
        QVERIFY2(!runCommand(live, "set_stage_layout", text(layout)), "without the app there are no layouts");
        QUuid chosen;
        live.setChooseStageLayout([&](const QUuid &id) {
            chosen = id;
            return id == layout;
        });
        QVERIFY(runCommand(live, "set_stage_layout", text(layout)));
        QCOMPARE(chosen, layout);
        QVERIFY(!runCommand(live, "set_stage_layout", text(QUuid::createUuid())));
        chosen = {};
        QVERIFY(!runCommand(live, "set_stage_layout", "x"));
        QVERIFY(chosen.isNull());
    }
};

QTEST_GUILESS_MAIN(TestMacro)
#include "tst_macro.moc"
