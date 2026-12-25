#include "output/propbox.h"

#include <QTest>

using namespace visualis;

namespace {

bool closeTo(const QRectF &a, const QRectF &b)
{
    return qAbs(a.x() - b.x()) < 1e-4 && qAbs(a.y() - b.y()) < 1e-4 && qAbs(a.width() - b.width()) < 1e-4
           && qAbs(a.height() - b.height()) < 1e-4;
}

} // namespace

// Tests where a prop (#376) goes on an output, and how a text prop's box fits its words.
class PropBoxTest : public QObject
{
    Q_OBJECT

private slots:
    void aBoxGoesToEachPlaceInsideTheMargin_data()
    {
        QTest::addColumn<int>("place");
        QTest::addColumn<double>("aspect");
        QTest::addColumn<QPointF>("at");
        // A box of 0.2 by 0.1. The margin is 3 % of the shorter side. On 16:9, that is 0.03 of the height and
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
        // A tall picture is as large as the space allows, and isn't cut.
        QVERIFY(closeTo(propPictureFrame(PropPlace::Center, 0.9, 0.5, 1), {0.265, 0.03, 0.47, 0.94}));
        QVERIFY(propPictureFrame(PropPlace::Center, 0.9, 0, 1).isEmpty());   // a picture not loaded yet
    }

    void theBoxFitsTheWords()
    {
        const auto frame = [](const QString &text, PropPlace place, double aspect, double size = 0.05) {
            const Prop prop{.text = text, .fill = true, .place = place, .size = size};
            return PropBox::words({prop, {}}, aspect).regions.value("main").style.frame;
        };
        const double wide = 16.0 / 9;
        const QRectF one = frame("Text GIVE", PropPlace::BottomRight, wide);
        const QRectF two = frame("Text GIVE\nto 12345 now", PropPlace::BottomRight, wide);
        QVERIFY(one.width() > 0.05 && one.width() < 0.25);
        QVERIFY(two.width() > one.width());
        QVERIFY(two.height() > one.height() * 1.5);
        for (const QRectF &f : {one, two})
            QVERIFY2(qAbs(f.right() - 0.983125) < 1e-6 && qAbs(f.bottom() - 0.97) < 1e-6, qPrintable(QDebug::toString(f)));
        // Words too long for one line wrap. Too many words get the whole output less the margin.
        const QRectF wrapped = frame(QString("word ").repeated(30).trimmed(), PropPlace::Top, 9.0 / 16);
        QVERIFY(wrapped.width() <= 0.94 && wrapped.height() > one.height() * 1.5);
        const QRectF full = frame(QString("word ").repeated(90).trimmed(), PropPlace::Center, wide, 0.3);
        QVERIFY(qAbs(full.height() - 0.94) < 1e-6);
        QVERIFY(PropBox::words({{.text = "x"}, {}}, 0).regions.isEmpty());   // a view with no size yet
    }
};

QTEST_MAIN(PropBoxTest)
#include "tst_propbox.moc"
