#include "live/liveitem.h"
#include "live/livestate.h"
#include "song/lyricspaste.h"

#include <QColor>
#include <QEasingCurve>
#include <QFont>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <algorithm>
#include <cmath>

#include "contrast.h"
#include "quickitems.h"

using visualis::defaultGroupColor;

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

namespace {

struct QmlSource
{
    QString name;
    QString code;   // strings and comments replaced by newlines
};

// Returns every .qml file under app/qml for the tests that scan the source. It replaces strings and comments
// with a newline, so their braces and words can't match and a block comment can't join two lines. It returns
// an empty list if any file can't be read.
QList<QmlSource> appQmlSources()
{
    // This is not a raw string because moc misreads the quotes in a raw string.
    static const QRegularExpression noise(QStringLiteral(
        "\"(?:[^\"\\\\\\n]|\\\\.)*\"|'(?:[^'\\\\\\n]|\\\\.)*'|//[^\\n]*|/\\*[\\s\\S]*?\\*/"));
    QList<QmlSource> sources;
    QDirIterator it(QStringLiteral(APP_QML_DIR), {QStringLiteral("*.qml")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning("can't read %s", qPrintable(path));
            return {};
        }
        const QString code = QString::fromUtf8(file.readAll()).replace(noise, QStringLiteral("\n"));
        sources.append({QFileInfo(path).fileName(), code});
    }
    return sources;
}

// A shown window with the VDialog `dialog`, which has a Cancel button named `cancel`. The dialog
// covers a MouseArea that counts its clicks in `clicks`.
struct DialogOverClicks
{
    std::unique_ptr<QObject> root;
    QQuickWindow *window = nullptr;
    QObject *dialog = nullptr;

    int clicks() const { return window->property("clicks").toInt(); }
};

// Loads a DialogOverClicks into `out` and opens its dialog. Returns false and logs a warning if
// the window doesn't load, show or open.
bool openDialogOverClicks(QQmlApplicationEngine &engine, DialogOverClicks &out)
{
    QQmlComponent component(&engine);
    component.setData("import QtQuick\n"
                      "import Visualis.Ui\n"
                      "Window {\n"
                      "    id: win\n"
                      "    width: 800; height: 600; visible: true\n"
                      "    property int clicks: 0\n"
                      "    MouseArea { anchors.fill: parent; onClicked: win.clicks++ }\n"
                      "    VDialog {\n"
                      "        id: dialog\n"
                      "        objectName: 'dialog'\n"
                      "        title: 'Dialog'\n"
                      "        footer: VDialogFooter {\n"
                      "            VButton {\n"
                      "                objectName: 'cancel'; text: 'Cancel'\n"
                      "                onClicked: dialog.reject()\n"
                      "            }\n"
                      "        }\n"
                      "    }\n"
                      "}\n",
                      QUrl("qrc:/tst_uicomponents/dialogoverclicks.qml"));
    out.root.reset(component.create());
    if (!out.root) {
        qWarning("%s", qPrintable(component.errorString()));
        return false;
    }
    out.window = qobject_cast<QQuickWindow *>(out.root.get());
    out.dialog = out.root->findChild<QObject *>("dialog");
    if (!out.window || !out.dialog || !QTest::qWaitForWindowExposed(out.window))
        return false;
    QMetaObject::invokeMethod(out.dialog, "open");
    return QTest::qWaitFor([&out] { return out.dialog->property("opened").toBool(); });
}

// A shown window with the VMenu `menu`, which holds the item `item` and the submenu `submenu` with
// the item `subItem`, and the VComboBox `combo`. They cover a MouseArea that counts its clicks in
// `clicks` and its double-clicks in `doubleClicks`. `picks` counts the menu items triggered and the
// combo entries activated.
struct MenusOverClicks
{
    std::unique_ptr<QObject> root;
    QQuickWindow *window = nullptr;
    QObject *menu = nullptr;
    QObject *submenu = nullptr;
    QObject *combo = nullptr;

    int clicks() const { return window->property("clicks").toInt(); }
    int doubleClicks() const { return window->property("doubleClicks").toInt(); }
    int picks() const { return window->property("picks").toInt(); }

    // Returns the item `name` in the open menus.
    QQuickItem *item(const QString &name) const { return findItem(window->contentItem(), name); }

    // Opens `menu` near the window's top-left corner. Returns whether it opened.
    bool openMenu() const
    {
        QMetaObject::invokeMethod(menu, "popup", Q_ARG(QPointF, QPointF(20, 20)));
        return QTest::qWaitFor([this] { return menu->property("opened").toBool(); });
    }

    // Opens the menus or combo box popup that show `on`: "item", "subItem", or "entry" for the
    // combo box's second entry. Returns `on`'s item and the outermost popup it opened, or nulls if
    // a popup didn't open.
    struct Opened
    {
        QQuickItem *target = nullptr;
        QObject *popup = nullptr;
    };
    Opened openTo(const QString &on) const
    {
        if (on == u"entry") {
            auto *popup = combo->property("popup").value<QObject *>();
            QTest::mouseClick(window, Qt::LeftButton, {}, centreOf(*qobject_cast<QQuickItem *>(combo)));
            if (!popup || !QTest::qWaitFor([popup] { return popup->property("opened").toBool(); }))
                return {};
            auto *list = popup->property("contentItem").value<QQuickItem *>();
            QQuickItem *entry = nullptr;
            if (!QTest::qWaitFor([&] {
                    QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, 1));
                    return entry != nullptr;
                }))
                return {};
            return {entry, popup};
        }
        if (!openMenu())
            return {};
        if (on == u"subItem") {
            QQuickItem *title = submenuItem(menu, submenu);
            if (!title)
                return {};
            QTest::mouseClick(window, Qt::LeftButton, {}, centreOf(*title));
            if (!QTest::qWaitFor([this] { return submenu->property("opened").toBool(); }))
                return {};
        }
        return {item(on), menu};
    }
};

// Loads a MenusOverClicks into `out`. Returns false and logs a warning if the window doesn't load
// or show.
bool loadMenusOverClicks(QQmlApplicationEngine &engine, MenusOverClicks &out)
{
    QQmlComponent component(&engine);
    component.setData("import QtQuick\n"
                      "import QtQuick.Controls\n"
                      "import Visualis.Ui\n"
                      "Window {\n"
                      "    id: win\n"
                      "    width: 800; height: 600; visible: true\n"
                      "    property int clicks: 0\n"
                      "    property int doubleClicks: 0\n"
                      "    property int picks: 0\n"
                      "    MouseArea {\n"
                      "        anchors.fill: parent\n"
                      "        onClicked: win.clicks++\n"
                      "        onDoubleClicked: win.doubleClicks++\n"
                      "    }\n"
                      "    VMenu {\n"
                      "        objectName: 'menu'\n"
                      "        VMenuItem { objectName: 'item'; text: 'Item'; onTriggered: win.picks++ }\n"
                      "        VMenu {\n"
                      "            objectName: 'submenu'; title: 'More'\n"
                      "            VMenuItem { objectName: 'subItem'; text: 'Sub item'; onTriggered: win.picks++ }\n"
                      "        }\n"
                      "    }\n"
                      "    VComboBox {\n"
                      "        objectName: 'combo'\n"
                      "        x: 500; y: 20; width: 160\n"
                      "        model: ['One', 'Two', 'Three']\n"
                      "        onActivated: win.picks++\n"
                      "    }\n"
                      "}\n",
                      QUrl("qrc:/tst_uicomponents/menusoverclicks.qml"));
    out.root.reset(component.create());
    if (!out.root) {
        qWarning("%s", qPrintable(component.errorString()));
        return false;
    }
    out.window = qobject_cast<QQuickWindow *>(out.root.get());
    out.menu = out.root->findChild<QObject *>("menu");
    out.submenu = out.root->findChild<QObject *>("submenu");
    out.combo = out.root->findChild<QObject *>("combo");
    return out.window && out.menu && out.submenu && out.combo && QTest::qWaitForWindowExposed(out.window);
}

} // namespace

class UiComponentsTest : public QObject
{
    Q_OBJECT

private slots:
    void controlsStyleIsBasic()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import QtQuick.Controls\n"
            "Button { text: 'Test' }\n",
            QUrl("qrc:/tst_uicomponents/stylecheck.qml"));
        std::unique_ptr<QObject> obj(component.create());
        QVERIFY2(obj, qPrintable(component.errorString()));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));
        QCOMPARE(QQuickStyle::name(), QStringLiteral("Basic"));
    }

    void themeSingletonProvidesSpecTokens()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        auto *theme = engine.singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QVERIFY(theme);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        // The Elevated Slate spec's surfaces, text and accent (#265).
        auto color = [&](const char *name) { return theme->property(name).value<QColor>(); };
        QCOMPARE(color("bgRecessed"), QColor("#181A1F"));
        QCOMPARE(color("bgWindow"), QColor("#20232A"));
        QCOMPARE(color("bgPanel"), QColor("#272B33"));
        QCOMPARE(color("bgSurface"), QColor("#313640"));
        QCOMPARE(color("bgSurfaceHover"), QColor("#3B414D"));
        QCOMPARE(color("borderSubtle"), QColor("#424857"));
        QCOMPARE(color("textPrimary"), QColor("#ECEFF4"));
        QCOMPARE(color("textSecondary"), QColor("#A6B0C3"));
        QCOMPARE(color("textTertiary"), QColor("#6C7689"));
        QCOMPARE(color("accent"), QColor("#4C8BF5"));
        QCOMPARE(color("success"), QColor("#30D158"));

        // The four state colors: live, next, danger and warning.
        QCOMPARE(color("live"), QColor("#FF7A2F"));
        QCOMPARE(color("liveGlow").name(), QStringLiteral("#ff7a2f"));
        QVERIFY(qAbs(color("liveGlow").alphaF() - 0.25f) < 0.01f);
        QCOMPARE(color("liveGlowOuter").name(), QStringLiteral("#ff7a2f"));
        QVERIFY(qAbs(color("liveGlowOuter").alphaF() - 0.125f) < 0.01f);
        QCOMPARE(color("next"), QColor("#2DD4BF"));
        QCOMPARE(color("danger"), QColor("#EF4444"));
        QCOMPARE(color("warning"), QColor("#FBBF24"));
        // Blue never marks live and orange never marks a selection. The accent and the four state
        // colors are all distinct.
        const QList<QColor> states = {color("live"), color("next"), color("danger"), color("warning"),
                                      color("accent")};
        for (qsizetype i = 0; i < states.size(); ++i)
            for (qsizetype j = i + 1; j < states.size(); ++j)
                QVERIFY2(states[i] != states[j], qPrintable(states[i].name()));

        // The selection fill is the accent at 15% opacity. The other tints are their color at 18% opacity.
        QVERIFY(qAbs(color("accentMuted").alphaF() - 0.15f) < 0.01f);
        for (const char *muted : {"liveMuted", "nextMuted", "dangerMuted", "warningMuted"})
            QVERIFY2(qAbs(color(muted).alphaF() - 0.18f) < 0.01f, muted);
        // The outlines of live, danger and warning callouts are their color at 40% opacity.
        for (const char *state : {"live", "danger", "warning"}) {
            const QColor border = color((QByteArray(state) + "Border").constData());
            QVERIFY2(qAbs(border.alphaF() - 0.4f) < 0.01f, state);
            QCOMPARE(border.toRgb().name(), color(state).name());
        }

        // Primary and secondary text reach WCAG AA contrast, 4.5:1, on window, panel and surface.
        for (const char *text : {"textPrimary", "textSecondary"})
            for (const char *surface : {"bgWindow", "bgPanel", "bgSurface"})
                QVERIFY2(contrastRatio(color(text), color(surface)) >= 4.5,
                         qPrintable(QStringLiteral("%1 on %2: %3").arg(text, surface)
                                        .arg(contrastRatio(color(text), color(surface)))));

        // Group-tag colors for #266. They match the colors defaultGroupColor() gives new groups.
        // tst_lyricspaste checks the values. This test checks that the two copies match.
        QCOMPARE(theme->property("groupVerse").value<QColor>(), QColor(defaultGroupColor("Verse")));
        QCOMPARE(theme->property("groupChorus").value<QColor>(), QColor(defaultGroupColor("Chorus")));
        QCOMPARE(theme->property("groupPreChorus").value<QColor>(), QColor(defaultGroupColor("Pre-Chorus")));
        QCOMPARE(theme->property("groupBridge").value<QColor>(), QColor(defaultGroupColor("Bridge")));
        QCOMPARE(theme->property("groupMisc").value<QColor>(), QColor(defaultGroupColor("Intro")));
        // Theme draws a group with no color in neutral grey, so it doesn't look like an Intro (#293).
        const QColor groupNone("#636B78");
        QCOMPARE(theme->property("groupNone").value<QColor>(), groupNone);
        auto groupFill = [&](const QString &hex) {
            QColor out;
            QMetaObject::invokeMethod(theme, "groupFill", Q_RETURN_ARG(QColor, out), Q_ARG(QString, hex));
            return out;
        };
        QCOMPARE(groupFill(QString()), groupNone);
        QCOMPARE(groupFill(defaultGroupColor("Intro")), QColor("#E2A03F"));
        QCOMPARE(groupFill(QStringLiteral("#123456")), QColor("#123456"));
        // Label text on a group color is light, except on the ochre Misc, where it is dark.
        auto labelTextOn = [&](const QColor &fill) {
            QColor out;
            QMetaObject::invokeMethod(theme, "groupLabelTextOn", Q_RETURN_ARG(QColor, out), Q_ARG(QColor, fill));
            return out;
        };
        QCOMPARE(labelTextOn(QColor("#4A90E2")), QColor("#ECEFF4"));
        QCOMPARE(labelTextOn(QColor("#27AE60")), QColor("#ECEFF4"));
        QCOMPARE(labelTextOn(QColor("#123456")), QColor("#ECEFF4"));
        QCOMPARE(labelTextOn(QColor("#E2A03F")), QColor("#181A1F"));
        QCOMPARE(labelTextOn(groupNone), QColor("#ECEFF4"));

        // Typography (§3.3)
        const QFont titleFont = theme->property("fontTitle").value<QFont>();
        QCOMPARE(titleFont.pixelSize(), 15);
        QCOMPARE(titleFont.weight(), QFont::DemiBold);
        const QFont sectionFont = theme->property("fontSection").value<QFont>();
        QCOMPARE(sectionFont.pixelSize(), 11);
        QCOMPARE(sectionFont.weight(), QFont::Bold);
        QCOMPARE(sectionFont.capitalization(), QFont::AllUppercase);
        const QFont bodyFont = theme->property("fontBody").value<QFont>();
        QCOMPARE(bodyFont.pixelSize(), 13);
        const QFont bodyMedium = theme->property("fontBodyMedium").value<QFont>();
        QCOMPARE(bodyMedium.pixelSize(), 13);
        QCOMPARE(bodyMedium.weight(), QFont::Medium);
        const QFont captionFont = theme->property("fontCaption").value<QFont>();
        QCOMPARE(captionFont.pixelSize(), 11);
        const QFont monoFont = theme->property("fontMono").value<QFont>();
        QCOMPARE(monoFont.pixelSize(), 13);

        // Spacing, radii, motion (§3.4)
        QCOMPARE(theme->property("xs").toInt(), 4);
        QCOMPARE(theme->property("sm").toInt(), 8);
        QCOMPARE(theme->property("md").toInt(), 12);
        QCOMPARE(theme->property("lg").toInt(), 16);
        QCOMPARE(theme->property("xl").toInt(), 24);

        QCOMPARE(theme->property("radiusSm").toInt(), 5);
        QCOMPARE(theme->property("radiusMd").toInt(), 8);
        QCOMPARE(theme->property("radiusLg").toInt(), 12);
        QCOMPARE(theme->property("radiusPill").toInt(), 999);

        QCOMPARE(theme->property("durationFast").toInt(), 100);
        QCOMPARE(theme->property("durationNormal").toInt(), 180);
        QCOMPARE(theme->property("easing").toInt(), int(QEasingCurve::OutCubic));
        QCOMPARE(theme->property("easingType").toInt(), int(QEasingCurve::OutCubic));
    }

    // Theme draws a group with no color in groupNone, not in the ochre Misc color of an Intro (#293).
    void uncoloredGroupsDrawInGroupNone()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Item {\n"
            "    SlideTile { objectName: 'uncolored'; width: 200 }\n"
            "    SlideTile { objectName: 'intro'; width: 200; groupColor: '"
                + defaultGroupColor("Intro").toUtf8() + "' }\n"
            "    VBadge { objectName: 'badge'; text: 'Blank'; tone: 'custom' }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/groupnone.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto *theme = engine.singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QVERIFY(theme);
        const QColor groupNone = theme->property("groupNone").value<QColor>();
        QCOMPARE(root->findChild<QObject *>("uncolored")->property("accentColor").value<QColor>(), groupNone);
        QCOMPARE(root->findChild<QObject *>("intro")->property("accentColor").value<QColor>(),
                 theme->property("groupMisc").value<QColor>());
        QCOMPARE(root->findChild<QObject *>("badge")->property("customColor").value<QColor>(), groupNone);
    }

    // #265: badges and danger controls draw in the state color that matches their meaning.
    void badgesAndDangerControlsUseTheirStateColor()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Item {\n"
            "    VBadge { objectName: 'live'; text: 'LIVE'; tone: 'live'; filled: true }\n"
            "    VBadge { objectName: 'next'; text: 'NEXT'; tone: 'next' }\n"
            "    VBadge { objectName: 'nextFilled'; text: 'NEXT'; tone: 'next'; filled: true }\n"
            "    VBadge { objectName: 'warning'; text: 'Missing'; tone: 'warning'; filled: true }\n"
            "    VBadge { objectName: 'danger'; text: 'Error'; tone: 'danger'; filled: true }\n"
            "    VBadge { objectName: 'accent'; text: 'Styled'; tone: 'accent'; filled: true }\n"
            "    VBadge { objectName: 'success'; text: 'OK'; tone: 'success'; filled: true }\n"
            "    VBadge { objectName: 'ochre'; text: 'Misc'; tone: 'custom'; customColor: '#E0A84A'; filled: true }\n"
            "    VBadge { objectName: 'navy'; text: 'Verse'; tone: 'custom'; customColor: '#2A4A8A'; filled: true }\n"
            "    VIconButton { objectName: 'clearAll'; iconName: 'clear-all'; danger: true; active: true }\n"
            "    VButton { objectName: 'delete'; text: 'Delete'; variant: 'danger' }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/statecolors.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto property = [&](const char *name, const char *prop) {
            QObject *o = root->findChild<QObject *>(name);
            return o ? o->property(prop).value<QColor>() : QColor();
        };
        const QColor live("#FF7A2F"), next("#2DD4BF"), danger("#EF4444"), warning("#FBBF24");
        const QColor darkText("#181A1F"), white("#FFFFFF");
        QCOMPARE(property("live", "color"), live);
        QCOMPARE(property("next", "foregroundColor"), next);
        QCOMPARE(property("warning", "color"), warning);
        QCOMPARE(property("danger", "color"), danger);
        // A filled badge's text is whichever of dark and white contrasts more with its fill.
        QCOMPARE(property("live", "foregroundColor"), darkText);
        QCOMPARE(property("nextFilled", "foregroundColor"), darkText);
        QCOMPARE(property("warning", "foregroundColor"), darkText);
        // White reaches 3:1 on danger red (3.76) and on accent blue (3.32), but dark text reaches
        // 4.63 and 5.24.
        QCOMPARE(property("danger", "foregroundColor"), darkText);
        QCOMPARE(property("accent", "foregroundColor"), darkText);
        // The text color depends on the fill, not on a list of tones.
        QCOMPARE(property("success", "foregroundColor"), darkText);
        QCOMPARE(property("ochre", "foregroundColor"), darkText);
        QCOMPARE(property("navy", "foregroundColor"), white);

        // While something is live, Clear All is armed and draws in danger red, not live orange.
        QCOMPARE(property("clearAll", "iconColor"), danger);
        QCOMPARE(property("clearAll", "fillColor").name(), danger.name());
        QCOMPARE(property("delete", "fillColor"), danger);
    }

    // A button that goes live is filled with the live color, and its label is readable on it (#582).
    void aLiveButtonsLabelIsReadable()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nimport Visualis.Ui\nVButton { text: 'Show live'; variant: 'live' }\n",
                          QUrl("qrc:/tst_uicomponents/livebutton.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *button = qobject_cast<QQuickItem *>(root.get());
        const auto color = [&](const char *name) { return button->property(name).value<QColor>(); };
        const auto readable = [&] { return contrastRatio(color("foregroundColor"), color("fillColor")) >= 4.5; };
        QCOMPARE(color("fillColor"), QColor("#FF7A2F"));
        QVERIFY(readable());
        button->setProperty("down", true);
        QCOMPARE(color("fillColor"), QColor("#D96828"));
        QVERIFY(readable());
    }

    // #265: a badge with a tone it doesn't know, such as the removed "cued", warns instead of
    // turning grey without a trace.
    void anUnknownBadgeToneWarns()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nimport Visualis.Ui\nVBadge { text: 'Next'; tone: 'cued' }\n",
                          QUrl("qrc:/tst_uicomponents/unknowntone.qml"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("VBadge: unknown tone \"cued\""));
        std::unique_ptr<QObject> badge(component.create());
        QVERIFY2(badge, qPrintable(component.errorString()));
    }

    // #320: each callout tone draws its tint, border and icon in its state color. Its message
    // reaches a 4.5:1 contrast ratio on the tint over every surface color a callout sits on.
    void calloutTonesDrawInTheirStateColor()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Column {\n"
                          "    width: 300\n"
                          "    VCallout { objectName: 'warning'; width: 300; tone: 'warning'; icon: 'alert-triangle'; text: 'Held back' }\n"
                          "    VCallout { objectName: 'danger'; width: 300; tone: 'danger'; icon: 'alert-circle'; text: 'Missing' }\n"
                          "    VCallout { objectName: 'live'; width: 300; tone: 'live'; icon: 'monitor'; text: 'Live: Sunday'; compact: true }\n"
                          "    VCallout { objectName: 'neutral'; width: 300; tone: 'neutral'; text: 'Removed' }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/callouts.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        const auto *theme = engine.singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QVERIFY(theme);
        auto token = [&](const char *name) { return theme->property(name).value<QColor>(); };
        struct Tone { const char *name, *fill, *border, *icon; };
        const Tone tones[] = {{"warning", "warningMuted", "warningBorder", "warning"},
                              {"danger", "dangerMuted", "dangerBorder", "danger"},
                              {"live", "liveMuted", "liveBorder", "live"},
                              {"neutral", "bgPanel", "borderSubtle", nullptr}};
        for (const Tone &tone : tones) {
            auto *callout = root->findChild<QQuickItem *>(tone.name);
            QVERIFY(callout);
            QCOMPARE(callout->property("color").value<QColor>(), token(tone.fill));
            const QObject *border = callout->property("border").value<QObject *>();
            QCOMPARE(border->property("color").value<QColor>(), token(tone.border));
            QVERIFY2(callout->implicitHeight() > 0, qPrintable(QString::number(callout->implicitHeight())));
            QQuickItem *icon = findItem(callout, "calloutIcon");
            QVERIFY(icon);
            QCOMPARE(icon->isVisible(), tone.icon != nullptr);
            if (tone.icon)
                QCOMPARE(icon->property("color").value<QColor>(), token(tone.icon));

            QQuickItem *label = findItem(callout, "calloutText");
            QVERIFY(label);
            QCOMPARE(label->property("text").toString(), callout->property("text").toString());
            const QColor text = label->property("color").value<QColor>();
            for (const char *surface : {"bgWindow", "bgPanel", "bgSurface"}) {
                const QColor tint = over(callout->property("color").value<QColor>(), token(surface));
                QVERIFY2(contrastRatio(text, tint) >= 4.5,
                         qPrintable(QStringLiteral("%1 on %2: %3").arg(tone.name, surface).arg(contrastRatio(text, tint))));
            }
        }
    }

    // #320: a callout with an unknown tone logs a warning. Without the warning it would draw grey
    // and nobody would know why.
    void anUnknownCalloutToneWarns()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nimport Visualis.Ui\nVCallout { text: 'Hi'; tone: 'info' }\n",
                          QUrl("qrc:/tst_uicomponents/unknowncallouttone.qml"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("VCallout: unknown tone \"info\""));
        std::unique_ptr<QObject> callout(component.create());
        QVERIFY2(callout, qPrintable(component.errorString()));
    }

    // #320: buttons placed in a callout go after its message, inside the callout.
    void calloutActionsFollowTheMessage()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "VCallout {\n"
                          "    width: 400; compact: true; icon: 'alert-triangle'\n"
                          "    text: 'Identical displays are told apart by position.'\n"
                          "    VButton { objectName: 'ok'; text: 'OK'; compact: true }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/calloutactions.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *callout = qobject_cast<QQuickItem *>(root.get());
        callout->setHeight(callout->implicitHeight());
        QQuickItem *label = findItem(callout, "calloutText");
        QQuickItem *button = findItem(callout, "ok");
        QVERIFY(label && button);
        QTRY_VERIFY(button->width() > 0);
        const QPointF labelEnd = label->mapToItem(callout, QPointF(label->width(), 0));
        const QPointF buttonStart = button->mapToItem(callout, QPointF(0, 0));
        QVERIFY2(buttonStart.x() >= labelEnd.x(), qPrintable(QString::number(buttonStart.x() - labelEnd.x())));
        QVERIFY(buttonStart.x() + button->width() <= callout->width());
    }

    // #578: at oneLineWidth the whole message fits on one line. Any narrower width cuts it off.
    void aCalloutKnowsTheWidthOfItsMessage()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "VCallout {\n"
                          "    property real by: 0\n"
                          "    width: oneLineWidth - by; height: 24; compact: true; singleLine: true; icon: 'monitor'\n"
                          "    text: 'Live, but covered by the logo'\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/calloutwidth.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QQuickItem *label = findItem(qobject_cast<QQuickItem *>(root.get()), "calloutText");
        QVERIFY(label);
        QTRY_VERIFY(label->width() > 0);
        QTRY_VERIFY(!label->property("truncated").toBool());
        root->setProperty("by", 2);
        QTRY_VERIFY(label->property("truncated").toBool());
    }

    // #320: without buttons, the icon stays beside the first line of a message that wraps. The preflight
    // card in the narrow sidebar has this layout. With buttons, the icon is centred on the row.
    void aCalloutIconSitsByTheFirstLineUnlessThereAreButtons()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 400; height: 300; visible: true\n"
                          "    Column {\n"
                          "        VCallout {\n"
                          "            objectName: 'plain'; width: 160; compact: true; icon: 'alert-circle'\n"
                          "            text: '2 items have missing or damaged media: Cross.png, Default.png'\n"
                          "        }\n"
                          "        VCallout {\n"
                          "            objectName: 'hiddenButton'; width: 160; compact: true; icon: 'alert-circle'\n"
                          "            text: '2 items have missing or damaged media: Cross.png, Default.png'\n"
                          "            VButton { text: 'OK'; compact: true; visible: false }\n"
                          "        }\n"
                          "        VCallout {\n"
                          "            objectName: 'withButton'; width: 400; compact: true; icon: 'alert-circle'\n"
                          "            text: 'Held back'\n"
                          "            VButton { text: 'OK'; compact: true }\n"
                          "        }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/callouticon.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(root.get())));
        // The distance from the message's vertical middle down to the icon's vertical middle.
        auto iconBelowMessage = [&](const char *name) {
            auto *callout = root->findChild<QQuickItem *>(name);
            QQuickItem *icon = findItem(callout, "calloutIcon");
            QQuickItem *label = findItem(callout, "calloutText");
            return icon->mapToItem(callout, QPointF(0, icon->height() / 2)).y()
                   - label->mapToItem(callout, QPointF(0, label->height() / 2)).y();
        };
        QTRY_VERIFY(findItem(root->findChild<QQuickItem *>("plain"), "calloutText")->property("lineCount").toInt() > 2);
        QTRY_VERIFY2(iconBelowMessage("plain") < -10, qPrintable(QString::number(iconBelowMessage("plain"))));
        QTRY_VERIFY2(iconBelowMessage("hiddenButton") < -10, qPrintable(QString::number(iconBelowMessage("hiddenButton"))));
        QVERIFY2(std::abs(iconBelowMessage("withButton")) <= 1, qPrintable(QString::number(iconBelowMessage("withButton"))));
    }

    // #320: a callout whose message fits doesn't take wheel events. The pane it sits in, such as
    // DisplaysPane's ScrollView, still scrolls when the pointer is over the callout.
    void aCalloutThatFitsLeavesTheWheelToItsPane()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 300; height: 100; visible: true\n"
                          "    Flickable {\n"
                          "        objectName: 'pane'; anchors.fill: parent; contentHeight: 600\n"
                          "        VCallout { width: 300; compact: true; icon: 'alert-triangle'; text: 'Displays are reconnecting' }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/calloutwheel.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *pane = root->findChild<QQuickItem *>("pane");
        const QPoint over(150, 10);
        QWheelEvent wheel(over, window->mapToGlobal(over), QPoint(0, -120), QPoint(0, -120), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_VERIFY2(pane->property("contentY").toReal() > 0, qPrintable(pane->property("contentY").toString()));
    }

    // #320: screens draw the tinted, bordered callout shape with VCallout. A screen that draws its own
    // copy stops matching the other screens when the style changes.
    void calloutsUseVCallout()
    {
        const QRegularExpression border(QStringLiteral(R"(Theme\.(?:warning|danger|live)Border)"));
        const QList<QmlSource> sources = appQmlSources();
        QVERIFY(sources.size() > 20);
        QStringList offenders;
        for (const auto &[name, source] : sources) {
            if (name != QLatin1String("VCallout.qml") && name != QLatin1String("Theme.qml") && border.match(source).hasMatch())
                offenders << name;
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(", ") + QStringLiteral(": use VCallout")));
    }

    // #265: a text field inside a dialog is a step darker than the dialog, so it's clear where to type.
    void dialogFieldsAreRecessed()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Item {\n"
                          "    NameDialog { objectName: 'nameDialog' }\n"
                          "    PasteSongDialog { objectName: 'pasteDialog' }\n"
                          "    PastePassageDialog { objectName: 'passageDialog' }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/dialogfields.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));

        // A TextField or ComboBox paints its `background`; the passage box is a Rectangle.
        auto fill = [](QObject *control) {
            auto *background = control ? control->property("background").value<QObject *>() : nullptr;
            return (background ? background : control)->property("color").value<QColor>();
        };
        auto *theme = engine.singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QVERIFY(theme);
        const QColor recessed = theme->property("bgPanel").value<QColor>();
        for (const auto &[dialogName, fieldName] : {std::pair{"nameDialog", "nameField"},
                                                    {"pasteDialog", "pasteTitle"},
                                                    {"passageDialog", "passageField"}}) {
            auto *dialog = root->findChild<QObject *>(dialogName);
            QVERIFY(dialog);
            auto *field = dialog->findChild<QObject *>(fieldName);
            QVERIFY2(field, fieldName);
            // The step below the dialog, not just "darker": a bgWindow field would be too dark.
            QCOMPARE(fill(field), recessed);
            QVERIFY(relativeLuminance(fill(field)) < relativeLuminance(fill(dialog)));
        }
    }

    // #280: one dialog can open over another, such as Update over the plan picker. The count, which
    // blocks the output keys, stays above zero until the last dialog closes. The colour picker counts too.
    void openDialogsCountsUntilTheLastOneCloses()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 800; height: 600\n"
                          "    VDialog { objectName: 'under'; title: 'Under' }\n"
                          "    VDialog { objectName: 'over'; title: 'Over' }\n"
                          "    VColorDialog { objectName: 'colour' }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/opendialogs.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *openDialogs = engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        auto *under = root->findChild<QObject *>("under");
        auto *over = root->findChild<QObject *>("over");
        auto *colour = root->findChild<QObject *>("colour");
        QVERIFY(openDialogs && under && over && colour);
        auto count = [&] { return openDialogs->property("count").toInt(); };

        QCOMPARE(count(), 0);
        QVERIFY(QMetaObject::invokeMethod(under, "open"));
        QVERIFY(QMetaObject::invokeMethod(over, "open"));
        QTRY_COMPARE(count(), 2);
        QVERIFY(QMetaObject::invokeMethod(over, "close"));
        QTRY_VERIFY(!over->property("visible").toBool());
        QCOMPARE(count(), 1);
        QVERIFY(QMetaObject::invokeMethod(under, "close"));
        QTRY_COMPARE(count(), 0);

        QVERIFY(QMetaObject::invokeMethod(colour, "open"));
        QTRY_COMPARE(count(), 1);
        QVERIFY(QMetaObject::invokeMethod(colour, "close"));
        QTRY_COMPARE(count(), 0);
    }

    // On macOS a colour picker is the modeless native colour panel, so the operator can leave it
    // open behind the main window (#442). Cancelling the pickers closes them as Cancel would. They
    // apply nothing, and other dialogs stay open.
    void cancellingColorPickersRejectsOnlyThem()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 800; height: 600\n"
                          "    VDialog { objectName: 'dialog'; title: 'Dialog' }\n"
                          "    VColorDialog { objectName: 'open' }\n"
                          "    VColorDialog { objectName: 'closed' }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/cancelcolorpickers.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *openDialogs = engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        auto *dialog = root->findChild<QObject *>("dialog");
        auto *open = root->findChild<QObject *>("open");
        auto *closed = root->findChild<QObject *>("closed");
        QVERIFY(openDialogs && dialog && open && closed);
        QSignalSpy accepted(open, SIGNAL(accepted()));
        QSignalSpy rejected(open, SIGNAL(rejected()));
        QSignalSpy closedRejected(closed, SIGNAL(rejected()));

        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QVERIFY(QMetaObject::invokeMethod(open, "open"));
        QTRY_COMPARE(openDialogs->property("count").toInt(), 2);

        QVERIFY(QMetaObject::invokeMethod(openDialogs, "cancelUnattended", Q_ARG(QVariant, QVariant::fromValue(nullptr))));
        QTRY_VERIFY(!open->property("visible").toBool());
        QCOMPARE(rejected.count(), 1);
        QCOMPARE(accepted.count(), 0);
        QCOMPARE(closedRejected.count(), 0);
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(openDialogs->property("count").toInt(), 1);
    }

    // #614. A dialog left open in a side window, such as Settings, would block the output keys. It is
    // cancelled when the operator goes back to the operator window or closes the side window. A dialog in
    // any other window stays open.
    void aQuestionLeftOpenInASideWindowIsCancelled_data()
    {
        QTest::addColumn<bool>("closeWindow");
        QTest::newRow("going back") << false;
        QTest::newRow("closing the window") << true;
    }
    void aQuestionLeftOpenInASideWindowIsCancelled()
    {
        QFETCH(bool, closeWindow);
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    id: main\n"
                          "    width: 800; height: 600; visible: true\n"
                          "    VDialog { objectName: 'mainDialog'; title: 'Main' }\n"
                          "    SideWindow {\n"
                          "        objectName: 'side'\n"
                          "        operatorWindow: main\n"
                          "        width: 600; height: 400; visible: true\n"
                          "        VDialog { objectName: 'open'; title: 'Open' }\n"
                          "        VDialog { objectName: 'closed'; title: 'Closed' }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/sidewindowquestion.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *openDialogs = engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        auto *side = root->findChild<QQuickWindow *>("side");
        auto *mainDialog = root->findChild<QObject *>("mainDialog");
        auto *open = root->findChild<QObject *>("open");
        auto *closed = root->findChild<QObject *>("closed");
        QVERIFY(openDialogs && side && mainDialog && open && closed);
        QSignalSpy accepted(open, SIGNAL(accepted()));
        QSignalSpy rejected(open, SIGNAL(rejected()));
        QSignalSpy closedRejected(closed, SIGNAL(rejected()));
        QVERIFY(QMetaObject::invokeMethod(mainDialog, "open"));
        QVERIFY(QMetaObject::invokeMethod(open, "open"));
        QTRY_COMPARE(openDialogs->property("count").toInt(), 2);

        if (closeWindow)
            side->close();
        else
            QVERIFY(QMetaObject::invokeMethod(openDialogs, "cancelUnattended", Q_ARG(QVariant, QVariant::fromValue(nullptr))));
        QTRY_VERIFY(!open->property("visible").toBool());
        QCOMPARE(rejected.count(), 1);
        QCOMPARE(accepted.count(), 0);
        QCOMPARE(closedRejected.count(), 0);
        QVERIFY(mainDialog->property("visible").toBool());
        QCOMPARE(openDialogs->property("count").toInt(), 1);
    }

    // The same for a menu (#570), also for one that has no parent until it opens.
    void aMenuLeftOpenInASideWindowCloses_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("a child") << "child";
        QTest::newRow("without a parent") << "orphan";
    }
    void aMenuLeftOpenInASideWindowCloses()
    {
        QFETCH(QString, name);
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            import Visualis.Ui
            Window {
                id: main
                width: 800; height: 600; visible: true
                VMenu { id: mainMenu; objectName: "mainMenu"; VMenuItem { text: "Main" } }
                SideWindow {
                    id: side
                    operatorWindow: main
                    width: 600; height: 400; visible: true
                    property VMenu orphan: VMenu { objectName: "orphan"; VMenuItem { text: "Item" } }
                    VMenu { id: child; objectName: "child"; VMenuItem { text: "Item" } }
                }
                function openIn(name) { (name === "child" ? child : side.orphan).popup(side.contentItem, 10, 10) }
                function openMain() { mainMenu.popup(main.contentItem, 10, 10) }
            }
        )", QUrl());
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *openDialogs = engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        auto *menu = root->findChild<QObject *>(name);
        auto *mainMenu = root->findChild<QObject *>("mainMenu");
        QVERIFY(openDialogs && menu && mainMenu);
        QVERIFY(QMetaObject::invokeMethod(root.get(), "openMain"));
        QVERIFY(QMetaObject::invokeMethod(root.get(), "openIn", Q_ARG(QVariant, name)));
        QTRY_COMPARE(openDialogs->property("count").toInt(), 2);

        QVERIFY(QMetaObject::invokeMethod(openDialogs, "cancelUnattended", Q_ARG(QVariant, QVariant::fromValue(nullptr))));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(mainMenu->property("visible").toBool());
        QCOMPARE(openDialogs->property("count").toInt(), 1);
    }

    // #614. Closing a side window cancels only what is open in that window. What is open in another side window
    // or in the operator window stays open.
    void closingASideWindowCancelsOnlyItsOwnDialogs()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    id: main\n"
                          "    width: 800; height: 600; visible: true\n"
                          "    VColorDialog { objectName: 'mainPicker' }\n"
                          "    VComboBox { objectName: 'mainDropdown'; focusPolicy: Qt.NoFocus; model: ['One', 'Two'] }\n"
                          "    SideWindow {\n"
                          "        objectName: 'first'\n"
                          "        operatorWindow: main\n"
                          "        width: 600; height: 400; visible: true\n"
                          "        VDialog { objectName: 'firstDialog'; title: 'First' }\n"
                          "        VComboBox { objectName: 'firstDropdown'; focusPolicy: Qt.NoFocus; model: ['One', 'Two'] }\n"
                          "    }\n"
                          "    SideWindow {\n"
                          "        objectName: 'second'\n"
                          "        operatorWindow: main\n"
                          "        width: 600; height: 400; visible: true\n"
                          "        VDialog { objectName: 'secondDialog'; title: 'Second' }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/twosidewindows.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        const auto popup = [&root](const char *name) {
            auto *found = root->findChild<QObject *>(name);
            const QVariant dropdown = found->property("popup");
            return dropdown.isValid() ? dropdown.value<QObject *>() : found;
        };
        QObject *mainPicker = popup("mainPicker");
        QObject *mainDropdown = popup("mainDropdown");
        const QList<QObject *> inFirst{popup("firstDialog"), popup("firstDropdown")};
        QObject *inSecond = popup("secondDialog");
        const auto open = [](QObject *p) { return p->property("visible").toBool(); };
        for (QObject *p : QList<QObject *>{mainPicker, mainDropdown, inSecond} + inFirst) {
            QVERIFY(QMetaObject::invokeMethod(p, "open"));
            QTRY_VERIFY(open(p));
        }

        root->findChild<QQuickWindow *>("second")->close();
        QTRY_VERIFY(!open(inSecond));
        QTest::qWait(50);   // nothing to wait for: show that the others stay open
        for (QObject *p : QList<QObject *>{mainPicker, mainDropdown} + inFirst)
            QVERIFY(open(p));

        root->findChild<QQuickWindow *>("first")->close();
        for (QObject *p : inFirst)
            QTRY_VERIFY(!open(p));
        QTest::qWait(50);
        QVERIFY(open(mainPicker) && open(mainDropdown));
    }

    // OK in the native panel closes the panel before it accepts, and the closing panel can give
    // the focus back to the main window, which cancels the pickers. OK must still win.
    void anOkInTheSameStepAsTheCancelStillApplies()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 800; height: 600\n"
                          "    VColorDialog { objectName: 'picker' }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/okaftercancel.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *openDialogs = engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        auto *picker = root->findChild<QObject *>("picker");
        QVERIFY(openDialogs && picker);
        QSignalSpy accepted(picker, SIGNAL(accepted()));
        QSignalSpy rejected(picker, SIGNAL(rejected()));
        QVERIFY(QMetaObject::invokeMethod(picker, "open"));
        QTRY_COMPARE(openDialogs->property("count").toInt(), 1);

        QVERIFY(QMetaObject::invokeMethod(openDialogs, "cancelUnattended", Q_ARG(QVariant, QVariant::fromValue(nullptr))));
        QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
        QTRY_COMPARE(openDialogs->property("count").toInt(), 0);
        QTest::qWait(50);   // nothing to wait for: show that no late reject follows
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(rejected.count(), 0);
    }

    // #464: the dialog closes on the first click of a double-click on its Cancel button, its close
    // button or its scrim. The second click lands where the dialog was, for example on a slide
    // tile, which would go live. The second click must have no effect. The output keys work again
    // as soon as the dialog closes.
    void aDoubleClickThatClosesADialogDoesNothingUnderIt_data()
    {
        QTest::addColumn<QString>("on");
        QTest::newRow("footer button") << "cancel";
        QTest::newRow("header close button") << "dialogClose";
        QTest::newRow("scrim") << "";
    }

    void aDoubleClickThatClosesADialogDoesNothingUnderIt()
    {
        QFETCH(QString, on);
        QQmlApplicationEngine engine;
        DialogOverClicks d;
        QVERIFY(openDialogOverClicks(engine, d));
        auto *openDialogs = engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        QVERIFY(openDialogs);
        QPoint at(20, 20);
        if (!on.isEmpty()) {
            auto *button = d.root->findChild<QQuickItem *>(on);
            QVERIFY(button);
            at = centreOf(*button);
        }

        QTest::mouseDClick(d.window, Qt::LeftButton, {}, at);
        QTRY_VERIFY(!d.dialog->property("visible").toBool());
        QCOMPARE(openDialogs->property("count").toInt(), 0);
        QCOMPARE(d.clicks(), 0);
    }

    // #490: a menu or a combo box's popup closes on the first click of a double-click on one of its
    // items. The second click lands where the popup was, for example on a slide tile, which would go
    // live. The item must trigger once, and the second click must have no effect.
    void aDoubleClickThatClosesAMenuDoesNothingUnderIt_data()
    {
        QTest::addColumn<QString>("on");
        QTest::newRow("menu item") << "item";
        QTest::newRow("submenu item") << "subItem";
        QTest::newRow("combo box entry") << "entry";
    }

    void aDoubleClickThatClosesAMenuDoesNothingUnderIt()
    {
        QFETCH(QString, on);
        QQmlApplicationEngine engine;
        MenusOverClicks m;
        QVERIFY(loadMenusOverClicks(engine, m));
        const MenusOverClicks::Opened opened = m.openTo(on);
        QVERIFY(opened.target && opened.popup);

        QTest::mouseDClick(m.window, Qt::LeftButton, {}, centreOf(*opened.target));
        QTRY_VERIFY(!opened.popup->property("visible").toBool());
        QCOMPARE(m.picks(), 1);
        QCOMPARE(m.clicks(), 0);
        QCOMPARE(m.doubleClicks(), 0);
    }

    // A submenu that isn't offered (#574) takes no room in its menu, and the arrow keys pass over it.
    void theArrowKeysPassOverASubmenuThatIsNotOffered()
    {
        QQmlApplicationEngine engine;
        MenusOverClicks m;
        QVERIFY(loadMenusOverClicks(engine, m));
        QQuickItem *title = submenuItem(m.menu, m.submenu);
        QVERIFY(title);
        m.submenu->setProperty("offered", false);
        QVERIFY(m.openMenu());
        QVERIFY(!title->isVisible());
        QCOMPARE(title->height(), 0.0);
        QTest::keyClick(m.window, Qt::Key_Down);
        QTRY_COMPARE(m.menu->property("currentIndex").toInt(), 0);
        QTest::keyClick(m.window, Qt::Key_Down);
        QTest::qWait(50);   // nothing to wait for: show that it stays on the last item it can reach
        QCOMPARE(m.menu->property("currentIndex").toInt(), 0);
        QVERIFY(!m.submenu->property("visible").toBool());

        m.submenu->setProperty("offered", true);
        QTest::keyClick(m.window, Qt::Key_Down);
        QTRY_COMPARE(m.menu->property("currentIndex").toInt(), 1);

        // The submenu was disabled before the menu left it out. When the menu offers it again, it's still disabled.
        m.submenu->setProperty("offered", false);
        m.submenu->setProperty("enabled", false);
        m.submenu->setProperty("offered", true);
        QVERIFY(title->isVisible());
        QVERIFY(!title->isEnabled());
    }

    // A left click outside an open menu only closes it (#570). The second click of a double-click there does
    // nothing either. If a slide tile got either click, the slide would go live.
    void aDoubleClickOutsideAnOpenMenuOnlyClosesIt()
    {
        QQmlApplicationEngine engine;
        MenusOverClicks m;
        QVERIFY(loadMenusOverClicks(engine, m));
        QVERIFY(m.openMenu());

        QTest::mouseDClick(m.window, Qt::LeftButton, {}, QPoint(400, 500));
        QTRY_VERIFY(!m.menu->property("visible").toBool());
        QCOMPARE(m.clicks(), 0);
        QCOMPARE(m.doubleClicks(), 0);
    }

    // A fast operator right-clicks and then clicks an item before the next frame (#570). The menu was shorter the last
    // time it opened, and the items below its old end must take the click too.
    void aMenuThatGrowsTakesAClickAtOnce_data()
    {
        QTest::addColumn<QPoint>("at");
        QTest::newRow("it fits below the pointer") << QPoint(20, 20);
        QTest::newRow("it moves up to fit") << QPoint(20, 400);
    }
    void aMenuThatGrowsTakesAClickAtOnce()
    {
        QFETCH(QPoint, at);
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            import Visualis.Ui
            Window {
                id: win
                width: 400; height: 600; visible: true
                property bool grown: false
                property int chosen: -1
                VMenu {
                    objectName: "menu"
                    VMenuItem { text: "0"; onTriggered: win.chosen = 0 }
                    Repeater {
                        model: 14
                        VMenuItem {
                            required property int index
                            text: index + 1
                            offered: win.grown || index === 13
                            onTriggered: win.chosen = index + 1
                        }
                    }
                }
            }
        )", QUrl());
        std::unique_ptr<QObject> root(component.create());
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY2(window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *menu = window->findChild<QObject *>("menu");
        for (const int i : {1, 3, 8, 14}) {
            window->setProperty("grown", false);
            QVERIFY(QMetaObject::invokeMethod(menu, "popup", Q_ARG(QPointF, QPointF(at))));
            QTRY_COMPARE(menu->property("height").toInt(), 2 * 28 + 8);
            QVERIFY(QMetaObject::invokeMethod(menu, "close"));
            QTRY_VERIFY(!menu->property("visible").toBool());

            window->setProperty("grown", true);
            QVERIFY(QMetaObject::invokeMethod(menu, "popup", Q_ARG(QPointF, QPointF(at))));
            QQuickItem *entry = nullptr;
            QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i)));
            QCOMPARE(entry->y(), i * 28.0);
            QVERIFY(clickCentre(window, entry));
            QCOMPARE(window->property("chosen").toInt(), i);
        }
    }

    // A menu leaves out the items that never apply, and the arrow keys skip them (#570). A separator
    // shows only between items that show.
    void aMenuLeavesOutItemsAndTheSeparatorsAroundThem()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import QtQuick.Controls\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 400; height: 400; visible: true\n"
                          "    VMenu {\n"
                          "        objectName: 'menu'\n"
                          "        VMenuItem { objectName: 'a'; text: 'A'; offered: false }\n"
                          "        VMenuSeparator { objectName: 'afterA' }\n"
                          "        VMenuItem { objectName: 'b'; text: 'B' }\n"
                          "        VMenuSeparator { objectName: 'afterB' }\n"
                          "        VMenuItem { objectName: 'c'; offered: false\n"
                          "                    text: 'A label that is much longer than all the others in this menu' }\n"
                          "        VMenuSeparator { objectName: 'afterC' }\n"
                          "        VMenuItem { objectName: 'd'; text: 'D' }\n"
                          "        VMenuSeparator { objectName: 'afterD' }\n"
                          "        VMenuItem { objectName: 'e'; text: 'E'; offered: false }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/offereditems.qml"));
        const std::unique_ptr<QObject> root(component.create());
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY2(window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *menu = root->findChild<QObject *>("menu");
        const auto entry = [&](int i) {
            QQuickItem *found = nullptr;
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, found), Q_ARG(int, i));
            return found;
        };
        // Items added as the menu opens are in place at once, so a quick click hits the right one.
        QVERIFY(entry(0)->setProperty("offered", true));
        QVERIFY(QMetaObject::invokeMethod(menu, "popup", Q_ARG(QPointF, QPointF(20, 20))));
        QCOMPARE(entry(2)->y(), entry(0)->height() + entry(1)->height());
        QVERIFY(entry(0)->setProperty("offered", false));
        QTRY_VERIFY(menu->property("opened").toBool());
        const auto shown = [&] {
            QStringList names;
            for (int i = 0; i < menu->property("count").toInt(); ++i) {
                QQuickItem *entry = nullptr;
                QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i));
                if (entry->isVisible() && entry->height() > 0)
                    names << entry->objectName();
            }
            return names.join(' ');
        };
        QCOMPARE(shown(), "b afterB d");
        QCOMPARE(menu->property("width").toReal(), menu->property("minimumWidth").toReal());
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(menu->property("currentIndex").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(menu->property("currentIndex").toInt(), 6);

        QVERIFY(popupItem(menu, "a")->setProperty("offered", true));
        QVERIFY(popupItem(menu, "c")->setProperty("offered", true));
        QTRY_COMPARE(shown(), "a afterA b afterB c afterC d");
    }

    // #280: this test scans the source, so a new dialog can't skip the count that blocks the output keys.
    // It fails on a plain Dialog, ColorDialog or MessageDialog outside VDialog and VColorDialog, including
    // one declared as an inline component or with a module prefix. It also fails on a popup that declares
    // `modal:` as anything but `false` (a binding counts) unless a CountsAsOpen is one of its direct
    // children. It doesn't see a popup that's modal without that line, such as a Drawer (modal by
    // default) or one set modal from JS, and it doesn't check that the tracker binds `open`.
    // It doesn't check FileDialog and FolderDialog. They weren't counted before #280 either, because on
    // macOS they're native sheets that deactivate the window, and that blocks the keys.
    void dialogsAndModalPopupsCountThemselves()
    {
        const QRegularExpression plain(
            QStringLiteral(R"((?<![\w.])(?:\w+\.)?(?:Dialog|ColorDialog|MessageDialog)\s*\{)"));
        // Not `Overlay.modal:`, which styles the scrim.
        const QRegularExpression modal(QStringLiteral(R"((?<![\w.])modal\s*:(?!\s*false\b))"));
        const QRegularExpression tracker(QStringLiteral(R"(\bCountsAsOpen\s*\{)"));
        // Whether the object around `pos` has a CountsAsOpen among its direct children.
        const auto tracked = [&tracker](const QString &s, qsizetype pos) {
            qsizetype open = pos;
            for (int depth = 0; --open >= 0;) {
                if (s[open] == u'}') {
                    ++depth;
                } else if (s[open] == u'{') {
                    if (depth == 0)
                        break;
                    --depth;
                }
            }
            for (qsizetype i = open + 1, depth = 0; i < s.size() && depth >= 0; ++i) {
                if (s[i] == u'{')
                    ++depth;
                else if (s[i] == u'}')
                    --depth;
                else if (depth == 0 && s[i] == u'C'
                         && tracker.match(s, i, QRegularExpression::NormalMatch,
                                          QRegularExpression::AnchorAtOffsetMatchOption).hasMatch())
                    return true;
            }
            return false;
        };
        const QList<QmlSource> sources = appQmlSources();
        QVERIFY(sources.size() > 20);   // found the sources
        QStringList offenders;
        for (const auto &[name, source] : sources) {
            const bool base = name == QLatin1String("VDialog.qml") || name == QLatin1String("VColorDialog.qml");
            if (!base && plain.match(source).hasMatch())
                offenders << name + QStringLiteral(" (plain dialog)");
            for (auto m = modal.globalMatch(source); m.hasNext();) {
                if (!tracked(source, m.next().capturedStart()))
                    offenders << name + QStringLiteral(" (modal, not counted)");
            }
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(", ")));
    }

    // #457: every combo box must be a VComboBox. A VComboBox's popup counts in OpenDialogs, so a
    // new combo box can't leave the app-wide keys active while its popup is open. A VComboBox that
    // sets its own `popup:` loses that count, so the test fails on it too. PlanPickerDialog's plain
    // ComboBox is inside a VDialog, and the VDialog counts.
    void comboBoxesCountThemselves()
    {
        const QRegularExpression plain(QStringLiteral(R"((?<![\w.])(?:\w+\.)?ComboBox\s*\{)"));
        const QRegularExpression ours(QStringLiteral(R"((?<![\w.])VComboBox\s*\{)"));
        const QRegularExpression popup(QStringLiteral(R"(\bpopup\s*:)"));
        // Returns whether the object whose `{` ends at `end` sets `popup:` itself, not in a child object.
        const auto setsPopup = [&popup](const QString &s, qsizetype end) {
            for (qsizetype i = end, depth = 0; i < s.size() && depth >= 0; ++i) {
                if (s[i] == u'{')
                    ++depth;
                else if (s[i] == u'}')
                    --depth;
                else if (depth == 0 && s[i] == u'p'
                         && popup.match(s, i, QRegularExpression::NormalMatch,
                                        QRegularExpression::AnchorAtOffsetMatchOption).hasMatch())
                    return true;
            }
            return false;
        };
        const QList<QmlSource> sources = appQmlSources();
        QVERIFY(sources.size() > 20);   // found the sources
        QStringList offenders;
        for (const auto &[name, source] : sources) {
            const bool exempt = name == QLatin1String("VComboBox.qml") || name == QLatin1String("PlanPickerDialog.qml");
            if (!exempt && plain.match(source).hasMatch())
                offenders << name + QStringLiteral(" (plain ComboBox)");
            for (auto m = ours.globalMatch(source); m.hasNext();) {
                if (setsPopup(source, m.next().capturedEnd()))
                    offenders << name + QStringLiteral(" (VComboBox with its own popup)");
            }
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(", ")));
    }

    // #265: a disabled control draws its text and icon in textTertiary at 0.6 opacity.
    void disabledControlsAreMutedAt60Percent()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Item {\n"
            "    VButton { objectName: 'button'; text: 'Save'; enabled: false }\n"
            "    VButton { objectName: 'primary'; text: 'Import'; variant: 'primary'; enabled: false }\n"
            "    VIconButton { objectName: 'icon'; iconName: 'plus'; enabled: false }\n"
            "    VButton { objectName: 'enabled'; text: 'Save' }\n"
            "    VComboBox { objectName: 'combo'; model: ['Lyrics']; enabled: false }\n"
            "    VStepper { objectName: 'stepper'; value: 4; enabled: false }\n"
            "    VSlider { objectName: 'slider'; enabled: false }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/disabled.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto *button = root->findChild<QQuickItem *>("button");
        auto *primary = root->findChild<QQuickItem *>("primary");
        auto *icon = root->findChild<QQuickItem *>("icon");
        auto *enabled = root->findChild<QQuickItem *>("enabled");
        auto *slider = root->findChild<QQuickItem *>("slider");
        QVERIFY(button && primary && icon && enabled && slider);
        const QColor muted("#6C7689");
        QCOMPARE(button->property("foregroundColor").value<QColor>(), muted);
        QCOMPARE(primary->property("foregroundColor").value<QColor>(), muted);
        // A disabled primary button looks like a disabled plain one: the same fill and outline.
        for (const char *prop : {"fillColor", "strokeColor"})
            QCOMPARE(primary->property(prop).value<QColor>(), button->property(prop).value<QColor>());
        QCOMPARE(icon->property("iconColor").value<QColor>(), muted);
        for (QQuickItem *control : {button, primary, icon, slider})
            QCOMPARE(control->opacity(), 0.6);
        QCOMPARE(enabled->opacity(), 1.0);
        QCOMPARE(enabled->property("foregroundColor").value<QColor>(), QColor("#ECEFF4"));

        // A disabled combo box or stepper mutes its text the same way.
        auto *combo = root->findChild<QQuickItem *>("combo");
        auto *stepper = root->findChild<QQuickItem *>("stepper");
        QVERIFY(combo && stepper);
        auto *comboText = combo->property("contentItem").value<QQuickItem *>();
        QVERIFY(comboText);
        QCOMPARE(comboText->property("color").value<QColor>(), muted);
        auto *valueInput = stepper->findChild<QQuickItem *>("valueInput");
        QVERIFY(valueInput);
        QCOMPARE(valueInput->property("color").value<QColor>(), muted);
    }

    // #318: a slider draws with Theme tokens instead of the Basic style's near-black handle and flat light bar.
    void sliderDrawsWithThemeTokens()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    id: win\n"
            "    width: 240; height: 100; visible: true\n"
            "    property real movedTo: -1\n"
            "    VSlider {\n"
            "        objectName: 'slider'\n"
            "        x: 20; y: 10; width: 200\n"
            "        value: 0.25\n"
            "        focusPolicy: Qt.StrongFocus\n"   // macOS defaults to TabFocus; Linux and Windows click-focus
            "        onMoved: win.movedTo = value\n"
            "    }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/slider.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto *slider = window->findChild<QQuickItem *>("slider");
        QVERIFY(slider);
        auto *track = slider->property("background").value<QQuickItem *>();
        auto *handle = slider->property("handle").value<QQuickItem *>();
        auto *fill = slider->findChild<QQuickItem *>("sliderFill");
        QVERIFY(track && handle && fill);

        // Elevated Slate: a recessed track, a non-accent fill up to the value, and a light handle that is never black.
        QCOMPARE(track->property("color").value<QColor>(), QColor("#313640"));
        auto *trackBorder = track->property("border").value<QObject *>();
        QVERIFY(trackBorder);
        QCOMPARE(trackBorder->property("color").value<QColor>(), QColor("#424857"));
        QCOMPARE(fill->property("color").value<QColor>(), QColor("#5C6477"));
        QVERIFY(qAbs(fill->width() - 0.25 * track->width()) < 1.0);
        QCOMPARE(handle->property("color").value<QColor>(), QColor("#ECEFF4"));
        auto *handleBorder = handle->property("border").value<QObject *>();
        QVERIFY(handleBorder);
        QCOMPARE(handleBorder->property("width").toReal(), 1.0);

        // Pressing on the track moves the value to that point. The handle and fill turn accent until the press ends.
        const QPoint at = slider->mapToScene(QPointF(slider->width() * 0.75, slider->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
        QTRY_COMPARE(handle->property("color").value<QColor>(), QColor("#4C8BF5"));
        QTRY_COMPARE(fill->property("color").value<QColor>(), QColor("#4C8BF5"));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
        QTRY_VERIFY(qAbs(root->property("movedTo").toDouble() - 0.75) < 0.05);
        QTRY_COMPARE(handle->property("color").value<QColor>(), QColor("#ECEFF4"));
        QVERIFY(slider->hasActiveFocus());
        QCOMPARE(handleBorder->property("width").toReal(), 1.0);   // a click shows no focus ring

        // Keyboard focus shows as an accent ring on the handle, like the other focusable controls.
        slider->setFocus(false);
        slider->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE(handleBorder->property("width").toReal(), 2.0);
        QCOMPARE(handleBorder->property("color").value<QColor>(), QColor("#4C8BF5"));
    }

    // #451: a check box draws with Theme tokens instead of the Basic style's near-black or white box.
    void checkBoxDrawsWithThemeTokens()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    id: win\n"
            "    width: 240; height: 120; visible: true\n"
            "    property int toggles: 0\n"
            "    VCheckBox {\n"
            "        objectName: 'box'\n"
            "        x: 10; y: 10\n"
            "        focusPolicy: Qt.StrongFocus\n"   // macOS defaults to TabFocus; Linux and Windows click-focus
            "        onToggled: win.toggles++\n"
            "    }\n"
            "    VCheckBox { objectName: 'labelled'; x: 10; y: 40; text: 'Shadow' }\n"
            "    VCheckBox { objectName: 'disabled'; x: 10; y: 70; text: 'KJV'; enabled: false }\n"
            "    VCheckBox { objectName: 'mirrored'; x: 120; y: 10; text: 'Shadow'; LayoutMirroring.enabled: true }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/checkbox.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto *box = window->findChild<QQuickItem *>("box");
        QVERIFY(box);
        auto *indicator = box->property("indicator").value<QQuickItem *>();
        auto *check = box->findChild<QQuickItem *>("checkBoxCheck");
        QVERIFY(indicator && check);
        auto *border = indicator->property("border").value<QObject *>();
        QVERIFY(border);
        const auto fill = [&] { return indicator->property("color").value<QColor>(); };
        const auto stroke = [&] { return border->property("color").value<QColor>(); };
        const QColor panel("#272B33"), surface("#313640"), accent("#4C8BF5");

        // An unchecked box is panel-colored. Its outline has 3:1 contrast on panel and surface, the WCAG non-text
        // minimum.
        QCOMPARE(fill(), panel);
        QCOMPARE(stroke(), QColor("#A6B0C3"));
        QCOMPARE(border->property("width").toReal(), 1.0);
        QVERIFY(!check->isVisible());
        for (const QColor &behind : {panel, surface})
            QVERIFY2(contrastRatio(stroke(), behind) >= 3.0, qPrintable(behind.name()));
        // Without a label, the box has no gap after it.
        QCOMPARE(box->implicitWidth(), indicator->width() + box->property("leftPadding").toReal()
                                           + box->property("rightPadding").toReal());

        // A click checks the box. The checked box has an accent fill and a white check, both at 3:1 contrast or more.
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centreOf(*box));
        QTRY_VERIFY(box->property("checked").toBool());
        QCOMPARE(root->property("toggles").toInt(), 1);
        QCOMPARE(fill(), accent);
        QCOMPARE(stroke(), accent);
        QVERIFY(check->isVisible());
        const QColor glyph = check->property("color").value<QColor>();
        QCOMPARE(glyph, QColor("#FFFFFF"));
        QVERIFY(contrastRatio(glyph, fill()) >= 3.0);
        QVERIFY(contrastRatio(fill(), panel) >= 3.0);
        QCOMPARE(border->property("width").toReal(), 1.0);   // a click shows no focus ring

        // Keyboard focus draws a ring around the box. The ring is accent on an unchecked box and textPrimary on a
        // checked box, because an accent ring wouldn't show against the accent fill.
        box->setFocus(false);
        box->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE(border->property("width").toReal(), 2.0);
        QCOMPARE(stroke(), QColor("#ECEFF4"));
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!box->property("checked").toBool());
        QCOMPARE(root->property("toggles").toInt(), 2);
        QCOMPARE(stroke(), accent);

        // A label is textPrimary. A disabled box is muted like the other controls (#265).
        auto *labelled = window->findChild<QQuickItem *>("labelled");
        auto *disabled = window->findChild<QQuickItem *>("disabled");
        QVERIFY(labelled && disabled);
        auto *label = labelled->property("contentItem").value<QQuickItem *>();
        auto *disabledLabel = disabled->property("contentItem").value<QQuickItem *>();
        QVERIFY(label && disabledLabel);
        QCOMPARE(label->property("color").value<QColor>(), QColor("#ECEFF4"));
        QCOMPARE(disabledLabel->property("color").value<QColor>(), QColor("#6C7689"));
        QCOMPARE(disabled->opacity(), 0.6);
        QCOMPARE(labelled->opacity(), 1.0);

        // In a right-to-left layout, the box sits at the right end with the label before it.
        auto *mirrored = window->findChild<QQuickItem *>("mirrored");
        QVERIFY(mirrored);
        auto *mirroredBox = mirrored->property("indicator").value<QQuickItem *>();
        auto *mirroredLabel = mirrored->property("contentItem").value<QQuickItem *>();
        QVERIFY(mirroredBox && mirroredLabel);
        QCOMPARE(mirroredBox->x() + mirroredBox->width() + mirrored->property("rightPadding").toReal(),
                 mirrored->width());
        QCOMPARE(mirroredLabel->property("leftPadding").toReal(), 0.0);
        QCOMPARE(mirroredLabel->property("rightPadding").toReal(),
                 mirroredBox->width() + mirrored->property("spacing").toReal());
    }

    // #451: a radio button has VCheckBox's look in a circle, with a white dot when checked.
    void radioButtonDrawsWithThemeTokens()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    width: 240; height: 80; visible: true\n"
            "    VRadioButton { objectName: 'first'; x: 10; y: 10; text: 'Single'; checked: true }\n"
            "    VRadioButton { objectName: 'second'; x: 10; y: 40; text: 'Side by side' }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/radiobutton.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto *first = window->findChild<QQuickItem *>("first");
        auto *second = window->findChild<QQuickItem *>("second");
        QVERIFY(first && second);
        auto *circle = second->property("indicator").value<QQuickItem *>();
        auto *dot = second->findChild<QQuickItem *>("radioButtonDot");
        auto *label = second->property("contentItem").value<QQuickItem *>();
        QVERIFY(circle && dot && label);
        auto *border = circle->property("border").value<QObject *>();
        QVERIFY(border);
        const QColor panel("#272B33"), surface("#313640"), accent("#4C8BF5");

        // Unchecked: a round panel-colored circle with an outline at 3:1 on panel and surface, and no dot.
        QCOMPARE(circle->property("radius").toReal(), circle->width() / 2);
        QCOMPARE(circle->property("color").value<QColor>(), panel);
        const QColor outline = border->property("color").value<QColor>();
        QCOMPARE(outline, QColor("#A6B0C3"));
        for (const QColor &behind : {panel, surface})
            QVERIFY2(contrastRatio(outline, behind) >= 3.0, qPrintable(behind.name()));
        QVERIFY(!dot->isVisible());
        QCOMPARE(label->property("color").value<QColor>(), QColor("#ECEFF4"));

        // A click checks it and unchecks the other: an accent circle with a white dot at 3:1 or more.
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centreOf(*second));
        QTRY_VERIFY(second->property("checked").toBool());
        QVERIFY(!first->property("checked").toBool());
        QCOMPARE(circle->property("color").value<QColor>(), accent);
        QVERIFY(dot->isVisible());
        const QColor dotColor = dot->property("color").value<QColor>();
        QCOMPARE(dotColor, QColor("#FFFFFF"));
        QVERIFY(contrastRatio(dotColor, accent) >= 3.0);
    }

    // #318, #451: themed wrappers draw sliders, check boxes, radio buttons and spin boxes, so none uses the Basic
    // style's near-black or white look. The test fails on a plain control outside its wrapper, including one
    // declared as an inline component or written with a module prefix. VStepper isn't built on SpinBox, so the
    // SpinBox row names VStepper and the failure message says to use it.
    void everyControlUsesItsThemedWrapper_data()
    {
        QTest::addColumn<QString>("control");
        QTest::addColumn<QString>("wrapper");
        QTest::newRow("slider") << QStringLiteral("(?:Range)?Slider") << QStringLiteral("VSlider");
        QTest::newRow("check box") << QStringLiteral("CheckBox") << QStringLiteral("VCheckBox");
        QTest::newRow("radio button") << QStringLiteral("RadioButton") << QStringLiteral("VRadioButton");
        QTest::newRow("spin box") << QStringLiteral("SpinBox") << QStringLiteral("VStepper");
    }

    void everyControlUsesItsThemedWrapper()
    {
        QFETCH(QString, control);
        QFETCH(QString, wrapper);
        const QRegularExpression plain(QStringLiteral(R"((?<![\w.])(?:\w+\.)?%1\s*\{)").arg(control));
        QVERIFY(plain.isValid());
        const QList<QmlSource> sources = appQmlSources();
        QVERIFY(sources.size() > 20);   // found the sources
        QStringList offenders;
        for (const auto &[name, source] : sources) {
            if (name != wrapper + QLatin1String(".qml") && plain.match(source).hasMatch())
                offenders << name;
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(", ") + QStringLiteral(": use ") + wrapper));
    }

    // A VMenu widens to show its longest label in full, up to maximumWidth, and stays at
    // minimumWidth when every label fits (#281). The Basic style's menu list has no implicit
    // width, so without this the menu never grew and cut off long labels.
    void aMenuWidensToFitItsLongestLabel()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    width: 1200; height: 600\n"
                          "    VMenu {\n"
                          "        objectName: 'menu'\n"
                          "        minimumWidth: 160\n"
                          "        maximumWidth: 400\n"
                          "        VMenuItem { objectName: 'item'; text: 'Short' }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/menuwidth.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *menu = root->findChild<QObject *>("menu");
        auto *item = root->findChild<QQuickItem *>("item");
        QVERIFY(menu && item);
        auto label = [item]() -> QQuickItem * {
            for (auto *child : item->findChildren<QQuickItem *>()) {
                if (child->inherits("QQuickText"))
                    return child;
            }
            return nullptr;
        };
        QVERIFY(label());
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("opened").toBool());

        QCOMPARE(menu->property("width").toReal(), 160.0);
        item->setProperty("text", "Import a long list of things from somewhere far away…");
        QTRY_VERIFY(menu->property("width").toReal() > 160.0);
        QVERIFY(menu->property("width").toReal() < 400.0);
        QTRY_VERIFY(!label()->property("truncated").toBool());

        item->setProperty("text", QString(200, QLatin1Char('M')));
        QTRY_COMPARE(menu->property("width").toReal(), 400.0);
        QVERIFY(label()->property("truncated").toBool());
    }

    // A submenu's entry in a VMenu is a VMenuItem, so it has the app's look and arrow (#281).
    void aSubmenuEntryIsDrawnAsAVMenuItem()
    {
        QQmlApplicationEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window {\n"
                          "    VMenu {\n"
                          "        objectName: 'menu'\n"
                          "        VMenu { title: 'More' }\n"
                          "    }\n"
                          "}\n",
                          QUrl("qrc:/tst_uicomponents/submenu.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *menu = root->findChild<QObject *>("menu");
        QVERIFY(menu);
        QQuickItem *entry = nullptr;
        QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, 0)));
        QVERIFY(entry);
        QCOMPARE(entry->property("text").toString(), QStringLiteral("More"));
        QVERIFY2(entry->metaObject()->indexOfProperty("inChoiceList") >= 0, entry->metaObject()->className());
    }

    // #265: the live slide has a 3px orange border and a glow, and the next slide has a 2px teal
    // border. Neither looks like the blue selection border.
    void slideTilesMarkLiveNextAndSelectedApart()
    {
        QQmlApplicationEngine engine;
        visualis::Song song;
        song.id = QUuid::createUuid();
        song.groups = {visualis::Group{QUuid::createUuid(), "Verse 1", "", {"Amazing grace"}}};
        QVERIFY(engine.singletonInstance<visualis::LiveState *>("Visualis.Ui", "LiveState")
                    ->show(visualis::liveSong(song, {}, visualis::templateSet({}), {})));
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Item {\n"
            "    SlideTile { objectName: 'live'; width: 200; isCurrent: true }\n"
            "    SlideTile { objectName: 'next'; width: 200; isNext: true }\n"
            "    SlideTile { objectName: 'selected'; width: 200; isSelected: true }\n"
            "    SlideTile { objectName: 'plain'; width: 200 }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/slidetilestates.qml"));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        auto tile = [&](const char *name) { return root->findChild<QObject *>(name); };
        auto glowShows = [&](const char *name) {
            auto *glow = tile(name)->findChild<QQuickItem *>("liveGlow");
            return glow && glow->isVisible();
        };
        // The border as drawn: the stateBorder rectangle's pen.
        auto border = [&](const char *name, const char *prop) {
            auto *frame = tile(name)->findChild<QQuickItem *>("stateBorder");
            auto *pen = frame ? frame->property("border").value<QObject *>() : nullptr;
            return pen ? pen->property(prop) : QVariant();
        };
        QCOMPARE(border("live", "width").toReal(), 3.0);
        QCOMPARE(border("live", "color").value<QColor>(), QColor("#FF7A2F"));
        QVERIFY(glowShows("live"));
        QCOMPARE(border("next", "width").toReal(), 2.0);
        QCOMPARE(border("next", "color").value<QColor>(), QColor("#2DD4BF"));
        QVERIFY(!glowShows("next"));
        QCOMPARE(border("selected", "width").toReal(), 2.0);
        QCOMPARE(border("selected", "color").value<QColor>(), QColor("#4C8BF5"));
        QVERIFY(!glowShows("selected"));
        QCOMPARE(border("plain", "width").toReal(), 1.0);
        QVERIFY(!glowShows("plain"));
    }

    void allManifestIconsRenderViaVIconWithoutWarnings()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        auto *icons = engine.singletonInstance<QObject *>("Visualis.Ui", "Icons");
        QVERIFY(icons);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));

        const QStringList requiredNames = {
            "show", "edit", "reflow", "sidebar-left", "sidebar-right", "media-bin",
            "monitor", "clear-all", "layers", "play", "pause", "eye", "eye-off",
            "music", "list", "folder", "cloud-download", "search", "plus", "minus",
            "trash", "copy", "more-horizontal",
            "palette", "type", "align-left", "align-center", "align-right",
            "align-top", "align-middle", "align-bottom", "image", "sparkles", "sliders",
            "check", "chevron-right", "chevron-down", "chevron-left", "zoom-in", "zoom-out",
            "x", "alert-triangle", "alert-circle", "refresh-cw", "link", "unlink",
            "rotate-ccw", "video", "arrow-up", "arrow-down"
        };

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    width: 64; height: 64; visible: true\n"
            "    property alias icon: vicon\n"
            "    VIcon { id: vicon; name: 'music'; size: 18 }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/vicon.qml"));
        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY2(rootObj, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(rootObj.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *icon = rootObj->property("icon").value<QQuickItem *>();
        QVERIFY(icon);
        QCOMPARE(icon->implicitWidth(), 18.0);
        QCOMPARE(icon->implicitHeight(), 18.0);

        // Every required icon must exist and resolve to non-empty SVG path data.
        for (const QString &iconName : requiredNames) {
            icon->setProperty("name", iconName);
            const QString pathData = icon->property("pathData").toString();
            QVERIFY2(!pathData.trimmed().isEmpty(), qPrintable("Missing path for icon: " + iconName));
        }

        // Every registered icon in Icons.names must also resolve cleanly.
        const QStringList allNames = icons->property("names").toStringList();
        QVERIFY(allNames.size() >= requiredNames.size());
        for (const QString &iconName : allNames) {
            icon->setProperty("name", iconName);
            const QString pathData = icon->property("pathData").toString();
            QVERIFY2(!pathData.trimmed().isEmpty(), qPrintable("Empty path in Icons for: " + iconName));
        }

        // Unknown and empty names degrade safely with zero warnings.
        icon->setProperty("name", QStringLiteral("does-not-exist-icon"));
        QCOMPARE(icon->property("pathData").toString(), QString());
        icon->setProperty("name", QString());
        QCOMPARE(icon->property("pathData").toString(), QString());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));
    }

    // #363 review: an icon name the app's QML spells out is one Icons has, so no button or row
    // shows a blank gap where its icon should be.
    void everyIconTheQmlNamesExists()
    {
        QQmlApplicationEngine engine;
        auto *icons = engine.singletonInstance<QObject *>("Visualis.Ui", "Icons");
        QVERIFY(icons);
        const QStringList known = icons->property("names").toStringList();
        static const QRegularExpression named(QStringLiteral("iconName:\\s*\"([^\"]+)\""));
        int files = 0;
        QDirIterator it(QStringLiteral(":/qt/qml/Visualis/Ui"), {QStringLiteral("*.qml")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile file(it.next());
            QVERIFY(file.open(QIODevice::ReadOnly));
            ++files;
            const QString source = QString::fromUtf8(file.readAll());
            for (auto match = named.globalMatch(source); match.hasNext();) {
                const QString name = match.next().captured(1);
                QVERIFY2(known.contains(name), qPrintable(file.fileName() + ": no icon named " + name));
            }
        }
        QVERIFY(files > 10);   // the QML sources are there to read
    }

    void buttonIconButtonSegmentedAndSearchBehaveCleanly()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import QtQuick.Layouts\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    id: win\n"
            "    width: 480; height: 320; visible: true\n"
            "    property int buttonClicks: 0\n"
            "    property string mode: 'show'\n"
            "    property int activatedIndex: -1\n"
            "    property int searchClears: 0\n"
            "    ColumnLayout {\n"
            "        anchors.fill: parent\n"
            "        anchors.margins: Theme.md\n"
            "        spacing: Theme.sm\n"
            "        VButton {\n"
            "            objectName: 'primaryBtn'\n"
            "            text: 'Save'\n"
            "            variant: 'primary'\n"
            "            iconName: 'check'\n"
            "            focusPolicy: Qt.NoFocus\n"
            "            onClicked: win.buttonClicks += 1\n"
            "        }\n"
            "        VButton {\n"
            "            objectName: 'dangerBtn'\n"
            "            text: 'Clear All'\n"
            "            variant: 'danger'\n"
            "            compact: true\n"
            "        }\n"
            "        VButton { text: 'Ghost'; variant: 'ghost' }\n"
            "        VIconButton {\n"
            "            objectName: 'toggleIconBtn'\n"
            "            iconName: 'layers'\n"
            "            checkable: true\n"
            "            focusPolicy: Qt.NoFocus\n"
            "            tooltipText: 'Toggle Layers'\n"
            "            shortcutText: '⌘L'\n"
            "        }\n"
            "        VSegmentedControl {\n"
            "            objectName: 'modeSwitch'\n"
            "            segmentFocusPolicy: Qt.NoFocus\n"
            "            currentIndex: win.mode === 'edit' ? 1 : 0\n"
            "            model: [\n"
            "                { text: 'Show', icon: 'show', value: 'show' },\n"
            "                { text: 'Edit', icon: 'edit', value: 'edit' }\n"
            "            ]\n"
            "            onActivated: idx => {\n"
            "                win.activatedIndex = idx\n"
            "                win.mode = idx === 1 ? 'edit' : 'show'\n"
            "            }\n"
            "        }\n"
            "        VSearchField {\n"
            "            objectName: 'searchField'\n"
            "            Layout.fillWidth: true\n"
            "            placeholderText: 'Filter songs...'\n"
            "            onCleared: win.searchClears += 1\n"
            "        }\n"
            "        VTooltip {\n"
            "            objectName: 'standaloneTip'\n"
            "            text: 'Clear All'\n"
            "            shortcutText: 'Esc'\n"
            "        }\n"
            "    }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/slice4.qml"));
        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY2(rootObj, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(rootObj.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // VButton click + focusPolicy + compact height
        auto *primaryBtn = window->findChild<QQuickItem *>("primaryBtn");
        QVERIFY(primaryBtn);
        QCOMPARE(primaryBtn->property("focusPolicy").toInt(), int(Qt::NoFocus));
        QCOMPARE(primaryBtn->implicitHeight(), 32.0);
        const QPoint btnCenter = primaryBtn->mapToScene(QPointF(primaryBtn->width() / 2, primaryBtn->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, btnCenter);
        QCOMPARE(rootObj->property("buttonClicks").toInt(), 1);

        auto *dangerBtn = window->findChild<QQuickItem *>("dangerBtn");
        QVERIFY(dangerBtn);
        QCOMPARE(dangerBtn->implicitHeight(), 28.0);

        // VIconButton toggle + tooltip
        auto *iconBtn = window->findChild<QQuickItem *>("toggleIconBtn");
        QVERIFY(iconBtn);
        QCOMPARE(iconBtn->property("checked").toBool(), false);
        const QPoint iconCenter = iconBtn->mapToScene(QPointF(iconBtn->width() / 2, iconBtn->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, iconCenter);
        QCOMPARE(iconBtn->property("checked").toBool(), true);
        QCOMPARE(iconBtn->property("isActive").toBool(), true);

        // VSegmentedControl selection + activated signal + declarative binding preservation
        auto *seg = window->findChild<QQuickItem *>("modeSwitch");
        QVERIFY(seg);
        QCOMPARE(seg->property("focusPolicy").toInt(), int(Qt::NoFocus));
        QCOMPARE(seg->property("activeFocusOnTab").toBool(), false);
        QCOMPARE(seg->property("currentIndex").toInt(), 0);
        QCOMPARE(seg->property("currentValue").toString(), QStringLiteral("show"));
        // Click second segment (right half)
        const QPoint segSecond = seg->mapToScene(QPointF(seg->width() * 0.75, seg->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, segSecond);
        QCOMPARE(seg->property("currentIndex").toInt(), 1);
        QCOMPARE(seg->property("currentValue").toString(), QStringLiteral("edit"));
        QCOMPARE(rootObj->property("activatedIndex").toInt(), 1);
        // External model change still updates currentIndex (binding survived the click).
        rootObj->setProperty("mode", QStringLiteral("show"));
        QCOMPARE(seg->property("currentIndex").toInt(), 0);
        QCOMPARE(seg->property("currentValue").toString(), QStringLiteral("show"));

        // VSearchField typing + clear button
        auto *search = window->findChild<QQuickItem *>("searchField");
        QVERIFY(search);
        auto *clearBtn = search->findChild<QQuickItem *>("clearButton");
        QVERIFY(clearBtn);
        QCOMPARE(clearBtn->isVisible(), false);
        search->setProperty("text", QStringLiteral("Amazing"));
        QCOMPARE(clearBtn->isVisible(), true);
        const QPoint clearCenter = clearBtn->mapToScene(QPointF(clearBtn->width() / 2, clearBtn->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clearCenter);
        QCOMPARE(search->property("text").toString(), QString());
        QCOMPARE(clearBtn->isVisible(), false);
        QCOMPARE(rootObj->property("searchClears").toInt(), 1);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));
    }

    void chromeBadgeSplitHandleAndScrollBarLoadCleanly()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import QtQuick.Controls\n"
            "import QtQuick.Layouts\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    id: win\n"
            "    width: 480; height: 320; visible: true\n"
            "    property int actionClicks: 0\n"
            "    ColumnLayout {\n"
            "        anchors.fill: parent\n"
            "        spacing: 0\n"
            "        VSectionHeader {\n"
            "            objectName: 'sectionHeader'\n"
            "            Layout.fillWidth: true\n"
            "            title: 'Songs'\n"
            "            iconName: 'music'\n"
            "            VBadge {\n"
            "                objectName: 'liveBadge'\n"
            "                text: 'LIVE'\n"
            "                tone: 'live'\n"
            "                showDot: true\n"
            "            }\n"
            "            VBadge {\n"
            "                objectName: 'groupBadge'\n"
            "                text: 'Chorus'\n"
            "                tone: 'custom'\n"
            "                customColor: Theme.groupChorus\n"
            "            }\n"
            "            VIconButton {\n"
            "                objectName: 'headerAddBtn'\n"
            "                iconName: 'plus'\n"
            "                onClicked: win.actionClicks += 1\n"
            "            }\n"
            "        }\n"
            "        SplitView {\n"
            "            Layout.fillWidth: true\n"
            "            Layout.fillHeight: true\n"
            "            orientation: Qt.Horizontal\n"
            "            handle: VSplitHandle { objectName: 'splitHandle' }\n"
            "            ListView {\n"
            "                SplitView.preferredWidth: 200\n"
            "                SplitView.minimumWidth: 100\n"
            "                model: 30\n"
            "                delegate: Item { width: 180; height: 28 }\n"
            "                ScrollBar.vertical: VScrollBar { objectName: 'vScrollBar' }\n"
            "            }\n"
            "            Item {\n"
            "                SplitView.fillWidth: true\n"
            "                VSplitHandle {\n"
            "                    objectName: 'standaloneVHandle'\n"
            "                    width: 120\n"
            "                    splitOrientation: Qt.Vertical\n"
            "                }\n"
            "                VSplitHandle {\n"
            "                    objectName: 'standaloneHHandle'\n"
            "                    height: 120\n"
            "                    splitOrientation: Qt.Horizontal\n"
            "                }\n"
            "            }\n"
            "        }\n"
            "    }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/slice5.qml"));
        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY2(rootObj, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(rootObj.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *header = window->findChild<QQuickItem *>("sectionHeader");
        QVERIFY(header);
        QCOMPARE(header->implicitHeight(), 34.0);

        auto *liveBadge = window->findChild<QQuickItem *>("liveBadge");
        QVERIFY(liveBadge);
        QCOMPARE(liveBadge->property("tone").toString(), QStringLiteral("live"));
        QCOMPARE(liveBadge->property("showDot").toBool(), true);

        auto *groupBadge = window->findChild<QQuickItem *>("groupBadge");
        QVERIFY(groupBadge);
        QCOMPARE(groupBadge->property("customColor").value<QColor>(), QColor("#E05263"));

        auto *headerAdd = window->findChild<QQuickItem *>("headerAddBtn");
        QVERIFY(headerAdd);
        const QPoint addCenter = headerAdd->mapToScene(QPointF(headerAdd->width() / 2, headerAdd->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, addCenter);
        QCOMPARE(rootObj->property("actionClicks").toInt(), 1);

        auto *vScrollBar = window->findChild<QQuickItem *>("vScrollBar");
        QVERIFY(vScrollBar);
        auto *standaloneVHandle = window->findChild<QQuickItem *>("standaloneVHandle");
        QVERIFY(standaloneVHandle);
        QCOMPARE(standaloneVHandle->implicitHeight(), 6.0);
        QCOMPARE(standaloneVHandle->property("isHorizontalDivider").toBool(), true);
        auto *standaloneHHandle = window->findChild<QQuickItem *>("standaloneHHandle");
        QVERIFY(standaloneHHandle);
        QCOMPARE(standaloneHHandle->implicitWidth(), 6.0);
        QCOMPARE(standaloneHHandle->property("isHorizontalDivider").toBool(), false);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));
    }

    void inspectorRowStepperAndColorSwatchBehaveCleanly()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import QtQuick.Layouts\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    id: win\n"
            "    width: 480; height: 320; visible: true\n"
            "    property int resetCount: 0\n"
            "    property real stepperVal: 10\n"
            "    property real editedValue: -1\n"
            "    property int swatchClicks: 0\n"
            "    ColumnLayout {\n"
            "        anchors.fill: parent\n"
            "        anchors.margins: Theme.md\n"
            "        spacing: Theme.sm\n"
            "        VInspectorRow {\n"
            "            objectName: 'colorRow'\n"
            "            Layout.fillWidth: true\n"
            "            label: 'Color'\n"
            "            overridden: true\n"
            "            mixed: true\n"
            "            resetObjectName: 'reset_color'\n"
            "            onResetRequested: win.resetCount += 1\n"
            "            VColorSwatch {\n"
            "                objectName: 'colorSwatch'\n"
            "                color: Theme.accent\n"
            "                onClicked: win.swatchClicks += 1\n"
            "            }\n"
            "        }\n"
            "        VInspectorRow {\n"
            "            objectName: 'sizeRow'\n"
            "            Layout.fillWidth: true\n"
            "            label: 'Font Size'\n"
            "            overridden: false\n"
            "            resetObjectName: 'reset_fontSize'\n"
            "            VStepper {\n"
            "                objectName: 'sizeStepper'\n"
            "                value: win.stepperVal\n"
            "                from: 8\n"
            "                to: 12\n"
            "                stepSize: 2\n"
            "                suffix: 'px'\n"
            "                onValueEdited: v => { win.editedValue = v; win.stepperVal = v }\n"
            "            }\n"
            "        }\n"
            "    }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/slice6.qml"));
        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY2(rootObj, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(rootObj.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // VInspectorRow: overridden shows reset button with custom objectName; non-overridden hides it
        auto *resetColor = window->findChild<QQuickItem *>("reset_color");
        QVERIFY(resetColor);
        QCOMPARE(resetColor->isVisible(), true);
        const QPoint resetCenter = resetColor->mapToScene(QPointF(resetColor->width() / 2, resetColor->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, resetCenter);
        QCOMPARE(rootObj->property("resetCount").toInt(), 1);

        auto *resetSize = window->findChild<QQuickItem *>("reset_fontSize");
        QVERIFY(resetSize);
        QCOMPARE(resetSize->isVisible(), false);

        // VColorSwatch click
        auto *swatch = window->findChild<QQuickItem *>("colorSwatch");
        QVERIFY(swatch);
        QCOMPARE(swatch->property("color").value<QColor>(), QColor("#4C8BF5"));
        const QPoint swatchCenter = swatch->mapToScene(QPointF(swatch->width() / 2, swatch->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, swatchCenter);
        QCOMPARE(rootObj->property("swatchClicks").toInt(), 1);

        // VStepper stepping and clamping
        auto *stepper = window->findChild<QQuickItem *>("sizeStepper");
        QVERIFY(stepper);
        auto *incBtn = stepper->findChild<QQuickItem *>("incrementButton");
        auto *decBtn = stepper->findChild<QQuickItem *>("decrementButton");
        QVERIFY(incBtn && decBtn);

        const QPoint incCenter = incBtn->mapToScene(QPointF(incBtn->width() / 2, incBtn->height() / 2)).toPoint();
        const QPoint decCenter = decBtn->mapToScene(QPointF(decBtn->width() / 2, decBtn->height() / 2)).toPoint();

        // 10 -> 12 (hits upper bound)
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, incCenter);
        QCOMPARE(stepper->property("value").toReal(), 12.0);
        QCOMPARE(rootObj->property("editedValue").toReal(), 12.0);
        QCOMPARE(incBtn->isEnabled(), false);

        // Extra click while disabled stays clamped at 12
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, incCenter);
        QCOMPARE(stepper->property("value").toReal(), 12.0);

        // 12 -> 10 -> 8 (hits lower bound)
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, decCenter);
        QCOMPARE(stepper->property("value").toReal(), 10.0);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, decCenter);
        QCOMPARE(stepper->property("value").toReal(), 8.0);
        QCOMPARE(rootObj->property("editedValue").toReal(), 8.0);
        QCOMPARE(decBtn->isEnabled(), false);

        // Editable input: typing a valid value commits + clamps, invalid input reverts,
        // and subsequent button stepping still updates the displayed text.
        auto *valueInput = stepper->findChild<QQuickItem *>("valueInput");
        QVERIFY(valueInput);
        QCOMPARE(valueInput->property("text").toString(), QStringLiteral("8px"));
        QMetaObject::invokeMethod(stepper, "commitText", Q_ARG(QString, QStringLiteral("99")));
        QCOMPARE(stepper->property("value").toReal(), 12.0);
        QCOMPARE(valueInput->property("text").toString(), QStringLiteral("12px"));
        QMetaObject::invokeMethod(stepper, "commitText", Q_ARG(QString, QStringLiteral("not-a-number")));
        QCOMPARE(stepper->property("value").toReal(), 12.0);
        QCOMPARE(valueInput->property("text").toString(), QStringLiteral("12px"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, decCenter);
        QCOMPARE(stepper->property("value").toReal(), 10.0);
        QCOMPARE(valueInput->property("text").toString(), QStringLiteral("10px"));

        // External model update still drives bound VStepper.value after user edits.
        rootObj->setProperty("stepperVal", 8.0);
        QCOMPARE(stepper->property("value").toReal(), 8.0);
        QCOMPARE(valueInput->property("text").toString(), QStringLiteral("8px"));

        // Manual text entry followed directly by +/- stepping clears stale typed text.
        valueInput->setProperty("text", QStringLiteral("999stale"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, incCenter);
        QCOMPARE(stepper->property("value").toReal(), 10.0);
        QCOMPARE(valueInput->property("text").toString(), QStringLiteral("10px"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));
    }

    void reviewRegressionsForFocusBindingsScrollBarAndButton()
    {
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &w) { warnings += w; });

        QQmlComponent component(&engine);
        component.setData(
            "import QtQuick\n"
            "import QtQuick.Controls\n"
            "import QtQuick.Layouts\n"
            "import Visualis.Ui\n"
            "Window {\n"
            "    id: win\n"
            "    width: 480; height: 360; visible: true\n"
            "    property int externalIndex: 0\n"
            "    property real externalValue: 50\n"
            "    ColumnLayout {\n"
            "        anchors.fill: parent\n"
            "        anchors.margins: Theme.md\n"
            "        spacing: Theme.sm\n"
            "        VStepper {\n"
            "            objectName: 'readOnlyStepper'\n"
            "            editable: false\n"
            "            value: win.externalValue\n"
            "            from: 0; to: 100; stepSize: 10\n"
            "        }\n"
            "        VSegmentedControl {\n"
            "            objectName: 'readOnlySeg'\n"
            "            currentIndex: win.externalIndex\n"
            "            model: ['Show', 'Edit']\n"
            "        }\n"
            "        VButton {\n"
            "            objectName: 'narrowPrimary'\n"
            "            Layout.preferredWidth: 72\n"
            "            variant: 'primary'\n"
            "            iconName: 'check'\n"
            "            text: 'Very Long Primary Button Label'\n"
            "        }\n"
            "        ListView {\n"
            "            Layout.fillWidth: true\n"
            "            Layout.preferredHeight: 120\n"
            "            clip: true\n"
            "            model: 40\n"
            "            delegate: Item { width: 200; height: 24 }\n"
            "            ScrollBar.vertical: VScrollBar {\n"
            "                objectName: 'alwaysOnBar'\n"
            "                policy: ScrollBar.AlwaysOn\n"
            "            }\n"
            "        }\n"
            "    }\n"
            "}\n",
            QUrl("qrc:/tst_uicomponents/regressions.qml"));
        std::unique_ptr<QObject> rootObj(component.create());
        QVERIFY2(rootObj, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(rootObj.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // 1. Read-only VStepper must never focus valueInput on click.
        auto *roStepper = window->findChild<QQuickItem *>("readOnlyStepper");
        QVERIFY(roStepper);
        auto *roInput = roStepper->findChild<QQuickItem *>("valueInput");
        QVERIFY(roInput);
        QCOMPARE(roInput->property("activeFocusOnPress").toBool(), false);
        QCOMPARE(roInput->property("activeFocusOnTab").toBool(), false);
        const QPoint inputCenter = roInput->mapToScene(QPointF(roInput->width() / 2, roInput->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, inputCenter);
        QCOMPARE(roInput->hasActiveFocus(), false);
        QVERIFY(window->activeFocusItem() != roInput);

        // 2. Clicking VStepper / VSegmentedControl when caller doesn't update model preserves binding.
        auto *roInc = roStepper->findChild<QQuickItem *>("incrementButton");
        QVERIFY(roInc);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          roInc->mapToScene(QPointF(roInc->width() / 2, roInc->height() / 2)).toPoint());
        QCOMPARE(roStepper->property("value").toReal(), 50.0);
        rootObj->setProperty("externalValue", 70.0);
        QCOMPARE(roStepper->property("value").toReal(), 70.0);

        auto *roSeg = window->findChild<QQuickItem *>("readOnlySeg");
        QVERIFY(roSeg);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          roSeg->mapToScene(QPointF(roSeg->width() * 0.75, roSeg->height() / 2)).toPoint());
        QCOMPARE(roSeg->property("currentIndex").toInt(), 0);
        rootObj->setProperty("externalIndex", 1);
        QCOMPARE(roSeg->property("currentIndex").toInt(), 1);

        // 3. VButton elides long label inside constrained width and primary has distinct focus ring.
        auto *narrowBtn = window->findChild<QQuickItem *>("narrowPrimary");
        QVERIFY(narrowBtn);
        auto *btnLabel = narrowBtn->findChild<QQuickItem *>("buttonLabel");
        QVERIFY(btnLabel);
        QCOMPARE(btnLabel->property("truncated").toBool(), true);
        narrowBtn->forceActiveFocus(Qt::TabFocusReason);
        QCOMPARE(narrowBtn->property("visualFocus").toBool(), true);
        const QColor fillColor = narrowBtn->property("fillColor").value<QColor>();
        const QColor strokeColor = narrowBtn->property("strokeColor").value<QColor>();
        QVERIFY2(strokeColor != fillColor && strokeColor.alpha() > 0,
                 qPrintable(QString("Expected distinct primary focus border, got fill=%1 stroke=%2")
                                .arg(fillColor.name(QColor::HexArgb), strokeColor.name(QColor::HexArgb))));

        // 4. VScrollBar inner thumb stays visible under AlwaysOn and expands on hover (4px -> 6px).
        auto *bar = window->findChild<QQuickItem *>("alwaysOnBar");
        QVERIFY(bar);
        auto *thumb = bar->findChild<QQuickItem *>("scrollThumb");
        QVERIFY(thumb);
        QTRY_COMPARE(thumb->opacity(), 1.0);
        QCOMPARE(thumb->width(), 4.0);
        const QPoint barCenter = bar->mapToScene(QPointF(bar->width() / 2, bar->height() / 2)).toPoint();
        QTest::mouseMove(window, barCenter);
        QTRY_COMPARE(bar->property("hovered").toBool(), true);
        QTRY_COMPARE(thumb->width(), 6.0);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).toString()));
    }
};

QTEST_MAIN(UiComponentsTest)
#include "tst_uicomponents.moc"
