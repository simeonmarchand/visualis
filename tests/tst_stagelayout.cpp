#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "output/stagelayout.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

QStringList regionIds(const StageLayout &layout)
{
    QStringList ids;
    for (const QVariant &r : layout.regions())
        ids << r.toMap().value("id").toString();
    return ids;
}

} // namespace

// The stage template the stage output draws (#140): what's chosen, what's saved, and what's drawn
// when the choice can't be. tst_outputs checks that the stage window draws these regions.
class StageLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_songs = std::make_unique<SongLibrary>();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
        m_templates = std::make_unique<TemplateLibrary>(m_songs.get());
    }

    void cleanup()
    {
        m_templates.reset();
        m_songs.reset();
        QSettings().clear();
    }

    void choosingATemplateSavesItAndALaterLayoutDrawsIt()
    {
        const Template band = saveStageTemplate();
        StageLayout layout(m_templates.get());
        QCOMPARE(layout.name(), QStringLiteral("Default"));
        QCOMPARE(layout.templateId(), QString());

        QSignalSpy changed(&layout, &StageLayout::changed);
        layout.choose(idText(band.id));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(layout.templateId(), idText(band.id));
        QCOMPARE(layout.drawnId(), idText(band.id));
        QCOMPARE(layout.name(), QStringLiteral("Band"));
        QCOMPARE(regionIds(layout), QStringList{"big"});
        QVERIFY(layout.problem().isEmpty());
        QCOMPARE(QSettings().value("outputs/stage-template").toString(), idText(band.id));
        layout.choose(idText(band.id));   // chosen already: nothing to redraw
        QCOMPARE(changed.count(), 1);

        // A new session (a restart) draws the same template.
        StageLayout later(m_templates.get());
        QCOMPARE(later.templateId(), idText(band.id));
        QCOMPARE(later.name(), QStringLiteral("Band"));

        // "" goes back to Default, and nothing is saved.
        layout.choose(QString());
        QCOMPARE(layout.templateId(), QString());
        QCOMPARE(layout.name(), QStringLiteral("Default"));
        QVERIFY(!QSettings().contains("outputs/stage-template"));
    }

    // A saved choice that's gone draws Default, so the stage never blanks, and says why. The choice
    // itself is kept, so the template comes back if the library that has it is opened again.
    void aMissingChoiceDrawsTheDefaultAndSaysWhy()
    {
        const QString gone = idText(QUuid::createUuid());
        QSettings().setValue("outputs/stage-template", gone);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("isn't in the library"));
        StageLayout layout(m_templates.get());
        QCOMPARE(layout.templateId(), gone);
        QCOMPARE(layout.drawnId(), idText(builtInStageTemplateId()));
        QCOMPARE(layout.name(), QStringLiteral("Default"));
        QVERIFY2(layout.problem().contains("isn't in the library"), qPrintable(layout.problem()));
    }

    // #161: an edit to the chosen template in the library redraws the stage, and removing it puts
    // Default back, saying why.
    void followsTheLibrary()
    {
        Template band = saveStageTemplate();
        StageLayout layout(m_templates.get());
        layout.choose(idText(band.id));

        QSignalSpy changed(&layout, &StageLayout::changed);
        band.regions << TextRegion{"notes", "Notes", RegionStyle{}, {}};
        band.regions.last().source = RegionSource::Notes;
        QVERIFY(m_templates->save(band).ok);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(regionIds(layout), (QStringList{"big", "notes"}));

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("isn't in the library"));
        QVERIFY(m_templates->remove(band.id).ok);
        QCOMPARE(layout.drawnId(), idText(builtInStageTemplateId()));
        QCOMPARE(layout.name(), QStringLiteral("Default"));
        QVERIFY(!regionIds(layout).contains("big"));
        QCOMPARE(layout.templateId(), idText(band.id));
        QVERIFY2(layout.problem().contains("isn't in the library"), qPrintable(layout.problem()));
    }

private:
    // A stage template saved to the open library, with one region: the next slide.
    Template saveStageTemplate()
    {
        Template t;
        t.name = "Band";
        t.kind = TemplateKind::Stage;
        TextRegion next{"big", "Next", RegionStyle{}, {}};
        next.source = RegionSource::NextSlide;
        t.regions << next;
        const TemplateStore::Result r = m_templates->save(t);
        if (!r.ok)
            qFatal("%s", qPrintable(r.error));
        return t;
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    std::unique_ptr<SongLibrary> m_songs;
    std::unique_ptr<TemplateLibrary> m_templates;
};

QTEST_MAIN(StageLayoutTest)
#include "tst_stagelayout.moc"
