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

// #140: the stage template the stage output draws. This covers which template is chosen, what's
// saved, and what the stage draws when it can't draw the chosen template. tst_outputs checks that
// the stage window draws these regions.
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

        // A new session, such as after a restart, draws the same template.
        StageLayout later(m_templates.get());
        QCOMPARE(later.templateId(), idText(band.id));
        QCOMPARE(later.name(), QStringLiteral("Band"));

        // An empty string goes back to Default, and nothing is saved.
        layout.choose(QString());
        QCOMPARE(layout.templateId(), QString());
        QCOMPARE(layout.name(), QStringLiteral("Default"));
        QVERIFY(!QSettings().contains("outputs/stage-template"));
    }

    // If the saved template is gone, the stage draws Default so it never goes blank, and the app
    // says why. The saved choice is kept, so the template comes back when its library is opened again.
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

    // If the saved choice is another kind of template, the stage also draws Default. Edit Stage… (#559)
    // opens `drawnId`, so it never opens a lyrics template.
    void aChoiceThatIsNotAStageTemplateDrawsTheDefault()
    {
        Template lyrics = builtInLyricsTemplate();
        lyrics.id = QUuid::createUuid();
        lyrics.name = "Ours";
        QVERIFY(m_templates->save(lyrics).ok);
        StageLayout layout(m_templates.get());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("isn't a stage template"));
        layout.choose(idText(lyrics.id));
        QCOMPARE(layout.drawnId(), idText(builtInStageTemplateId()));
        QVERIFY2(layout.problem().contains("isn't a stage template"), qPrintable(layout.problem()));
    }

    // #161: an edit to the chosen template in the library redraws the stage. Removing the template
    // puts Default back, and the app says why. Saving it again draws it again.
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

        // The choice was kept, so the template draws again once it's back in the library.
        QVERIFY(m_templates->save(band).ok);
        QCOMPARE(layout.drawnId(), idText(band.id));
        QVERIFY(layout.problem().isEmpty());
    }

    // The stage draws the chosen template's background and a fixed-text box's text (#395). Default
    // is black.
    void drawsTheBackgroundAndFixedText()
    {
        Template band = saveStageTemplate();
        StageLayout layout(m_templates.get());
        QCOMPARE(layout.backgroundColor(), QStringLiteral("#000000"));

        band.backgroundColor = "#1a2b3c";
        TextRegion label{"label", "Label", RegionStyle{}, {}, RegionSource::FixedText};
        label.text = "NEXT";
        band.regions << label;
        QVERIFY(m_templates->save(band).ok);
        layout.choose(idText(band.id));
        QCOMPARE(layout.backgroundColor(), QStringLiteral("#1a2b3c"));
        QCOMPARE(layout.regions().last().toMap().value("text").toString(), QStringLiteral("NEXT"));
    }

    // A box hidden in the editor (#522) stays in the template, but the stage doesn't draw it.
    void aHiddenBoxIsNotDrawn()
    {
        Template band = saveStageTemplate();
        TextRegion clock{"clock", "Clock", RegionStyle{}, {}, RegionSource::Clock};
        clock.hidden = true;
        band.regions << clock;
        QVERIFY(m_templates->save(band).ok);
        StageLayout layout(m_templates.get());
        layout.choose(idText(band.id));
        QCOMPARE(regionIds(layout), QStringList{"big"});
        QVERIFY(layout.problem().isEmpty());
    }

    // The rail warns when the layout has no box to show a message in (#373).
    void showsMessagesOnlyWithAVisibleMessageBox()
    {
        StageLayout layout(m_templates.get());
        QVERIFY(layout.showsMessages());   // Default has one
        Template band = saveStageTemplate();
        layout.choose(idText(band.id));
        QVERIFY(!layout.showsMessages());
        band.regions << newStageRegion(RegionSource::Message);
        QVERIFY(m_templates->save(band).ok);
        QVERIFY(layout.showsMessages());
        band.regions.last().hidden = true;
        QVERIFY(m_templates->save(band).ok);
        QVERIFY(!layout.showsMessages());
    }

    // The same for the timer (#372), whose box is separate.
    void showsTimersOnlyWithAVisibleTimerBox()
    {
        StageLayout layout(m_templates.get());
        QVERIFY(layout.shows(RegionSource::Timer));   // Default has one
        Template band = saveStageTemplate();
        layout.choose(idText(band.id));
        band.regions << newStageRegion(RegionSource::Message);
        QVERIFY(m_templates->save(band).ok);
        QVERIFY(!layout.shows(RegionSource::Timer));
        band.regions << newStageRegion(RegionSource::Timer);
        QVERIFY(m_templates->save(band).ok);
        QVERIFY(layout.shows(RegionSource::Timer));
        band.regions.last().hidden = true;
        QVERIFY(m_templates->save(band).ok);
        QVERIFY(!layout.shows(RegionSource::Timer));
        QVERIFY(layout.showsMessages());
    }

private:
    // A stage template saved to the open library, with one region for the next slide.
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
