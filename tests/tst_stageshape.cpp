#include "template/template.h"
#include "template/templatejson.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace visualis;

namespace {

QJsonObject object(const QByteArray &json) { return QJsonDocument::fromJson(json).object(); }

// A template file of `kind` with only the required keys and, unless it's undefined, the given "aspect".
QByteArray templateFile(const QString &kind, const QJsonValue &aspect = QJsonValue::Undefined)
{
    QJsonObject o{{"format", "visualis-template"}, {"version", 1}, {"name", "Band"}, {"kind", kind}};
    if (!aspect.isUndefined())
        o["aspect"] = aspect;
    return QJsonDocument(o).toJson();
}

} // namespace

// #437: a stage layout can have its own shape, such as 4:3 for a stage monitor.
class StageShapeTest : public QObject
{
    Q_OBJECT

private slots:
    void aShapeRoundTrips_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<double>("aspect");
        QTest::newRow("16:9") << "16:9" << 1.7778;
        QTest::newRow("16:10") << "16:10" << 1.6;
        QTest::newRow("4:3") << "4:3" << 1.3333;
        QTest::newRow("3:2") << "3:2" << 1.5;
        QTest::newRow("5:4") << "5:4" << 1.25;
        QTest::newRow("21:9") << "21:9" << 2.3333;
        QTest::newRow("32:9") << "32:9" << 3.5556;
        QTest::newRow("9:16") << "9:16" << 0.5625;
    }
    void aShapeRoundTrips()
    {
        QFETCH(QString, name);
        QFETCH(double, aspect);
        const TemplateJsonResult r = templateFromJson(templateFile("stage", name));
        QVERIFY2(r.tmpl && r.warnings.isEmpty() && r.kept.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(stageShapeName(r.tmpl->stageShape), name);
        QVERIFY(qAbs(stageShapeAspect(r.tmpl->stageShape) - aspect) < 0.0001);

        Template t;   // written from the value, not from the key it was read with
        t.kind = TemplateKind::Stage;
        t.stageShape = r.tmpl->stageShape;
        QCOMPARE(object(templateToJson(t))["aspect"].toString(), name);
    }

    // A layout with no size fills the screen it's on, as every layout did before sizes, and saves with no key.
    void aLayoutWithNoSizeFillsTheScreen()
    {
        const TemplateJsonResult r = templateFromJson(templateFile("stage"));
        QVERIFY2(r.tmpl && r.warnings.isEmpty() && r.kept.isEmpty(), qPrintable(r.error + r.warnings.join('\n')));
        QCOMPARE(r.tmpl->stageShape, StageShape::Screen);
        QCOMPARE(stageShapeAspect(StageShape::Screen), 0.0);
        QCOMPARE(builtInStageTemplate().stageShape, StageShape::Screen);
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("aspect"));
    }

    // Going back to Stage screen removes the size the file had.
    void goingBackToTheStageScreenRemovesTheKey()
    {
        TemplateJsonResult r = templateFromJson(templateFile("stage", "4:3"));
        QVERIFY(r.tmpl);
        r.tmpl->stageShape = StageShape::Screen;
        QVERIFY(!object(templateToJson(*r.tmpl)).contains("aspect"));
    }

    // A size this version doesn't know is reported and stays in the file, until the user picks another.
    void anUnknownSizeIsReportedAndKept_data()
    {
        QTest::addColumn<QJsonValue>("aspect");
        QTest::newRow("a later version's") << QJsonValue("7:5");
        QTest::newRow("empty") << QJsonValue("");
        QTest::newRow("a number") << QJsonValue(1.5);
        QTest::newRow("an object") << QJsonValue(QJsonObject{{"w", 7}, {"h", 5}});
    }
    void anUnknownSizeIsReportedAndKept()
    {
        QFETCH(QJsonValue, aspect);
        TemplateJsonResult r = templateFromJson(templateFile("stage", aspect));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.kept.size(), 1);
        QVERIFY2(r.kept[0].contains("template.aspect"), qPrintable(r.kept[0]));
        QCOMPARE(r.tmpl->stageShape, StageShape::Screen);
        QCOMPARE(object(templateToJson(*r.tmpl))["aspect"], aspect);
        r.tmpl->stageShape = *stageShapeFromName("4:3");
        QCOMPARE(object(templateToJson(*r.tmpl))["aspect"], QJsonValue("4:3"));
    }

    // Only stage layouts have a size. The key of another kind of template is reported and stays in the file.
    void anotherKindIgnoresTheSize()
    {
        const TemplateJsonResult r = templateFromJson(templateFile("lyrics", "4:3"));
        QVERIFY2(r.tmpl, qPrintable(r.error));
        QCOMPARE(r.tmpl->stageShape, StageShape::Screen);
        QCOMPARE(r.kept.size(), 1);
        QVERIFY2(r.kept[0].contains("template.aspect"), qPrintable(r.kept[0]));
        QCOMPARE(object(templateToJson(*r.tmpl))["aspect"], QJsonValue("4:3"));
    }
};

QTEST_MAIN(StageShapeTest)
#include "tst_stageshape.moc"
