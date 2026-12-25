#include "live/prop.h"
#include "live/propstate.h"

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTest>

using namespace visualis;

namespace {

Prop words(const QString &name, const QString &text)
{
    return {.id = QUuid::createUuid(), .name = name, .kind = PropKind::Text, .text = text, .size = 0.06};
}

Prop picture(const QString &name)
{
    return {.id = QUuid::createUuid(), .name = name, .kind = PropKind::Picture, .media = QUuid::createUuid(), .size = 0.2};
}

SavedList<Prop> readBack(const PropList &list)
{
    return savedListFromJson(savedProps(), savedListToJson(savedProps(), list));
}

// The list with one entry, stored as `fields` plus an id and a name.
SavedList<Prop> readEntry(QJsonObject fields)
{
    fields["id"] = "5b0b1c9e-6f0e-4a57-9d3f-0d5d0f0c1a11";
    if (!fields.contains("name"))
        fields["name"] = "Giving";
    return savedListFromJson(savedProps(), QString::fromUtf8(QJsonDocument(QJsonArray{fields}).toJson()));
}

bool closeTo(const QRectF &a, const QRectF &b)
{
    return qAbs(a.x() - b.x()) < 1e-4 && qAbs(a.y() - b.y()) < 1e-4 && qAbs(a.width() - b.width()) < 1e-4
           && qAbs(a.height() - b.height()) < 1e-4;
}

QStringList upNames(const PropState &props)
{
    QStringList names;
    for (const LiveProp &up : props.live())
        names << up.prop.name;
    return names;
}

} // namespace

// Tests for props (#376). They cover the saved list, where a prop goes on the output, and which are up.
class PropTest : public QObject
{
    Q_OBJECT

private slots:
    void theListReadsBackAsSaved()
    {
        Prop giving = words("Giving", "Text GIVE\nto 12345");
        giving.color = "#FFCC00";
        giving.bold = true;
        giving.fill = true;
        giving.place = PropPlace::TopLeft;
        Prop logo = picture("Logo");
        logo.place = PropPlace::BottomRight;
        const SavedList<Prop> read = readBack({giving, logo});
        QCOMPARE(read.items, (PropList{giving, logo}));
        QVERIFY(read.warnings.isEmpty());
        QVERIFY(read.error.isEmpty());
    }

    void aDamagedPropIsSkippedAndKept_data()
    {
        QTest::addColumn<QJsonObject>("fields");
        QTest::newRow("no text") << QJsonObject{{"kind", "text"}, {"text", "  "}};
        QTest::newRow("no picture") << QJsonObject{{"kind", "picture"}, {"media", "x"}};
        QTest::newRow("no name") << QJsonObject{{"kind", "text"}, {"text", "Hello"}, {"name", " "}};
        QTest::newRow("a kind from a newer version") << QJsonObject{{"kind", "video"}, {"media", "x"}};
        QTest::newRow("too much text") << QJsonObject{{"kind", "text"}, {"text", QString(kMaxPropTextLength + 1, 'x')}};
    }
    void aDamagedPropIsSkippedAndKept()
    {
        QFETCH(QJsonObject, fields);
        const SavedList<Prop> read = readEntry(fields);
        QVERIFY(read.items.isEmpty());
        QCOMPARE(read.warnings.size(), 1);
        QCOMPARE(read.skipped.size(), 1);   // the next save writes it back
    }

    void whatThisVersionCantUseIsKeptUntilItsChanged()
    {
        const SavedList<Prop> read = readEntry({{"kind", "text"}, {"text", "Hello"}, {"place", "ticker"}, {"size", 7},
                                                {"color", "red"}, {"glow", true}});
        QCOMPARE(read.items.size(), 1);
        QVERIFY(!read.warnings.isEmpty());
        const Prop was = read.items.first();
        QCOMPARE(was.place, PropPlace::BottomRight);
        QCOMPARE(was.size, kDefaultPropTextSize);
        QCOMPARE(was.color, "#FFFFFF");

        QJsonObject stored = savedProps().toJson(was);
        QCOMPARE(stored["place"].toString(), "ticker");
        QCOMPARE(stored["size"].toInt(), 7);
        QCOMPARE(stored["color"].toString(), "red");
        QCOMPARE(stored["glow"].toBool(), true);

        Prop edited = was;
        edited.place = PropPlace::Top;
        edited.name = "Welcome";
        Prop now = was;
        now.edit(edited);
        stored = savedProps().toJson(now);
        QCOMPARE(stored["name"].toString(), "Welcome");
        QCOMPARE(stored["place"].toString(), "top");
        QCOMPARE(stored["size"].toInt(), 7);
        QCOMPARE(stored["glow"].toBool(), true);
    }

    void aBoxGoesToEachPlaceInsideTheMargin_data()
    {
        QTest::addColumn<int>("place");
        QTest::addColumn<double>("aspect");
        QTest::addColumn<QPointF>("at");
        // A box of 0.2 by 0.1. The margin is 3 % of the shorter side: on 16:9, 0.03 of the height and
        // 0.016875 of the width.
        const double wide = 16.0 / 9, old = 4.0 / 3, tall = 9.0 / 16;
        QTest::newRow("16:9 top left") << int(PropPlace::TopLeft) << wide << QPointF(0.016875, 0.03);
        QTest::newRow("16:9 top") << int(PropPlace::Top) << wide << QPointF(0.4, 0.03);
        QTest::newRow("16:9 top right") << int(PropPlace::TopRight) << wide << QPointF(0.783125, 0.03);
        QTest::newRow("16:9 left") << int(PropPlace::Left) << wide << QPointF(0.016875, 0.45);
        QTest::newRow("16:9 center") << int(PropPlace::Center) << wide << QPointF(0.4, 0.45);
        QTest::newRow("16:9 right") << int(PropPlace::Right) << wide << QPointF(0.783125, 0.45);
        QTest::newRow("16:9 bottom left") << int(PropPlace::BottomLeft) << wide << QPointF(0.016875, 0.87);
        QTest::newRow("16:9 bottom") << int(PropPlace::Bottom) << wide << QPointF(0.4, 0.87);
        QTest::newRow("16:9 bottom right") << int(PropPlace::BottomRight) << wide << QPointF(0.783125, 0.87);
        QTest::newRow("4:3 top left") << int(PropPlace::TopLeft) << old << QPointF(0.0225, 0.03);
        QTest::newRow("4:3 bottom right") << int(PropPlace::BottomRight) << old << QPointF(0.7775, 0.87);
        QTest::newRow("9:16 top left") << int(PropPlace::TopLeft) << tall << QPointF(0.03, 0.016875);
        QTest::newRow("9:16 bottom right") << int(PropPlace::BottomRight) << tall << QPointF(0.77, 0.883125);
    }
    void aBoxGoesToEachPlaceInsideTheMargin()
    {
        QFETCH(int, place);
        QFETCH(double, aspect);
        QFETCH(QPointF, at);
        const QRectF frame = propFrame(PropPlace(place), {0.2, 0.1}, aspect);
        QVERIFY2(closeTo(frame, QRectF(at, QSizeF(0.2, 0.1))), qPrintable(QDebug::toString(frame)));
    }

    void aBoxLargerThanTheOutputStaysInsideTheMargin()
    {
        QVERIFY(closeTo(propFrame(PropPlace::Center, {2, 0.1}, 1), {0.03, 0.45, 0.94, 0.1}));
        QVERIFY(closeTo(propFrame(PropPlace::Top, {0.1, 3}, 1), {0.45, 0.03, 0.1, 0.94}));
    }

    void aPictureKeepsItsShape()
    {
        // Size is a share of the width. On 16:9, a square picture 0.18 wide is 0.32 high.
        QVERIFY(closeTo(propPictureFrame(PropPlace::TopLeft, 0.18, 1, 16.0 / 9), {0.016875, 0.03, 0.18, 0.32}));
        // A tall one is as large as the space allows, not cut.
        QVERIFY(closeTo(propPictureFrame(PropPlace::Center, 0.9, 0.5, 1), {0.265, 0.03, 0.47, 0.94}));
        QVERIFY(propPictureFrame(PropPlace::Center, 0.9, 0, 1).isEmpty());   // a picture not loaded yet
    }

    void aPropGoesUpAndComesOff()
    {
        const Prop a = words("A", "a"), b = words("B", "b"), c = words("C", "c");
        PropState props;
        const QAbstractItemModelTester tester(&props);
        props.setSaved({a, b, c});
        QSignalSpy changed(&props, &PropState::changed);

        QVERIFY(props.toggle(c.id));
        QVERIFY(props.toggle(a.id));
        QVERIFY(props.toggle(b.id));
        QCOMPARE(upNames(props), (QStringList{"A", "B", "C"}));   // the list's order, not the order they went up
        QCOMPARE(changed.size(), 3);
        QVERIFY(props.toggle(b.id));
        QCOMPARE(upNames(props), (QStringList{"A", "C"}));
        QVERIFY(!props.toggle(QUuid::createUuid()));
        QCOMPARE(changed.size(), 4);

        props.clear();
        QVERIFY(props.live().isEmpty());
        QCOMPARE(changed.size(), 5);
        props.clear();
        QCOMPARE(changed.size(), 5);
    }

    void theListsOrderReachesTheScreen()
    {
        const Prop a = words("A", "a"), b = words("B", "b"), c = words("C", "c");
        PropState props;
        const QAbstractItemModelTester tester(&props);
        props.setSaved({a, b, c});
        for (const Prop &p : {a, b, c})
            props.toggle(p.id);
        QSignalSpy reset(&props, &PropState::modelReset);
        QSignalSpy changed(&props, &PropState::changed);
        props.setSaved({c, a, b});
        QCOMPARE(upNames(props), (QStringList{"C", "A", "B"}));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(reset.size(), 0);   // a reset would make the outputs load their pictures again
        props.setSaved({c, a, b});
        QCOMPARE(changed.size(), 1);
    }

    void anEditReachesThePropThatIsUp()
    {
        const Prop a = words("A", "a"), b = words("B", "b");
        PropState props;
        props.setSaved({a, b});
        props.toggle(a.id);
        QSignalSpy changed(&props, &PropState::changed);
        Prop edited = a;
        edited.text = "new words";
        props.applyEdit(edited);
        QCOMPARE(props.live().first().prop.text, "new words");
        QCOMPARE(changed.size(), 1);
        props.applyEdit(edited);
        Prop other = b;
        other.text = "not up";
        props.applyEdit(other);
        QCOMPARE(changed.size(), 1);
    }

    void aDeletedPropComesOffButAnotherLibrarysListTakesNothingOff()
    {
        const Prop a = words("A", "a"), b = words("B", "b");
        PropState props;
        props.setSaved({a, b});
        props.toggle(a.id);
        props.toggle(b.id);
        props.setSaved({words("Other", "library")});
        QCOMPARE(upNames(props), (QStringList{"A", "B"}));
        QVERIFY(props.toggle(a.id));   // still comes off, though the list doesn't have it
        QCOMPARE(upNames(props), (QStringList{"B"}));
        props.takeOff(b.id);
        QVERIFY(props.live().isEmpty());
    }

    void aPictureIsFoundWhenThePropGoesUp()
    {
        const Prop logo = picture("Logo");
        PropState props;
        props.setSaved({logo});
        bool there = false;
        props.setMediaCheck([&](const QUuid &id) {
            return id == logo.media && there ? MediaCheck{.status = MediaStatus::Ok, .path = "/media/logo.png"} : MediaCheck{};
        });
        props.toggle(logo.id);
        QCOMPARE(props.live().first().picture, QString());
        QVERIFY(!props.drawsSomething());   // up, but the audience sees nothing of it

        QSignalSpy changed(&props, &PropState::changed);
        there = true;
        props.recheckPictures();
        QCOMPARE(props.live().first().picture, "/media/logo.png");
        QVERIFY(props.drawsSomething());
        QCOMPARE(changed.size(), 1);

        there = false;   // another library opens, which doesn't have the picture
        props.recheckPictures();
        QCOMPARE(props.live().first().picture, "/media/logo.png");
        QCOMPARE(changed.size(), 1);
    }

    void aVideoIsntAPropsPicture()
    {
        const Prop clip = picture("Clip");
        PropState props;
        props.setSaved({clip});
        props.setMediaCheck([](const QUuid &) {
            return MediaCheck{.status = MediaStatus::Ok, .path = "/media/clip.mov", .kind = MediaAsset::Kind::Video};
        });
        props.toggle(clip.id);
        QVERIFY(!props.drawsSomething());
    }

    void aPictureThatsUpIsInUse()
    {
        const Prop logo = picture("Logo");
        PropState props;
        props.setSaved({logo});
        QVERIFY(whyPropsUse(props, logo.media).isEmpty());
        props.toggle(logo.id);
        QVERIFY(whyPropsUse(props, logo.media).contains("Logo"));
        QVERIFY(whyPropsUse(props, QUuid::createUuid()).isEmpty());
    }

    void whatWasUpComesBack()
    {
        const Prop a = words("A", "a"), logo = picture("Logo");
        PropState props;
        props.setMediaCheck([](const QUuid &) { return MediaCheck{.status = MediaStatus::Ok, .path = "/media/logo.png"}; });
        QVERIFY(!props.restore({}));
        QVERIFY(props.restore({a, logo}));
        QCOMPARE(upNames(props), (QStringList{"A", "Logo"}));
        QCOMPARE(props.live().last().picture, "/media/logo.png");
    }
};

QTEST_GUILESS_MAIN(PropTest)
#include "tst_prop.moc"
