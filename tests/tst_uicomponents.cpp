#include "song/lyricspaste.h"

#include <QColor>
#include <QEasingCurve>
#include <QFont>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "testkeychain.h"

using visualis::defaultGroupColor;

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

class UiComponentsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }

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

        // Core dark palette (§3.1)
        QCOMPARE(theme->property("bgWindow").value<QColor>(), QColor("#121214"));
        QCOMPARE(theme->property("bgPanel").value<QColor>(), QColor("#1A1A1D"));
        QCOMPARE(theme->property("bgSurface").value<QColor>(), QColor("#232327"));
        QCOMPARE(theme->property("bgSurfaceHover").value<QColor>(), QColor("#2C2C31"));
        QCOMPARE(theme->property("bgSurfacePressed").value<QColor>(), QColor("#35353B"));
        QCOMPARE(theme->property("bgElevated").value<QColor>(), QColor("#2A2A2F"));
        QCOMPARE(theme->property("textPrimary").value<QColor>(), QColor("#F5F5F7"));
        QCOMPARE(theme->property("textSecondary").value<QColor>(), QColor("#98989F"));
        QCOMPARE(theme->property("textTertiary").value<QColor>(), QColor("#63636A"));
        QCOMPARE(theme->property("accent").value<QColor>(), QColor("#0A84FF"));
        QCOMPARE(theme->property("accentHover").value<QColor>(), QColor("#2997FF"));
        QCOMPARE(theme->property("live").value<QColor>(), QColor("#FF453A"));
        QCOMPARE(theme->property("cued").value<QColor>(), QColor("#FF9F0A"));
        QCOMPARE(theme->property("success").value<QColor>(), QColor("#30D158"));

        // Translucent borders and tints use proper alpha (never swapped AARRGGBB)
        const QColor borderSubtle = theme->property("borderSubtle").value<QColor>();
        QVERIFY(borderSubtle.alphaF() > 0.05 && borderSubtle.alphaF() < 0.09);
        const QColor accentMuted = theme->property("accentMuted").value<QColor>();
        QVERIFY(accentMuted.alphaF() > 0.15 && accentMuted.alphaF() < 0.21);
        const QColor liveMuted = theme->property("liveMuted").value<QColor>();
        QVERIFY(liveMuted.alphaF() > 0.15 && liveMuted.alphaF() < 0.21);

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
            "    SlideTile { objectName: 'uncolored'; width: 200; groupLabel: 'Spoken Word' }\n"
            "    SlideTile { objectName: 'intro'; width: 200; groupLabel: 'Intro'; groupColor: '"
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
        QCOMPARE(swatch->property("color").value<QColor>(), QColor("#0A84FF"));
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
