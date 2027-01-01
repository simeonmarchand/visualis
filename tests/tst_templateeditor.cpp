#include "library/cclilicense.h"
#include "library/library.h"
#include "template/templatejson.h"

#include <QElapsedTimer>
#include <QQmlComponent>
#include <QSqlError>
#include <QSqlQuery>
#include <QtQml/qqmlextensionplugin.h>

#include <memory>
#include <thread>

#include "templateharness.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QStringList names(const QVariantList &templates)
{
    QStringList out;
    for (const QVariant &v : templates)
        out << v.toMap().value("name").toString();
    return out;
}

} // namespace

// tst_themeview tests Theme mode's window.
class TemplateEditorTest : public TemplateHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initTemplates());
        QQmlComponent component(m_engine.get());
        component.setData("import Visualis.Ui\nTemplateEditor {}", {});
        m_editor.reset(qobject_cast<TemplateEditor *>(component.create()));
        QVERIFY2(m_editor, qPrintable(component.errorString()));
    }
    void cleanup()
    {
        m_editor.reset();
        m_engine.reset();
    }

    void startsOnTheBuiltInWhichCanOnlyBeDuplicated()
    {
        QCOMPARE(names(m_templates->entries()), QStringList{"Lyrics"});
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
        QVERIFY(m_editor->builtIn());
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));

        m_editor->setStyle(map("{'color': '#ff0000'}"));
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffffff"));
        m_editor->rename("Mine");
        QVERIFY(!m_editor->remove());
        m_editor->flush();
        QCOMPARE(m_templates->templates().size(), builtInTemplates().size());
        QCOMPARE(stored(), builtInLyricsTemplate());
    }

    void newTemplatesStartFromTheBuiltInAndAreListedByName()
    {
        const QString zion = m_editor->create("Zion");
        const QString advent = m_editor->create("advent");
        QCOMPARE(m_editor->templateId(), advent);
        QVERIFY(!m_editor->builtIn());
        QCOMPARE(names(m_templates->entries()),
                 (QStringList{"Lyrics", "advent", "Zion"}));
        Template t = m_templates->templates().value(QUuid::fromString(zion));
        QCOMPARE(t.name, QStringLiteral("Zion"));
        QCOMPARE(t.regions.size(), 1);
        QCOMPARE(t.regions[0].style, builtInLyricsTemplate().regions[0].style);
        QVERIFY(m_editor->create("   ").isEmpty() == false);   // an empty name gets one
        QVERIFY(names(m_templates->entries()).contains("New template"));
    }

    // #362: turning the credit on gives a lyrics template its credit region. The preview fills
    // the region from a sample song's credits and the church's license.
    void turningTheCreditOnAddsItsRegionAndShowsItInThePreview()
    {
        m_editor->create("Credited");
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("none"));
        QVERIFY(!m_editor->preview().regions.contains("credit"));

        m_editor->setCreditSlides("last");
        QVERIFY2(m_editor->error().isEmpty() && m_editor->warnings().isEmpty(), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("last"));
        QVERIFY(m_editor->flush());
        const Template t = stored();
        QCOMPARE(t.creditSlides, CreditSlides::Last);
        QCOMPARE(t.regions.size(), 2);
        QCOMPARE(t.regions[1].id, QStringLiteral("credit"));
        QCOMPARE(t.regions[1].style, creditRegion(builtInLyricsTemplate()).style);
        // The lyrics make room for it, so a long verse doesn't run into the credit.
        const QRectF main = t.region("main")->style.frame;
        QCOMPARE(main.top(), builtInLyricsTemplate().regions[0].style.frame.top());
        QVERIFY(main.bottom() <= t.region("credit")->style.frame.top());
        const QString sample = "Sample — Author Name\n© Year Publisher\nCCLI Song # 1234567";
        QCOMPARE(m_editor->preview().regions.value("credit").text, sample);

        QSignalSpy preview(m_editor.get(), &TemplateEditor::previewChanged);
        QVERIFY(m_songs->ccliLicenseSetting()->setNumber("7654321"));
        QVERIFY(preview.count() >= 1);
        QCOMPARE(m_editor->preview().regions.value("credit").text, sample + " · CCLI License # 7654321");
    }

    // Lyrics already clear of the credit strip stay where the church put them.
    void lyricsClearOfTheCreditStayWhereTheyAre()
    {
        m_editor->create("Credited");
        m_editor->setStyle(map("{'frame': {'x': 0.1, 'y': 0.1, 'w': 0.8, 'h': 0.5}}"));
        m_editor->setCreditSlides("first");
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("main")->style.frame, QRectF(0.1, 0.1, 0.8, 0.5));
    }

    // Turning the credit off keeps the region and its style, which are unchanged when the
    // credit is turned back on.
    void turningTheCreditOffKeepsItsRegion()
    {
        m_editor->create("Credited");
        m_editor->setCreditSlides("first");
        m_editor->selectRegion("credit");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        m_editor->setCreditSlides("none");
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().creditSlides, CreditSlides::None);
        QCOMPARE(stored().region("credit")->style.color, QStringLiteral("#ffcc00"));
        QCOMPARE(m_editor->preview().regions.value("credit").text, QString());

        m_editor->setCreditSlides("first_and_last");
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().regions.size(), 2);
        QCOMPARE(stored().region("credit")->style.color, QStringLiteral("#ffcc00"));
    }

    void theCreditIsRefusedWhereItCantGo()
    {
        m_editor->setCreditSlides("first");   // the built-in
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(builtInLyricsTemplate().creditSlides, CreditSlides::None);
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("none"));

        m_editor->create("Band", "stage");   // the stage draws its own boxes
        QSignalSpy refused(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setCreditSlides("first");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(refused.count(), 1);   // a control showing the refused value goes back
        QVERIFY(!stored().region("credit"));

        m_editor->create("Credited");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setCreditSlides("every");
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("none"));
        QCOMPARE(changed.count(), 1);   // a control showing the refused value goes back
        QVERIFY(m_editor->flush());
        QVERIFY(!stored().region("credit"));
    }

    // #161: a new stage template starts as the built-in Default stage layout.
    void aNewStageTemplateStartsFromTheDefaultStageLayout()
    {
        QCOMPARE(m_editor->kind(), QStringLiteral("lyrics"));
        const QString id = m_editor->create("Band", "stage");
        QVERIFY(!id.isEmpty());
        QCOMPARE(m_editor->templateId(), id);
        QCOMPARE(m_editor->kind(), QStringLiteral("stage"));
        const Template t = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(t.kind, TemplateKind::Stage);
        QCOMPARE(t.name, QStringLiteral("Band"));
        QCOMPARE(t.regions.size(), builtInStageTemplate().regions.size());
        for (const TextRegion &r : builtInStageTemplate().regions) {
            QVERIFY(t.region(r.id));
            QCOMPARE(t.region(r.id)->source, r.source);
            QCOMPARE(t.region(r.id)->style, r.style);
        }
        QVERIFY(names(m_templates->stageEntries()).contains("Band"));
        QVERIFY(!names(m_templates->entries()).contains("Band"));

        QVERIFY(m_editor->create("Odd", "banner").isEmpty());   // unknown kind
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->templateId(), id);
    }

    // #385: lower-third templates have their own list, start from the built-in Lower Third,
    // refuse full-screen backgrounds, and can be copied and deleted.
    void aLowerThirdTemplateIsMadeCopiedAndDeletedInItsOwnList()
    {
        QCOMPARE(names(m_templates->lowerThirdEntries()), QStringList{"Lower Third"});
        QVERIFY(!names(m_templates->entries()).contains("Lower Third"));

        const QString id = m_editor->create("Speaker Name", "lower_third");
        QVERIFY2(!id.isEmpty(), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->templateId(), id);
        QCOMPARE(m_editor->kind(), QStringLiteral("lower_third"));
        const Template t = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(t.kind, TemplateKind::LowerThird);
        QCOMPARE(t.regions.size(), 1);
        QCOMPARE(t.regions[0].style, builtInLowerThirdTemplate().regions[0].style);
        m_editor->setBackgroundId("#336699");
        QVERIFY(m_editor->backgroundId().isEmpty());
        QVERIFY(!m_editor->preview().regions.isEmpty());

        // #387: routing can be edited with undo/redo, persists on flush, and refuses invalid or non-lower-third calls.
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("both"));
        m_editor->setLowerThirdRoute("livestream");
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("livestream"));
        QVERIFY(m_editor->flush());
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).lowerThirdRoute, LowerThirdRoute::Livestream);
        m_editor->undo();
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("both"));
        m_editor->redo();
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("livestream"));
        m_editor->setLowerThirdRoute("stage");
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("livestream"));
        QVERIFY(!m_editor->warnings().isEmpty());

        const QString copy = m_editor->duplicate();
        QCOMPARE(m_editor->kind(), QStringLiteral("lower_third"));
        QCOMPARE(m_editor->name(), QStringLiteral("Speaker Name copy"));
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("livestream"));
        QVERIFY(names(m_templates->lowerThirdEntries()).contains("Speaker Name copy"));
        QVERIFY(!names(m_templates->entries()).contains("Speaker Name copy"));

        QVERIFY(m_editor->remove());
        QVERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QCOMPARE(m_editor->kind(), QStringLiteral("lower_third"));

        // Non-lower-third templates refuse setLowerThirdRoute.
        const QString lyricsId = m_editor->create("Song Look", "lyrics");
        QVERIFY(!lyricsId.isEmpty());
        m_editor->setLowerThirdRoute("main");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->lowerThirdRoute(), QStringLiteral("both"));
    }

    // #363: title templates have their own list, where the operator creates, duplicates and deletes
    // them as with lyrics templates. Items that used a deleted one switch to the built-in Title.
    void aTitleTemplateIsMadeCopiedAndDeletedInItsOwnList()
    {
        QCOMPARE(names(m_templates->titleEntries()), QStringList{"Title"});
        QVERIFY(!names(m_templates->entries()).contains("Title"));

        const QString id = m_editor->create("Announcements", "title");
        QVERIFY2(!id.isEmpty(), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->templateId(), id);
        QCOMPARE(m_editor->kind(), QStringLiteral("title"));
        const Template t = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(t.kind, TemplateKind::Title);
        QCOMPARE(t.regions.size(), 1);
        QCOMPARE(t.regions[0].style, builtInTitleTemplate().regions[0].style);
        m_editor->setStyle(map("{'fontFamily': 'Georgia'}"));
        QVERIFY(m_editor->flush());

        const QString copy = m_editor->duplicate();
        QCOMPARE(m_editor->kind(), QStringLiteral("title"));
        QCOMPARE(m_editor->style().value("fontFamily").toString(), QStringLiteral("Georgia"));
        QCOMPARE(names(m_templates->titleEntries()), (QStringList{"Title", "Announcements", "Announcements copy"}));
        QVERIFY(!names(m_templates->entries()).contains("Announcements"));
        QVERIFY(!names(m_templates->stageEntries()).contains("Announcements"));

        // Only songs have a credit line.
        m_editor->setCreditSlides("first");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("none"));

        QVERIFY(m_editor->remove());
        QCOMPARE(m_editor->templateId(), idText(builtInTitleTemplateId()));
        QCOMPARE(m_editor->kind(), QStringLiteral("title"));
        QVERIFY(m_editor->builtIn());
        QVERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QCOMPARE(names(m_templates->titleEntries()), (QStringList{"Title", "Announcements"}));
    }

    // #509: scripture templates have their own list, where the operator creates, duplicates and
    // deletes them as with the other kinds. A new scripture template starts as a copy of the
    // built-in Scripture template.
    void aScriptureTemplateIsMadeCopiedAndDeletedInItsOwnList()
    {
        QCOMPARE(names(m_templates->scriptureEntries()), (QStringList{"Scripture", "Scripture side by side"}));
        QCOMPARE(names(m_templates->entries()), QStringList{"Lyrics"});

        const QString id = m_editor->create("Readings", "scripture");
        QVERIFY2(!id.isEmpty(), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->templateId(), id);
        QCOMPARE(m_editor->kind(), QStringLiteral("scripture"));
        const Template t = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(t.kind, TemplateKind::Scripture);
        QCOMPARE(t.regions.size(), builtInScriptureTemplate().regions.size());
        QCOMPARE(t.region("main")->style, builtInScriptureTemplate().region("main")->style);

        const QString copy = m_editor->duplicate();
        QCOMPARE(m_editor->kind(), QStringLiteral("scripture"));
        QCOMPARE(names(m_templates->scriptureEntries()),
                 (QStringList{"Scripture", "Scripture side by side", "Readings", "Readings copy"}));
        QCOMPARE(names(m_templates->entries()), QStringList{"Lyrics"});
        QVERIFY(!names(m_templates->titleEntries()).contains("Readings"));
        QVERIFY(!names(m_templates->stageEntries()).contains("Readings"));

        QVERIFY(m_editor->remove());
        QCOMPARE(m_editor->kind(), QStringLiteral("scripture"));
        QVERIFY(m_editor->builtIn());
        QVERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QCOMPARE(names(m_templates->scriptureEntries()), (QStringList{"Scripture", "Scripture side by side", "Readings"}));
    }

    // The look-ahead boxes (#391) are in the source menu. A next-group box starts styled like
    // Default's group box, since both draw on a pill.
    void theLookAheadSourcesCanBeAdded()
    {
        QStringList names;
        for (const QVariant &v : TemplateEditor::sources())
            names << v.toMap().value("name").toString();
        QVERIFY(names.contains("Next slide notes"));
        QVERIFY(names.contains("Next slide group"));
        QVERIFY(names.contains("Next group in arrangement"));

        m_editor->create("Band", "stage");
        m_editor->addRegion("next_arrangement_group");
        m_editor->flush();
        const Template saved = stored();   // region() points into it
        const TextRegion *added = saved.region("next_arrangement_group");
        QVERIFY(added);
        QCOMPARE(added->name, QStringLiteral("Next group in arrangement"));
        QCOMPARE(added->style.weight, builtInStageTemplate().region("group")->style.weight);
        QCOMPARE(added->style.color, builtInStageTemplate().region("group")->style.color);
    }

    // The slide images and the audience mirror (#392) are in the source menu, and a box for one
    // saves with its source.
    void thePictureSourcesCanBeAdded()
    {
        QStringList names;
        for (const QVariant &v : TemplateEditor::sources())
            names << v.toMap().value("name").toString();
        QVERIFY(names.contains("Current slide image"));
        QVERIFY(names.contains("Next slide image"));
        QVERIFY(names.contains("Audience output"));

        m_editor->create("Band", "stage");
        m_editor->addRegion("audience_output");
        m_editor->flush();
        const Template saved = stored();   // region() points into it
        const TextRegion *added = saved.region("audience_output");
        QVERIFY(added);
        QCOMPARE(added->source, RegionSource::AudienceOutput);
        QCOMPARE(added->name, QStringLiteral("Audience output"));
    }

    // An added box shows its source, gets an id of its own, is selected, and is saved.
    void anAddedBoxIsSelectedAndSaved()
    {
        m_editor->create("Band", "stage");
        m_editor->addRegion("notes");
        m_editor->addRegion("clock");   // Default already has one
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock2"));
        QCOMPARE(m_editor->regions().last().toMap().value("source").toString(), QStringLiteral("clock"));
        QCOMPARE(m_editor->regions().last().toMap().value("name").toString(), QStringLiteral("Clock 2"));
        m_editor->flush();
        const Template t = stored();
        QCOMPARE(t.regions.size(), builtInStageTemplate().regions.size() + 2);
        QVERIFY(t.region("notes"));
        QCOMPARE(t.region("notes")->source, RegionSource::Notes);
        QCOMPARE(t.region("notes")->name, QStringLiteral("Notes"));
        QCOMPARE(t.region("clock2")->source, RegionSource::Clock);
        // Styled like Default's clock, in the middle of the screen where it can be seen.
        QCOMPARE(t.region("clock2")->style.fontFamily, QStringLiteral("Menlo"));
        QVERIFY(t.region("clock2")->style.frame.contains(QPointF(0.5, 0.5)));

        m_editor->addRegion("countdown");   // not a source this version knows
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->regions().size(), t.regions.size());
    }

    // The box after it is selected next; the last box can't go, so a stage never has none.
    void aRemovedBoxIsGoneAndTheLastOneStays()
    {
        m_editor->create("Band", "stage");
        m_editor->selectRegion("title");
        m_editor->removeRegion();
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));
        m_editor->flush();
        QVERIFY(!stored().region("title"));
        QCOMPARE(stored().regions.size(), builtInStageTemplate().regions.size() - 1);

        while (m_editor->regions().size() > 1)
            m_editor->removeRegion();
        QCOMPARE(m_editor->regionId(), m_editor->regions().first().toMap().value("id").toString());
        m_editor->removeRegion();
        QCOMPARE(m_editor->regions().size(), 1);
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->flush();
        QCOMPARE(stored().regions.size(), 1);
    }

    void aBoxsSourceChangesAndPersists()
    {
        m_editor->create("Band", "stage");
        m_editor->selectRegion("next");
        m_editor->setRegionSource("notes");
        QCOMPARE(m_editor->regionSource(), QStringLiteral("notes"));
        m_editor->flush();
        QCOMPARE(stored().region("next")->source, RegionSource::Notes);

        m_editor->setRegionSource("countdown");
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->flush();
        QCOMPARE(stored().region("next")->source, RegionSource::Notes);
    }

    // Sets a clock box's format one option at a time, then checks that the template saves it and
    // the stage draws it (#394).
    void aClockBoxsFormatChangesAndPersists()
    {
        m_editor->create("Band", "stage");
        m_editor->selectRegion("clock");
        QCOMPARE(m_editor->clockFormat(), (QVariantMap{{"twelveHour", false}, {"amPm", true}, {"seconds", true}}));
        m_editor->setClockFormat({{"twelveHour", true}});
        m_editor->setClockFormat({{"seconds", false}});   // keeps 12-hour
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->clockFormat(), (QVariantMap{{"twelveHour", true}, {"amPm", true}, {"seconds", false}}));
        const QVariantMap clock = m_editor->regions()[2].toMap();
        QCOMPARE(clock.value("id").toString(), QStringLiteral("clock"));
        QCOMPARE(clock.value("clockFormat").value<ClockFormat>(), (ClockFormat{true, true, false}));
        m_editor->setClockFormat({{"amPm", false}});
        m_editor->flush();
        QCOMPARE(stored().region("clock")->clock, (ClockFormat{true, false, false}));
    }

    void anInvalidClockFormatIsRefused()
    {
        m_editor->create("Band", "stage");
        m_editor->selectRegion("clock");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setClockFormat({{"twelveHour", true}, {"seconds", "no"}});
        QCOMPARE(m_editor->warnings().size(), 1);
        QVERIFY2(m_editor->warnings().first().contains("seconds"), qPrintable(m_editor->warnings().first()));
        QCOMPARE(changed.count(), 1);   // the controls snap back
        m_editor->flush();
        QCOMPARE(stored().region("clock")->clock, ClockFormat{});

        m_editor->create("Ours");   // a lyrics template has no clock box
        m_editor->setClockFormat({{"twelveHour", true}});
        QVERIFY(!m_editor->error().isEmpty());
        m_editor->flush();
        QCOMPARE(stored().regions[0].clock, ClockFormat{});
    }

    // The editor can add a fixed-text box (#395) with starting text. Its text changes and saves.
    void aFixedTextBoxsTextChangesAndPersists()
    {
        m_editor->create("Band", "stage");
        m_editor->addRegion("fixed_text");
        QCOMPARE(m_editor->regionId(), QStringLiteral("fixed_text"));
        QCOMPARE(m_editor->fixedText(), QStringLiteral("Text"));
        m_editor->setFixedText("NEXT");
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->fixedText(), QStringLiteral("NEXT"));
        const QVariantMap label = m_editor->regions().last().toMap();
        QCOMPARE(label.value("text").toString(), QStringLiteral("NEXT"));
        m_editor->flush();
        const Template saved = stored();   // region() points into it
        const TextRegion *added = saved.region("fixed_text");
        QVERIFY(added);
        QCOMPARE(added->name, QStringLiteral("Fixed text"));
        QCOMPARE(added->text, QStringLiteral("NEXT"));
        // Cleared text saves as empty, and the box shows nothing.
        m_editor->setFixedText("");
        m_editor->flush();
        QCOMPARE(stored().region("fixed_text")->text, QString());
    }

    void aFixedTextThatCantBeSavedIsRefused()
    {
        m_editor->create("Band", "stage");
        m_editor->addRegion("fixed_text");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setFixedText(QString(templatelimits::kTextLength + 1, u'x'));
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(changed.count(), 1);   // the field goes back
        QCOMPARE(m_editor->fixedText(), QStringLiteral("Text"));

        m_editor->selectRegion("title");   // a box that isn't a fixed-text one
        m_editor->setFixedText("NEXT");
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->flush();
        QCOMPARE(stored().region("title")->text, QString());

        m_editor->select(builtInStageTemplateId().toString(QUuid::WithoutBraces));   // can't be changed
        m_editor->selectRegion("title");
        m_editor->setFixedText("NEXT");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->fixedText(), QString());
    }

    // A stage box can be hidden and shown again without deleting it (#522). The editor still lists
    // and saves a hidden box, and undo reverts the change.
    void aHiddenBoxStaysListedAndIsUndone()
    {
        m_editor->create("Band", "stage");
        const QStringList ids = regionIds(*m_editor);
        m_editor->selectRegion("clock");
        m_editor->setRegionHidden(true);
        QVERIFY(m_editor->error().isEmpty());
        QVERIFY(m_editor->regionHidden());
        QCOMPARE(regionIds(*m_editor), ids);
        QVERIFY(m_editor->regions()[ids.indexOf("clock")].toMap().value("hidden").toBool());
        QVERIFY(!m_editor->regions()[0].toMap().value("hidden").toBool());
        QVERIFY(m_editor->flush());
        QVERIFY(stored().region("clock")->hidden);

        m_editor->selectRegion("title");
        m_editor->undo();
        QCOMPARE(m_editor->regionId(), QStringLiteral("clock"));
        QVERIFY(!m_editor->regionHidden());
        QVERIFY(!m_editor->regions()[ids.indexOf("clock")].toMap().value("hidden").toBool());
        QVERIFY(m_editor->flush());
        QVERIFY(!stored().region("clock")->hidden);
    }

    void onlyAnEditableStageBoxCanBeHidden()
    {
        m_editor->create("Ours");
        m_editor->setRegionHidden(true);
        QVERIFY(!m_editor->error().isEmpty());
        QVERIFY(!m_editor->regions()[0].toMap().value("hidden").toBool());

        m_editor->select(builtInStageTemplateId().toString(QUuid::WithoutBraces));
        m_editor->selectRegion("clock");
        m_editor->setRegionHidden(true);
        QVERIFY(!m_editor->error().isEmpty());
        for (const QVariant &r : m_editor->regions())
            QVERIFY(!r.toMap().value("hidden").toBool());

        // Showing a box that is already shown doesn't count as an edit.
        m_editor->create("Band", "stage");
        m_editor->setRegionHidden(false);
        QVERIFY(m_editor->error().isEmpty());
        QVERIFY(!m_editor->canUndo());
    }

    // The canvas captions each stage box (#522) with its name, then what it shows when the name
    // doesn't say, then whether it's hidden.
    void aStageBoxsCaptionSaysWhatItShows()
    {
        m_editor->create("Band", "stage");
        auto caption = [this](const QString &id) {
            for (const QVariant &r : m_editor->regions()) {
                if (r.toMap().value("id") == id)
                    return r.toMap().value("caption").toString();
            }
            return QStringLiteral("(no box)");
        };
        QCOMPARE(caption("current"), QStringLiteral("Current slide"));
        m_editor->selectRegion("current");
        m_editor->renameRegion("Lyrics");
        QCOMPARE(caption("current"), QStringLiteral("Lyrics · Current slide"));
        m_editor->setRegionHidden(true);
        QCOMPARE(caption("current"), QStringLiteral("Lyrics · Current slide · hidden"));

        m_editor->addRegion("fixed_text");
        QCOMPARE(caption("fixed_text"), QStringLiteral("Fixed text"));
    }

    // The stage draws a group name on a pill that takes its text color from the group (#379), so
    // the editor reports when the selected box is a group pill (#519).
    void theEditorSaysWhenTheSelectedBoxIsOnAPill()
    {
        m_editor->create("Band", "stage");
        m_editor->selectRegion("group");
        QVERIFY(m_editor->regionOnPill());
        m_editor->selectRegion("title");
        QVERIFY(!m_editor->regionOnPill());
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setRegionSource("next_arrangement_group");
        QVERIFY(changed.count() > 0);
        QVERIFY(m_editor->regionOnPill());

        m_editor->create("Ours");
        QVERIFY(!m_editor->regionOnPill());
    }

    // A stage template's background color (#395) changes and saves, and the stage draws it.
    void theStageBackgroundChangesAndPersists()
    {
        m_editor->create("Band", "stage");
        QCOMPARE(m_editor->backgroundColor(), QStringLiteral("#000000"));
        m_editor->setBackgroundColor("#1A2B3C");
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->backgroundColor(), QStringLiteral("#1a2b3c"));
        m_editor->flush();
        QCOMPARE(stored().backgroundColor, QStringLiteral("#1a2b3c"));
    }

    void aBackgroundThatCantBeDrawnIsRefused_data()
    {
        QTest::addColumn<QString>("color");
        QTest::newRow("a name") << "red";
        QTest::newRow("with alpha") << "#80ff0000";
        QTest::newRow("empty") << "";
    }
    void aBackgroundThatCantBeDrawnIsRefused()
    {
        QFETCH(QString, color);
        m_editor->create("Band", "stage");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setBackgroundColor(color);
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(changed.count(), 1);   // the swatch goes back
        m_editor->flush();
        QCOMPARE(stored().backgroundColor, QStringLiteral("#000000"));
    }

    void onlyAnEditableStageTemplateTakesABackground()
    {
        m_editor->create("Ours");
        m_editor->setBackgroundColor("#336699");
        QVERIFY(!m_editor->error().isEmpty());
        m_editor->flush();
        QCOMPARE(stored().backgroundColor, QStringLiteral("#000000"));

        m_editor->select(builtInStageTemplateId().toString(QUuid::WithoutBraces));
        m_editor->setBackgroundColor("#336699");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->backgroundColor(), QStringLiteral("#000000"));
    }

    // A lyrics, scripture or title template's background (#535) is a media asset or a color. The
    // editor sets it through the shared picker's ids and saves it like any edit.
    void theTemplateBackgroundChangesAndPersists()
    {
        m_editor->create("Christmas");
        QCOMPARE(m_editor->backgroundId(), QString());
        const QUuid asset = QUuid::createUuid();
        m_editor->setBackgroundId(asset.toString(QUuid::WithoutBraces));
        QVERIFY(m_editor->error().isEmpty() && m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->backgroundId(), asset.toString(QUuid::WithoutBraces));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().background, BackgroundRef::media(asset));

        m_editor->setBackgroundId("#336699");
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().background, BackgroundRef::solid("#336699"));

        m_editor->undo();
        QCOMPARE(m_editor->backgroundId(), asset.toString(QUuid::WithoutBraces));

        m_editor->setBackgroundId("");   // the picker's None
        QVERIFY(m_editor->flush());
        QVERIFY(stored().background.isNull());
    }

    void aTemplateBackgroundThatIsntOneIsRefused()
    {
        m_editor->create("Christmas");
        m_editor->setBackgroundId("#336699");
        QVERIFY(m_editor->flush());
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setBackgroundId("sunrise.mp4");
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(changed.count(), 1);   // the control goes back
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().background, BackgroundRef::solid("#336699"));
    }

    // A stage template draws its own background color, and a built-in can't change.
    void onlyAnEditableNonStageTemplateTakesATemplateBackground()
    {
        m_editor->create("Band", "stage");
        m_editor->setBackgroundId("#336699");
        QVERIFY(!m_editor->error().isEmpty());
        QVERIFY(m_editor->flush());
        QVERIFY(stored().background.isNull());

        m_editor->select(builtInLyricsTemplateId().toString(QUuid::WithoutBraces));
        m_editor->setBackgroundId("#336699");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->backgroundId(), QString());
    }

    // A source from a later version is kept through edits to the box and the rest of the
    // template, so opening the file in this version doesn't lose it.
    void anUnknownSourceSurvivesAnEdit()
    {
        const QString id = m_editor->create("Band", "stage");
        Template t = stored();
        t.regions[0].extra["source"] = "countdown";
        t.regions[0].source = RegionSource::Unknown;
        QVERIFY(m_templates->save(t).ok);
        m_editor->selectRegion(t.regions[0].id);
        QCOMPARE(m_editor->regions().first().toMap().value("source").toString(), QString());
        m_editor->setStyle(map("{'color': '#00ff00'}"));
        m_editor->addRegion("notes");
        m_editor->flush();
        const QByteArray saved = templateToJson(m_templates->templates().value(QUuid::fromString(id)));
        const QJsonObject region = QJsonDocument::fromJson(saved).object().value("regions").toArray().first().toObject();
        QCOMPARE(region.value("source").toString(), QStringLiteral("countdown"));
        QCOMPARE(region.value("color").toString(), QStringLiteral("#00ff00"));
    }

    // A lyrics, title or scripture template gains text boxes that show the same fixed text on
    // every slide (#397). Each new box gets a unique id, becomes selected, and is saved.
    void aTextBoxIsAddedToEveryKindOfTemplate()
    {
        m_editor->select(idText(builtInScriptureTemplateId()));
        const QString scripture = m_editor->duplicate();
        const QStringList made = {m_editor->create("Ours"), m_editor->create("Heading", "title"), scripture};
        for (const QString &id : made) {
            m_editor->select(id);
            const qsizetype before = m_editor->regions().size();
            m_editor->addRegion("fixed_text");
            m_editor->addRegion("fixed_text");
            QVERIFY2(m_editor->error().isEmpty() && m_editor->warnings().isEmpty(), qPrintable(m_editor->error()));
            QCOMPARE(m_editor->regionId(), QStringLiteral("text2"));
            QCOMPARE(m_editor->regions().last().toMap().value("name").toString(), QStringLiteral("Text 2"));
            QCOMPARE(m_editor->preview().regions.value("text").text, QStringLiteral("Text"));
            QVERIFY(m_editor->flush());
            const Template t = stored();
            QCOMPARE(t.regions.size(), before + 2);
            QCOMPARE(t.region("text")->source, RegionSource::FixedText);
            QCOMPARE(t.region("text")->name, QStringLiteral("Text"));
        }

        // Boxes can be added up to the same limit as a stage template's.
        while (m_editor->regions().size() < templatelimits::kRegions)
            QCOMPARE(m_editor->addRegion("fixed_text"), m_editor->regionId());
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->addRegion("fixed_text"), QString());   // refused
        QCOMPARE(m_editor->regions().size(), templatelimits::kRegions);
        QVERIFY(!m_editor->warnings().isEmpty());
    }

    // Only a stage box shows a source such as the clock. A lyrics template's boxes show the
    // slide or fixed text.
    void aLyricsTemplateTakesOnlyTextBoxes()
    {
        m_editor->create("Ours");
        m_editor->addRegion("clock");
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->setRegionSource("clock");
        QVERIFY(!m_editor->error().isEmpty());
        m_editor->flush();
        QCOMPARE(stored().regions.size(), 1);
        QCOMPARE(stored().regions[0].id, QStringLiteral("main"));
        QCOMPARE(stored().regions[0].source, RegionSource::CurrentSlide);
    }

    // An added box's fixed text changes and is saved. The main region shows the slide, so it
    // has no fixed text to set.
    void aTextBoxsFixedTextChangesAndPersists()
    {
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        m_editor->setFixedText("Sing along");
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("text")->text, QStringLiteral("Sing along"));
        QCOMPARE(m_editor->preview().regions.value("text").text, QStringLiteral("Sing along"));

        m_editor->selectRegion("main");
        m_editor->setFixedText("Lost");
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->flush();
        QVERIFY(stored().region("main")->text.isEmpty());
    }

    // Songs draw their slides in "main", so "main" stays. Removing the last box selects the box
    // before it.
    void theMainRegionCantBeRemoved()
    {
        m_editor->create("Ours");
        m_editor->removeRegion();
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->regions().size(), 1);

        m_editor->addRegion("fixed_text");
        QVERIFY(m_editor->regionRemovable());
        m_editor->selectRegion("main");
        QVERIFY(!m_editor->regionRemovable());
        // Each box reports this for its menu, whichever box is selected (#571).
        QVERIFY(boxValue("main", "removeRefusal").contains("main box"));
        QCOMPARE(boxValue("text", "removeRefusal"), QString());
        m_editor->selectRegion("text");
        m_editor->removeRegion();
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().regions.size(), 1);
    }

    // Removing the credit region turns the credit off, so the setting is never on while no
    // region can show the credit. Turning the credit on again adds the region back.
    void removingTheCreditRegionTurnsTheCreditOff()
    {
        m_editor->create("Credited");
        m_editor->setCreditSlides("first");
        m_editor->selectRegion("credit");
        m_editor->removeRegion();
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("none"));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().creditSlides, CreditSlides::None);
        QVERIFY(!stored().region("credit"));

        m_editor->setCreditSlides("last");
        QVERIFY(m_editor->flush());
        QVERIFY(stored().region("credit"));
    }

    // A scripture template's reference and attribution regions can be removed. The reading still
    // shows its attribution, at the end of the passage (see liveitem).
    void scripturesOtherRegionsCanBeRemoved()
    {
        m_editor->select(idText(builtInScriptureTemplateId()));
        m_editor->duplicate();
        for (const char *id : {"reference", "attribution"}) {
            m_editor->selectRegion(id);
            m_editor->removeRegion();
            QVERIFY2(m_editor->warnings().isEmpty() && m_editor->error().isEmpty(), id);
        }
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().regions.size(), 1);
        QCOMPARE(stored().regions[0].id, QStringLiteral("main"));
    }

    // A rename changes the name the lists show, never the id that slide overrides use. Boxes of
    // every kind can be renamed, built-in regions included.
    void aRenamedBoxKeepsItsId()
    {
        m_editor->create("Ours");
        // The name field's value changes only when the selected box or its name changes, so a
        // save can't rewrite a name being typed.
        QCOMPARE(m_editor->regionName(), QStringLiteral("Lyrics"));
        QSignalSpy named(m_editor.get(), &TemplateEditor::regionNameChanged);
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        QCOMPARE(named.count(), 0);
        m_editor->addRegion("fixed_text");
        QCOMPARE(named.count(), 1);
        QCOMPARE(m_editor->regionName(), QStringLiteral("Text"));
        m_editor->selectRegion("main");

        m_editor->renameRegion("  Words  ");
        QCOMPARE(m_editor->regions().first().toMap().value("name").toString(), QStringLiteral("Words"));
        QCOMPARE(m_editor->regionName(), QStringLiteral("Words"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("main")->name, QStringLiteral("Words"));

        // A blank name keeps the old one. A name too long to save is refused.
        QSignalSpy changed(m_editor.get(), &TemplateEditor::regionNameChanged);
        m_editor->renameRegion("   ");
        QCOMPARE(changed.count(), 1);   // the field goes back
        QVERIFY(m_editor->warnings().isEmpty());
        m_editor->renameRegion(QString(templatelimits::kTextLength + 1, u'x'));
        QVERIFY(!m_editor->warnings().isEmpty());
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("main")->name, QStringLiteral("Words"));

        // Another box signals even when it has the same name, so the field starts afresh.
        m_editor->renameRegion("Text");
        named.clear();
        m_editor->selectRegion("text");
        QCOMPARE(named.count(), 1);

        m_editor->create("Band", "stage");
        m_editor->selectRegion("clock");
        m_editor->renameRegion("Time");
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("clock")->name, QStringLiteral("Time"));

        m_editor->select(idText(builtInLyricsTemplateId()));
        m_editor->renameRegion("Verses");
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(builtInLyricsTemplate().regions[0].name, m_editor->regions().first().toMap().value("name").toString());
    }

    // A box's place in the list is its drawing order, and later boxes draw on top.
    void aBoxMovesInTheList()
    {
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        m_editor->addRegion("fixed_text");   // text2, selected
        QVERIFY(m_editor->canMoveUp() && !m_editor->canMoveDown());
        m_editor->moveRegion(-2);
        QCOMPARE(regionIds(*m_editor), (QStringList{"text2", "main", "text"}));
        QCOMPARE(m_editor->regionId(), QStringLiteral("text2"));
        QVERIFY(!m_editor->canMoveUp() && m_editor->canMoveDown());
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().regions[0].id, QStringLiteral("text2"));

        m_editor->moveRegion(3);
        QVERIFY(!m_editor->warnings().isEmpty());
        m_editor->moveRegion(-1);
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(regionIds(*m_editor), (QStringList{"text2", "main", "text"}));
        m_editor->moveRegion(1);
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text2", "text"}));

        m_editor->select(idText(builtInLyricsTemplateId()));
        QVERIFY(!m_editor->canMoveDown() && !m_editor->regionRemovable());
        m_editor->moveRegion(1);
        QVERIFY(!m_editor->error().isEmpty());
    }

    // #642. The copy goes just above the original and is selected. It is offset so that both boxes can be seen.
    void aDuplicatedBoxIsACopyJustAboveTheOriginal()
    {
        m_editor->create("Band", "stage");
        m_editor->addRegion("clock");
        m_editor->setClockFormat(map("{'seconds': true}"));
        m_editor->setStyle(map("{'color': '#ffcc00', 'frame': {'x': 0.1, 'y': 0.2, 'w': 0.3, 'h': 0.1}}"));
        m_editor->setRegionHidden(true);
        const QString original = m_editor->regionId();
        m_editor->moveRegion(-1);
        const QStringList ordered = regionIds(*m_editor);

        const QString copy = m_editor->duplicateRegion();
        QVERIFY2(!copy.isEmpty(), qPrintable(problems()));
        QCOMPARE(m_editor->regionId(), copy);
        QStringList expected = ordered;
        expected.insert(ordered.indexOf(original) + 1, copy);
        QCOMPARE(regionIds(*m_editor), expected);

        QVERIFY(m_editor->flush());
        const Template saved = stored();
        const TextRegion from = *saved.region(original);
        TextRegion to = *saved.region(copy);
        QCOMPARE(to.style.frame, QRectF(0.12, 0.22, 0.3, 0.1));
        QVERIFY(to.name != from.name);
        QCOMPARE(to.source, RegionSource::Clock);
        QVERIFY(to.clock.seconds && to.hidden);
        to.style.frame = from.style.frame;
        QCOMPARE(to.style, from.style);

        // This is one undo step, and undoing it selects the original again.
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor), ordered);
        QCOMPARE(m_editor->regionId(), original);
    }

    // At the edges there's room on one side only, and every copy still gets a place of its own.
    void copiesAtAnEdgeDontCoverEachOther()
    {
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        for (const char *frame : {"{'frame': {'x': 0.7, 'y': 0.9, 'w': 0.3, 'h': 0.1}}",
                                  "{'frame': {'x': 0, 'y': 0.9, 'w': 1, 'h': 0.1}}"}) {
            m_editor->selectRegion("text");
            m_editor->setStyle(map(frame));
            m_editor->copyRegion();
            for (int i = 0; i < 3; ++i)
                QVERIFY(!m_editor->duplicateRegion().isEmpty());
            QVERIFY(!m_editor->pasteRegion().isEmpty());
            QVERIFY(!m_editor->pasteRegion().isEmpty());
            QVERIFY(m_editor->flush());
            const QList<TextRegion> boxes = stored().regions;
            for (qsizetype a = 0; a < boxes.size(); ++a) {
                for (qsizetype b = a + 1; b < boxes.size(); ++b)
                    QVERIFY2(boxes[a].style.frame != boxes[b].style.frame, qPrintable(boxes[a].id + " and " + boxes[b].id));
            }
        }
    }

    // The numbers in the ids and names continue from the copied box's own, as "text", "text2" and "text3" do for added
    // boxes.
    void aCopiedBoxGetsItsOwnIdAndName()
    {
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        QCOMPARE(m_editor->duplicateRegion(), QStringLiteral("text2"));
        QCOMPARE(m_editor->regionName(), QStringLiteral("Text 2"));
        QCOMPARE(m_editor->duplicateRegion(), QStringLiteral("text3"));
        QCOMPARE(m_editor->regionName(), QStringLiteral("Text 3"));
        m_editor->renameRegion("Welcome");
        QCOMPARE(m_editor->duplicateRegion(), QStringLiteral("text4"));
        QCOMPARE(m_editor->regionName(), QStringLiteral("Welcome 2"));
        // The copy of a box whose name has the maximum length can still be saved.
        m_editor->renameRegion(QString(TemplateEditor::maxTextLength(), 'n'));
        QVERIFY(!m_editor->duplicateRegion().isEmpty());
        QCOMPARE(m_editor->regionName().size(), TemplateEditor::maxTextLength());
        QVERIFY(m_editor->regionName().endsWith(" 2"));
        QVERIFY2(m_editor->flush(), qPrintable(problems()));
        QCOMPARE(stored().regions.size(), 6);
    }

    // #642. Paste puts the box on top, at the same place. It does the same in another template.
    void aCopiedBoxIsPastedOnTopAlsoInAnotherTemplate()
    {
        m_editor->create("Ours");
        QCOMPARE(m_editor->pasteRefusal(), QStringLiteral("Copy a box first."));
        QVERIFY(m_editor->pasteRegion().isEmpty());
        m_editor->addRegion("fixed_text");
        m_editor->setFixedText("Welcome");
        const QRectF frame(0.1, 0.2, 0.3, 0.1);
        m_editor->setStyle(map("{'color': '#ffcc00', 'frame': {'x': 0.1, 'y': 0.2, 'w': 0.3, 'h': 0.1}}"));
        m_editor->moveRegion(-1);
        m_editor->copyStyle();
        m_editor->copyRegion();
        QCOMPARE(m_editor->pasteRefusal(), QString());
        m_editor->setFixedText("Changed since");   // the copy keeps what the box was

        // The original is at that place, so the copy moves. So does the next one.
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("text2"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main", "text2"}));
        QCOMPARE(m_editor->fixedText(), QStringLiteral("Welcome"));
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("text3"));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("text2")->style.frame, frame.translated(0.02, 0.02));
        QCOMPARE(stored().region("text3")->style.frame, frame.translated(0.04, 0.04));

        m_editor->create("Another", "title");
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("text"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));
        QVERIFY(m_editor->hasCopiedStyle());
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().region("text")->style.frame, frame);
        QCOMPARE(stored().region("text")->style.color, QStringLiteral("#ffcc00"));
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor), QStringList{"main"});
        QVERIFY(!m_editor->canUndo());
    }

    // Outside a stage template, the user would have no way to show a hidden box again.
    void aHiddenBoxPastedOutsideAStageTemplateShows()
    {
        m_editor->create("Band", "stage");
        m_editor->addRegion("fixed_text");
        m_editor->setRegionHidden(true);
        m_editor->copyRegion();
        m_editor->pasteRegion();
        QVERIFY(m_editor->regionHidden());
        m_editor->create("Ours");
        QVERIFY(!m_editor->pasteRegion().isEmpty());
        QVERIFY(!m_editor->regionHidden());
    }

    // Only a stage box shows a stage source. Other templates have boxes that a song or reading fills in. Of those, only
    // the slide's text means the same on a stage.
    void aBoxThatCantBePastedSaysWhy()
    {
        const auto refuses = [this](const QString &why) {
            const QStringList before = regionIds(*m_editor);
            QVERIFY(m_editor->pasteRegion().isEmpty());
            QCOMPARE(regionIds(*m_editor), before);
            QVERIFY2(problems().contains(why), qPrintable(problems()));
            QCOMPARE(m_editor->pasteRefusal(), problems());
        };
        m_editor->create("Band", "stage");
        const QString stage = m_editor->templateId();
        m_editor->addRegion("clock");
        m_editor->copyRegion();
        const QString ours = m_editor->create("Ours");
        refuses("Only a stage box can show \"Clock\"");

        m_editor->copyRegion();   // "main"
        refuses("only one");
        m_editor->select(stage);
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("main"));
        QCOMPARE(m_editor->regionSource(), QStringLiteral("current_slide"));

        m_editor->select(idText(builtInScriptureTemplateId()));
        m_editor->selectRegion("reference");
        m_editor->copyRegion();   // the one command that a built-in allows
        refuses("built in");
        for (const QString &id : {stage, ours}) {
            m_editor->select(id);
            refuses("can't show \"Reference\"");
        }
        m_editor->select(idText(builtInScriptureTemplateId()));
        m_editor->duplicate();
        refuses("only one");
        m_editor->selectRegion("reference");
        m_editor->removeRegion();
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("reference"));

        m_editor->select(stage);
        while (m_editor->regions().size() < templatelimits::kRegions)
            QVERIFY(!m_editor->addRegion("clock").isEmpty());
        refuses("at most 32 boxes");
    }

    void aCopiedBoxIsForgottenWhenAnotherLibraryOpens()
    {
        m_editor->copyRegion();
        m_editor->create("Band", "stage");
        QCOMPARE(m_editor->pasteRefusal(), QString());
        QSignalSpy changed(m_editor.get(), &TemplateEditor::pasteRefusalChanged);
        QVERIFY(m_songs->openLibrary(m_dir.filePath("copied-box")));
        QVERIFY(changed.count() > 0);
        m_editor->create("Band", "stage");
        QCOMPARE(m_editor->pasteRefusal(), QStringLiteral("Copy a box first."));
    }

    // Cut does Copy and Delete in one undo step.
    void aCutBoxCanBePastedBack()
    {
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        m_editor->copyRegion();
        m_editor->selectRegion("main");
        QVERIFY(!m_editor->cutRegion());
        QVERIFY(problems().contains("main box"));
        QCOMPARE(m_editor->pasteRefusal(), QString());   // the refused Cut left the copy alone

        m_editor->setCreditSlides("last");
        m_editor->selectRegion("credit");
        QVERIFY(m_editor->cutRegion());
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("none"));
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text", "credit"}));
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("last"));
        m_editor->redo();

        // Without its setting, the pasted credit box would stay empty.
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("credit"));
        QCOMPARE(m_editor->creditSlides(), QStringLiteral("last"));
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().creditSlides, CreditSlides::Last);
    }

    // Add Box gives the name the same number as the id. After a rename, another box's name may already have that number.
    void anAddedBoxGetsANameNoOtherBoxHas()
    {
        m_editor->create("Band", "stage");
        while (m_editor->regions().size() > 1)
            m_editor->removeRegion();
        m_editor->setRegionSource("notes");
        const auto added = [this] { return QStringList{m_editor->addRegion("clock"), m_editor->regionName()}; };
        const QString first = m_editor->addRegion("clock");
        m_editor->renameRegion("Big");
        QCOMPARE(added(), (QStringList{first + "2", "Clock 2"}));
        m_editor->renameRegion("Clock 3");
        QCOMPARE(added(), (QStringList{first + "3", "Clock 4"}));
    }

    // A slide's own text for the cut box is stored under its id, so Duplicate mustn't take the id.
    void aDuplicateLeavesACutBoxItsId()
    {
        m_editor->create("Ours");
        m_editor->addRegion("fixed_text");
        QCOMPARE(m_editor->duplicateRegion(), QStringLiteral("text2"));
        QVERIFY(m_editor->cutRegion());
        m_editor->selectRegion("text");
        QCOMPARE(m_editor->duplicateRegion(), QStringLiteral("text3"));
        QCOMPARE(m_editor->pasteRegion(), QStringLiteral("text2"));
    }

    void aBoxGoesToTheFrontOrTheBack()
    {
        m_editor->create("Band", "stage");
        const QStringList ids = regionIds(*m_editor);
        m_editor->selectRegion(ids[1]);
        m_editor->bringRegionToFront();
        QCOMPARE(regionIds(*m_editor).last(), ids[1]);
        m_editor->sendRegionToBack();
        QCOMPARE(regionIds(*m_editor).first(), ids[1]);
        QCOMPARE(m_editor->regionId(), ids[1]);
        m_editor->sendRegionToBack();   // it's there already
        QVERIFY2(problems().isEmpty(), qPrintable(problems()));
        m_editor->undo();
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor), ids);
        QVERIFY(!m_editor->canUndo());
    }

    // Each refusal changes nothing, and the box gives the same reason for its menu.
    void aBoxThatCantBeDuplicatedSaysWhy()
    {
        const auto refuses = [this](const QString &why) {
            const QStringList before = regionIds(*m_editor);
            QVERIFY(m_editor->duplicateRegion().isEmpty());
            QCOMPARE(regionIds(*m_editor), before);
            QVERIFY2(problems().contains(why), qPrintable(problems()));
            QCOMPARE(boxValue(m_editor->regionId(), "duplicateRefusal"), problems());
        };
        refuses("built in");

        // A song fills in "main" and the credit by id, so a second one would stay empty.
        m_editor->create("Ours");
        refuses("only one");
        m_editor->setCreditSlides("last");
        m_editor->selectRegion("credit");
        refuses("only one");

        m_editor->create("Band", "stage");
        while (m_editor->regions().size() < templatelimits::kRegions)
            QVERIFY(!m_editor->duplicateRegion().isEmpty());
        refuses("at most 32 boxes");
    }

    // Deleted here or elsewhere, a stage template gives way to the built-in Default stage
    // layout, which can only be duplicated.
    void aDeletedStageTemplateGoesBackToTheDefault()
    {
        const QString first = m_editor->create("Band", "stage");
        QVERIFY(m_editor->remove());
        QCOMPARE(m_editor->templateId(), idText(builtInStageTemplateId()));
        QCOMPARE(m_editor->kind(), QStringLiteral("stage"));
        QVERIFY(m_editor->builtIn());
        m_editor->addRegion("notes");
        QVERIFY(!m_editor->error().isEmpty());
        m_editor->selectRegion("clock");
        m_editor->removeRegion();
        m_editor->setRegionSource("notes");
        QCOMPARE(m_editor->regions().size(), builtInStageTemplate().regions.size());
        QCOMPARE(m_editor->regions()[2].toMap().value("source").toString(), QStringLiteral("clock"));

        const QString copy = m_editor->duplicate();
        QCOMPARE(m_editor->name(), QStringLiteral("Default copy"));
        QCOMPARE(m_editor->kind(), QStringLiteral("stage"));
        QVERIFY(m_templates->remove(QUuid::fromString(copy)).ok);
        QCOMPARE(m_editor->templateId(), idText(builtInStageTemplateId()));
        QVERIFY(!m_templates->templates().contains(QUuid::fromString(first)));
    }

    void duplicateRenameAndDelete()
    {
        const QString copy = m_editor->duplicate();   // of the built-in
        QCOMPARE(m_editor->templateId(), copy);
        QCOMPARE(m_editor->name(), QStringLiteral("Lyrics copy"));
        m_editor->setStyle(map("{'fontFamily': 'Georgia'}"));
        const QString second = m_editor->duplicate();
        QVERIFY(second != copy);
        QCOMPARE(storedStyle().fontFamily, QStringLiteral("Georgia"));   // the pending edit came along

        m_editor->rename("  Christmas  ");
        QCOMPARE(stored().name, QStringLiteral("Christmas"));
        m_editor->rename("");   // refused
        QCOMPARE(stored().name, QStringLiteral("Christmas"));

        QVERIFY(m_editor->remove());
        QVERIFY(!m_templates->templates().contains(QUuid::fromString(second)));
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
        QCOMPARE(names(m_templates->entries()), (QStringList{"Lyrics", "Lyrics copy"}));
    }

    void eachPropertyAppliesAndPersists_data()
    {
        QTest::addColumn<QByteArray>("change");
        QTest::newRow("fontFamily") << QByteArray("{'fontFamily': 'Georgia'}");
        QTest::newRow("weight") << QByteArray("{'weight': 800}");
        QTest::newRow("maxSize") << QByteArray("{'maxSize': 0.1}");
        QTest::newRow("minSize") << QByteArray("{'minSize': 0.02}");
        QTest::newRow("growToFit") << QByteArray("{'growToFit': true}");
        QTest::newRow("color") << QByteArray("{'color': '#ffcc00'}");
        QTest::newRow("align") << QByteArray("{'align': 'left'}");
        QTest::newRow("verticalAlign") << QByteArray("{'verticalAlign': 'bottom'}");
        QTest::newRow("lineHeight") << QByteArray("{'lineHeight': 1.4}");
        QTest::newRow("shadow") << QByteArray("{'shadow': {'enabled': false, 'color': '#102030', 'opacity': 0.5, 'blur': 0.2, 'offset': 0.01}}");
        QTest::newRow("outline") << QByteArray("{'outline': {'color': '#ff0000', 'width': 0.004}}");
        QTest::newRow("frame") << QByteArray("{'frame': {'x': 0.1, 'y': 0.6, 'w': 0.8, 'h': 0.3}}");
        // The properties that Theme mode's controls have set since #390.
        QTest::newRow("italic") << QByteArray("{'italic': true}");
        QTest::newRow("underline") << QByteArray("{'underline': true}");
        QTest::newRow("strikeout") << QByteArray("{'strikeout': true}");
        QTest::newRow("capitalization") << QByteArray("{'capitalization': 'all_caps'}");
        QTest::newRow("scroll") << QByteArray("{'scroll': {'direction': 'left', 'speed': 0.2}}");
        QTest::newRow("list") << QByteArray("{'list': 'number'}");
        QTest::newRow("letterSpacing") << QByteArray("{'letterSpacing': 0.1}");
        QTest::newRow("justify") << QByteArray("{'align': 'justify'}");
        QTest::newRow("opacity") << QByteArray("{'opacity': 0.5}");
        QTest::newRow("fill") << QByteArray("{'fill': {'enabled': true, 'color': '#203040', 'opacity': 0.4, 'radius': 0.02, 'padding': 0.01, 'lines': true}}");
    }

    void eachPropertyAppliesAndPersists()
    {
        QFETCH(QByteArray, change);
        m_editor->create("Ours");
        const QJsonObject wanted = json(change.constData());
        m_editor->setStyle(wanted.toVariantMap());
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        const QString key = wanted.begin().key();
        // At once in the editor; in the library once saved.
        QCOMPARE(QJsonValue::fromVariant(m_editor->style().value(key)), wanted.value(key));
        QCOMPARE(regionStyleToJson(m_editor->preview().regions.value("main").style).value(key), wanted.value(key));
        QTRY_COMPARE(regionStyleToJson(storedStyle()).value(key), wanted.value(key));
        // And from a fresh read of the library, not just the snapshot.
        const QString id = m_editor->templateId();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(m_libraries))));
        QCOMPARE(regionStyleToJson(m_templates->templates().value(QUuid::fromString(id)).regions[0].style).value(key),
                 wanted.value(key));
    }

    // A nested property changes only the keys it names.
    void aShadowChangeKeepsTheRestOfTheShadow()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'shadow': {'opacity': 0.3}}"));
        m_editor->flush();
        QCOMPARE(storedStyle().shadow.opacity, 0.3);
        QCOMPARE(storedStyle().shadow.blur, builtInLyricsTemplate().regions[0].style.shadow.blur);
        QVERIFY(storedStyle().shadow.enabled);
    }

    // Copy Style takes a box's look but not its position (#390). Paste Style applies that look to
    // another box, in this template or another one, and that box stays where it was.
    void aCopiedStyleIsPastedOntoAnotherBoxWhichKeepsItsFrame()
    {
        QVERIFY(!m_editor->hasCopiedStyle());
        m_editor->create("Band", "stage");
        m_editor->selectRegion("current");
        m_editor->setStyle(map("{'color': '#ffcc00', 'italic': true, 'fill': {'enabled': true}}"));
        const QVariantMap copied = m_editor->style();
        QSignalSpy clipboard(m_editor.get(), &TemplateEditor::styleClipboardChanged);
        m_editor->copyStyle();
        QVERIFY(m_editor->hasCopiedStyle());
        QCOMPARE(clipboard.count(), 1);

        const QString other = m_editor->create("Choir", "stage");
        m_editor->selectRegion("next");
        const QVariantMap frame = m_editor->style().value("frame").toMap();
        m_editor->pasteStyle();
        QVariantMap pasted = m_editor->style();
        QCOMPARE(pasted.value("frame").toMap(), frame);
        pasted.remove("frame");
        QVariantMap wanted = copied;
        wanted.remove("frame");
        QCOMPARE(pasted, wanted);
        QVERIFY(m_editor->flush());
        QCOMPARE(m_templates->templates().value(QUuid::fromString(other)).region("next")->style.color,
                 QStringLiteral("#ffcc00"));
    }

    // A built-in template's look can be copied, but nothing can be pasted onto a built-in template.
    void aBuiltInsStyleCopiesButTakesNoPaste()
    {
        m_editor->copyStyle();   // the built-in Lyrics is selected
        QVERIFY(m_editor->hasCopiedStyle());
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        m_editor->pasteStyle();
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffffff"));

        m_editor->copyStyle();
        m_editor->select(idText(builtInLyricsTemplateId()));
        m_editor->pasteStyle();
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffffff"));
    }

    // A passage is styled text and never shows markers (#600) or scrolls (#599). A style pasted onto its box can still
    // contain both settings. The preview then draws the box as the outputs do.
    void aPassageBoxShowsNoListInThePreview()
    {
        m_editor->create("Ours");
        QVERIFY(m_editor->plainTextBox());
        m_editor->setStyle(map("{'list': 'number'}"));
        QCOMPARE(m_editor->preview().regions.value("main").style.list, TextList::Number);
        m_editor->copyStyle();

        m_editor->setStyle(map("{'scroll': {'direction': 'left'}}"));
        QVERIFY(m_editor->preview().regions.value("main").style.scroll.enabled());
        m_editor->copyStyle();

        m_editor->create("Readings", "scripture");
        QVERIFY(!m_editor->plainTextBox());
        m_editor->pasteStyle();
        QCOMPARE(m_editor->style().value("list").toString(), QStringLiteral("number"));
        QCOMPARE(m_editor->preview().regions.value("main").style.list, TextList::None);
        QVERIFY(!m_editor->preview().regions.value("main").style.scroll.enabled());
        const QString added = m_editor->addRegion("fixed_text");
        QVERIFY(m_editor->plainTextBox());
        m_editor->setStyle(map("{'list': 'bullet'}"));
        QCOMPARE(m_editor->preview().regions.value(added).style.list, TextList::Bullet);
    }

    // The text size control. A fixed size keeps minSize equal to maxSize, and shrink to fit keeps
    // minSize no larger than maxSize.
    void theTextSizeMovesTheSmallestSizeWithIt()
    {
        m_editor->create("Ours");   // the built-in shrinks from 0.085 to 0.035
        m_editor->setTextSize(0.03, false);
        QCOMPARE(m_editor->style().value("maxSize").toDouble(), 0.03);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.03);
        m_editor->setTextSize(0.1, false);
        QCOMPARE(m_editor->style().value("maxSize").toDouble(), 0.1);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.03);
        m_editor->setTextSize(0.12, true);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.12);
    }

    // The inspector's Scaling control reads this (#402). Text on a stage never grows, even if a pasted style
    // sets growToFit.
    void theScalingIsNamedForTheInspector()
    {
        m_editor->create("Ours");
        QCOMPARE(m_editor->scaling(), QStringLiteral("shrink"));
        m_editor->setTextScaling("fixed");
        QCOMPARE(m_editor->scaling(), QStringLiteral("fixed"));
        m_editor->setTextScaling("fill");
        QCOMPARE(m_editor->scaling(), QStringLiteral("fill"));

        m_editor->create("Band", "stage");
        m_editor->setStyle(map("{'growToFit': true, 'maxSize': 0.05, 'minSize': 0.02}"));
        QCOMPARE(m_editor->scaling(), QStringLiteral("shrink"));
        m_editor->setStyle(map("{'minSize': 0.05}"));
        QCOMPARE(m_editor->scaling(), QStringLiteral("fixed"));
    }

    void choosingAScalingSetsTheSmallestSizeAndGrowth()
    {
        m_editor->create("Ours");
        m_editor->setTextScaling("fixed");
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.085);
        m_editor->setTextScaling("shrink");
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.035);
        m_editor->setStyle(map("{'maxSize': 0.02, 'minSize': 0.02}"));
        m_editor->setTextScaling("shrink");
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.015);
        QVERIFY(m_editor->flush());
        QCOMPARE(storedStyle().minSize, 0.015);

        // Text that grows can still shrink (#402). Each choice is one undo step.
        m_editor->setTextScaling("fixed");
        m_editor->setTextScaling("fill");
        QCOMPARE(m_editor->style().value("growToFit").toBool(), true);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.015);
        QVERIFY(m_editor->flush());
        QVERIFY(storedStyle().growToFit);
        m_editor->setTextScaling("shrink");
        QCOMPARE(m_editor->style().value("growToFit").toBool(), false);
        m_editor->undo();
        QCOMPARE(m_editor->style().value("growToFit").toBool(), true);
        m_editor->undo();
        QCOMPARE(m_editor->style().value("growToFit").toBool(), false);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.02);
        const QVariantMap before = m_editor->style();
        m_editor->setTextScaling("stretch");   // no such choice
        QCOMPARE(m_editor->style(), before);
    }

    // Box align puts a box against the safe area, or centers it. A stage template uses Default's
    // safe area, and its boxes already sit at that safe area's edges.
    void boxAlignPutsTheBoxAgainstTheSafeArea_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("edge");
        QTest::addColumn<QRectF>("frame");
        const QRectF start(0.2, 0.2, 0.4, 0.3);
        QTest::newRow("left") << "lyrics" << "left" << QRectF(0.06, 0.2, 0.4, 0.3);
        QTest::newRow("right") << "lyrics" << "right" << QRectF(0.54, 0.2, 0.4, 0.3);
        QTest::newRow("centerH") << "lyrics" << "centerH" << QRectF(0.3, 0.2, 0.4, 0.3);
        QTest::newRow("top") << "lyrics" << "top" << QRectF(0.2, 0.08, 0.4, 0.3);
        QTest::newRow("bottom") << "lyrics" << "bottom" << QRectF(0.2, 0.62, 0.4, 0.3);
        QTest::newRow("centerV") << "lyrics" << "centerV" << QRectF(0.2, 0.35, 0.4, 0.3);
        QTest::newRow("stage left") << "stage" << "left" << QRectF(0.0169, 0.2, 0.4, 0.3);   // 0.016875, rounded
        QTest::newRow("stage bottom") << "stage" << "bottom" << QRectF(0.2, 0.67, 0.4, 0.3);
        QTest::newRow("unknown") << "lyrics" << "middle" << start;
    }

    void boxAlignPutsTheBoxAgainstTheSafeArea()
    {
        QFETCH(QString, kind);
        QFETCH(QString, edge);
        QFETCH(QRectF, frame);
        m_editor->create("Ours", kind);
        m_editor->setStyle(map("{'frame': {'x': 0.2, 'y': 0.2, 'w': 0.4, 'h': 0.3}}"));
        m_editor->alignFrame(edge);
        const QVariantMap f = m_editor->style().value("frame").toMap();
        QCOMPARE(QRectF(f.value("x").toDouble(), f.value("y").toDouble(), f.value("w").toDouble(), f.value("h").toDouble()),
                 frame);
    }

    void anInvalidValueIsRefusedAndReported()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': 'red', 'weight': 700}"));
        QCOMPARE(m_editor->warnings().size(), 1);
        QVERIFY(m_editor->warnings().first().contains("color"));
        QCOMPARE(m_editor->style().value("weight").toInt(), 600);   // nothing of a refused change applies
        m_editor->setStyle(map("{'minSize': 0.2}"));   // above maxSize
        QVERIFY(m_editor->warnings().first().contains("minSize"));
        m_editor->setStyle(map("{'frame': {'x': 0.5, 'w': 0.8}}"));   // off the output
        QVERIFY(m_editor->warnings().first().contains("frame"));
        m_editor->flush();
        QCOMPARE(storedStyle(), builtInLyricsTemplate().regions[0].style);
        m_editor->setStyle(map("{'weight': 700}"));   // a good change clears them
        QVERIFY(m_editor->warnings().isEmpty());
    }

    void theSafeAreaPersists()
    {
        m_editor->create("Ours");
        m_editor->setSafeArea(0.1, 0.05);
        QCOMPARE(m_editor->safeAreaX(), 0.1);
        m_editor->flush();
        QCOMPARE(stored().safeAreaX, 0.1);
        QCOMPARE(stored().safeAreaY, 0.05);
        m_editor->setSafeArea(0.5, 0.05);   // past the middle: refused
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->safeAreaX(), 0.1);
    }

    // #96: each layer's transition, set apart, cut by default.
    void eachLayersTransitionPersists()
    {
        m_editor->create("Ours");
        QCOMPARE(m_editor->transitions()["content"].toMap()["kind"].toString(), QStringLiteral("cut"));
        QCOMPARE(m_editor->transitions()["background"].toMap()["kind"].toString(), QStringLiteral("cut"));
        m_editor->setTransition("content", {{"kind", "fade"}});
        m_editor->setTransition("content", {{"ms", 450}});   // keeps the kind
        m_editor->setTransition("background", {{"ms", 600}});
        QVERIFY(m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->transitions()["content"].toMap(), (QVariantMap{{"kind", "fade"}, {"ms", 450}}));
        QCOMPARE(m_editor->preview().transition, (Transition{TransitionKind::Fade, 450}));
        m_editor->flush();
        QCOMPARE(stored().transitions.content, (Transition{TransitionKind::Fade, 450}));
        QCOMPARE(stored().transitions.background, (Transition{TransitionKind::Cut, 600}));
    }

    void anInvalidTransitionIsRefused()
    {
        m_editor->create("Ours");
        const Transitions before = stored().transitions;
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setTransition("content", {{"kind", "fade"}, {"ms", 20'000}});
        QVERIFY(m_editor->warnings().first().contains("ms"));
        m_editor->setTransition("content", {{"kind", "wipe"}});   // not a kind this version has
        QCOMPARE(m_editor->warnings().size(), 1);
        QCOMPARE(changed.count(), 2);                       // each snaps its control back
        m_editor->flush();
        QCOMPARE(stored().transitions, before);
    }

    void draggingTheFrameUpdatesFractionsClampedToTheScreen()
    {
        m_editor->create("Ours");
        const QRectF start = builtInLyricsTemplate().regions[0].style.frame;   // 0.06, 0.08, 0.88, 0.84
        m_editor->dragFrame(start, int(Qt::RightEdge | Qt::BottomEdge), -0.44, -0.42);
        QVERIFY(qAbs(m_editor->style()["frame"].toMap()["w"].toDouble() - 0.44) < 1e-9);
        m_editor->dragFrame(start, int(Qt::RightEdge | Qt::BottomEdge), -0.44, -0.42);   // the same drag, not added up
        const QRectF half(0.06, 0.08, 0.44, 0.42);
        m_editor->dragFrame(half, kAllEdges, 2, 2);   // far past the corner
        m_editor->flush();
        const QRectF f = storedStyle().frame;
        QVERIFY2(qAbs(f.right() - 1) < 1e-9 && qAbs(f.bottom() - 1) < 1e-9 && qAbs(f.width() - 0.44) < 1e-9,
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(f.x()).arg(f.y()).arg(f.width()).arg(f.height())));
    }

    // The canvas previews a drag without editing the template, then commits the same frame once (#200).
    void aDragPreviewSnapsToTheCentreAndChangesNothing()
    {
        m_editor->create("Ours");
        const QRectF start(0.1, 0.1, 0.4, 0.3);   // centre (0.3, 0.25)
        m_editor->dragFrame(start, kAllEdges, 0, 0);
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);

        // 0.003 short of centre on x and y: inside a 0.005 threshold, so it lands on 0.5.
        const QVariantMap snapped = m_editor->previewDragFrame(start, kAllEdges, 0.197, 0.247, true, 0.005, 0.005);
        QCOMPARE(snapped["frame"].toRectF(), QRectF(0.3, 0.35, 0.4, 0.3));
        QVERIFY(snapped["snapX"].toBool() && snapped["snapY"].toBool());
        const QVariantMap free = m_editor->previewDragFrame(start, kAllEdges, 0.197, 0.247, false, 0.005, 0.005);
        QVERIFY(qAbs(free["frame"].toRectF().x() - 0.297) < 1e-9);
        QVERIFY(!free["snapX"].toBool());
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_editor->style()["frame"].toMap()["x"].toDouble(), 0.1);

        m_editor->dragFrame(start, kAllEdges, 0.197, 0.247, true, 0.005, 0.005);
        QCOMPARE(changed.count(), 1);
        m_editor->flush();
        QCOMPARE(storedStyle().frame, QRectF(0.3, 0.35, 0.4, 0.3));
    }

    // With the aspect ratio locked, a canvas resize and the size fields keep the box's aspect ratio (#400).
    void aLockedResizeKeepsTheBoxsShape()
    {
        m_editor->create("Ours");
        const QRectF start(0.2, 0.2, 0.4, 0.2);
        m_editor->setStyle({{"frame", QVariantMap{{"x", 0.2}, {"y", 0.2}, {"w", 0.4}, {"h", 0.2}}}});
        const int corner = int(Qt::RightEdge | Qt::BottomEdge);
        QCOMPARE(m_editor->previewDragFrame(start, corner, 0.1, 0.02, true, -1, -1, true)["frame"].toRectF(),
                 QRectF(0.2, 0.2, 0.5, 0.25));
        m_editor->dragFrame(start, corner, 0.1, 0.02, true, -1, -1, true);
        QCOMPARE(m_editor->style()["frame"].toMap()["h"].toDouble(), 0.25);

        m_editor->resizeFrame(Qt::Vertical, 0.3, true);
        QCOMPARE(m_editor->style()["frame"].toMap()["w"].toDouble(), 0.6);
        m_editor->resizeFrame(Qt::Horizontal, 0.4, false);
        m_editor->flush();
        QCOMPARE(storedStyle().frame, QRectF(0.2, 0.2, 0.4, 0.3));
    }

    // Turning a box upright moves a frame that sticks out back onto the output, as one undo step (#401).
    void turningABoxUprightBringsItBackOntoTheOutput()
    {
        m_editor->create("Ours");
        m_editor->setStyle({{"rotation", 90}, {"frame", QVariantMap{{"x", -0.2}, {"y", 0.4}, {"w", 0.5}, {"h", 0.1}}}});
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        m_editor->flush();
        QCOMPARE(storedStyle().frame, QRectF(-0.2, 0.4, 0.5, 0.1));

        m_editor->setStyle({{"rotation", 0}});
        QVERIFY2(m_editor->warnings().isEmpty(), qPrintable(m_editor->warnings().join('\n')));
        m_editor->flush();
        QCOMPARE(storedStyle().rotation, 0.0);
        QCOMPARE(storedStyle().frame, QRectF(0, 0.4, 0.5, 0.1));
        m_editor->undo();
        m_editor->flush();
        QCOMPARE(storedStyle().rotation, 90.0);
        QCOMPARE(storedStyle().frame, QRectF(-0.2, 0.4, 0.5, 0.1));

        // A frame that isn't allowed for an upright box is still refused.
        m_editor->setStyle({{"rotation", 0}});
        m_editor->setStyle({{"frame", QVariantMap{{"x", -0.1}}}});
        QVERIFY(!m_editor->warnings().isEmpty());
        QCOMPARE(m_editor->style()["frame"].toMap()["x"].toDouble(), 0.0);
    }

    // Every way to place a box uses the template's own rotation and the aspect ratio the view set (#401).
    void aTurnedBoxIsPlacedByItsCenter()
    {
        m_editor->create("Ours");
        m_editor->setOutputAspect(4.0 / 3.0);
        const QRectF start(0.3, 0.4, 0.4, 0.2);
        m_editor->setStyle({{"rotation", 90}, {"frame", QVariantMap{{"x", 0.3}, {"y", 0.4}, {"w", 0.4}, {"h", 0.2}}}});
        const auto stored = [this] {
            m_editor->flush();
            return storedStyle().frame;
        };
        m_editor->resizeFrame(Qt::Horizontal, 0.5, false);
        QCOMPARE(stored(), QRectF(0.25, 0.4, 0.5, 0.2));

        const QRectF preview = m_editor->previewDragFrame(start, int(Qt::TopEdge), 0.09, 0)["frame"].toRectF();
        QCOMPARE(preview.size(), QSizeF(0.4, 0.32));
        m_editor->dragFrame(start, int(Qt::TopEdge), 0.09, 0);
        QCOMPARE(stored(), preview);

        // At 90 degrees on 4:3, a box 0.32 high is drawn 0.24 of the width.
        m_editor->alignFrame("left");
        QVERIFY(qAbs(stored().center().x() - 0.24 / 2 - m_editor->safeAreaX()) < 1e-4);
    }

    // Turning on the credit line shortens the lyrics box to make room. On a turned box, that would change
    // another side of the box as drawn, so the box stays as it is (#401).
    void theCreditLineLeavesATurnedLyricsBoxAlone()
    {
        m_editor->create("Ours");
        m_editor->setStyle({{"rotation", 90}});
        const QRectF before = m_editor->regions()[0].toMap().value("style").value<RegionStyle>().frame;
        QVERIFY(before.bottom() > 0.88);   // into the credit's strip, if the box were upright
        m_editor->setCreditSlides("first");
        m_editor->flush();
        QVERIFY(stored().region("credit"));
        QCOMPARE(stored().region("main")->style.frame, before);
    }

    // Until a view sets the aspect ratio, a turned box isn't moved, and the log says why (#401).
    void aTurnedBoxWaitsForTheOutputsShape()
    {
        m_editor->create("Ours");
        m_editor->setStyle({{"rotation", 90}, {"frame", QVariantMap{{"x", 0.3}, {"y", 0.4}, {"w", 0.4}, {"h", 0.2}}}});
        const QVariant before = m_editor->style()["frame"];
        const QRegularExpression why("outputAspect");
        QTest::ignoreMessage(QtWarningMsg, why);
        QVERIFY(m_editor->previewDragFrame(QRectF(0.3, 0.4, 0.4, 0.2), kAllEdges, 0.1, 0).isEmpty());
        QTest::ignoreMessage(QtWarningMsg, why);
        m_editor->alignFrame("left");
        QCOMPARE(m_editor->style()["frame"], before);
    }

    // Paste Style copies how a box looks, but not its position, rotation or flips (#401).
    void pasteStyleLeavesTheRotationAndFlips()
    {
        m_editor->create("Source");
        m_editor->setStyle({{"rotation", 90}, {"flipH", true}, {"flipV", true}, {"color", "#ffcc00"}});
        m_editor->copyStyle();
        m_editor->create("Target");
        m_editor->setStyle({{"rotation", -10}});
        m_editor->pasteStyle();
        m_editor->flush();
        QCOMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
        QCOMPARE(storedStyle().rotation, -10.0);
        QVERIFY(!storedStyle().flipH && !storedStyle().flipV);
    }

    void aBuiltInCantBeResized()
    {
        m_editor->select(idText(builtInLyricsTemplateId()));
        const QVariant before = m_editor->style()["frame"];
        m_editor->resizeFrame(Qt::Horizontal, 0.3, true);
        QCOMPARE(m_editor->style()["frame"], before);
    }

    // Nothing to drag on a built-in, so no preview either.
    void aBuiltInHasNoDragPreview()
    {
        m_editor->select(idText(builtInLyricsTemplateId()));
        QVERIFY(m_editor->builtIn());
        QVERIFY(m_editor->previewDragFrame(QRectF(0.1, 0.1, 0.4, 0.3), kAllEdges, 0.1, 0, true, 0.005, 0.005).isEmpty());
    }

    // A slider or a drag changes the style many times a second; the library isn't written each time.
    void quickEditsSaveTogether()
    {
        m_editor->create("Ours");
        QSignalSpy saved(m_templates, &TemplateLibrary::templatesChanged);
        for (int i = 1; i <= 30; ++i)
            m_editor->setStyle({{"lineHeight", 1 + i / 100.0}});
        QCOMPARE(saved.count(), 0);
        QTRY_COMPARE(storedStyle().lineHeight, 1.3);
        QCOMPARE(saved.count(), 1);
    }

    void thePreviewShowsTheSampleTextAtOnce()
    {
        m_editor->create("Ours");
        const Content before = m_editor->preview();
        QCOMPARE(before.regions.value("main").text, m_editor->sampleText());
        QVERIFY(!m_editor->sampleText().isEmpty());
        m_editor->setSampleText("A long line that should shrink to fit the frame of the lyrics region");
        m_editor->setStyle(map("{'color': '#00ff00'}"));
        const ContentRegion main = m_editor->preview().regions.value("main");
        QCOMPARE(main.text, QStringLiteral("A long line that should shrink to fit the frame of the lyrics region"));
        QCOMPARE(main.style.color, QStringLiteral("#00ff00"));   // before it's saved
    }

    void editsReachWhatsLive()
    {
        const QString id = m_editor->create("Ours");
        QVERIFY(m_songs->createFromPaste("Grace", "Verse 1\nAmazing grace\n"));
        Song song = *m_songs->loadSong(QUuid::fromString(m_songs->selectedId()));
        song.defaultTemplate = QUuid::fromString(id);
        QVERIFY(m_songs->saveSong(song).ok);
        QVERIFY(m_songs->goLive(0));
        m_editor->setStyle(map("{'color': '#ffcc00', 'frame': {'y': 0.6, 'h': 0.3}}"));
        QTRY_COMPARE(m_live->content().regions.value("main").style.color, QStringLiteral("#ffcc00"));
        QCOMPARE(m_live->content().regions.value("main").style.frame.y(), 0.6);
    }

    // Another library has none of this one's templates. An edit not yet saved when it
    // switched is dropped, never written into the other library.
    void aLibrarySwitchGoesBackToTheBuiltIn()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_songs->openLibrary(m_dir.filePath("other")));
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
        QCOMPARE(names(m_templates->entries()), QStringList{"Lyrics"});
        QTest::qWait(300);
        m_editor->flush();
        QCOMPARE(m_templates->templates().size(), builtInTemplates().size());
    }

    // Deleted elsewhere (another editor window, a later import): the editor lets it go.
    void aTemplateRemovedElsewhereIsLetGo()
    {
        const QString id = m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_templates->remove(QUuid::fromString(id)).ok);
        QCOMPARE(m_editor->templateId(), idText(builtInLyricsTemplateId()));
        m_editor->flush();
        QVERIFY(!m_templates->templates().contains(QUuid::fromString(id)));
    }

    // Theme mode's list opens on the selected template's kind and keeps the others closed (#554).
    void selectingATemplateOpensItsKind()
    {
        QCOMPARE(m_editor->openKinds(), QStringList{"lyrics"});
        const QString band = m_editor->create("Band", "stage");
        QCOMPARE(m_editor->openKinds(), (QStringList{"lyrics", "stage"}));

        m_editor->select(idText(builtInTitleTemplateId()));
        QVERIFY(m_editor->openKinds().contains("title"));
        m_editor->setKindOpen("stage", false);
        m_editor->select(band);
        QVERIFY(m_editor->openKinds().contains("stage"));
        m_editor->setKindOpen("stage", false);
        QVERIFY(!m_editor->duplicate().isEmpty());
        QVERIFY(m_editor->openKinds().contains("stage"));
    }

    void aKindOpensAndClosesByHand()
    {
        QSignalSpy changed(m_editor.get(), &TemplateEditor::openKindsChanged);
        m_editor->setKindOpen("scripture", true);
        QCOMPARE(m_editor->openKinds(), (QStringList{"lyrics", "scripture"}));
        m_editor->setKindOpen("scripture", true);   // already open
        QCOMPARE(changed.count(), 1);
        m_editor->setKindOpen("lyrics", false);
        QCOMPARE(m_editor->openKinds(), QStringList{"scripture"});
        QCOMPARE(changed.count(), 2);
        m_editor->setKindOpen("lyrics", false);     // already closed
        m_editor->setKindOpen("banner", true);      // not a kind
        QCOMPARE(changed.count(), 2);
        QCOMPARE(m_editor->openKinds(), QStringList{"scripture"});
    }

    // Working on the template doesn't open a kind the user closed.
    void aKindClosedByHandStaysClosed()
    {
        m_editor->create("Ours");
        m_editor->setKindOpen("lyrics", false);
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        m_editor->rename("Renamed");
        QCOMPARE(m_editor->openKinds(), QStringList());
        m_editor->undo();
        m_editor->redo();
        QCOMPARE(m_editor->openKinds(), QStringList());
        m_templates->reload();
        QCOMPARE(m_editor->openKinds(), QStringList());
    }

    // The template the editor falls back to is in view. This holds whether the editor's own template
    // was deleted or belonged to another library.
    void fallingBackToTheBuiltInOpensItsKind()
    {
        m_editor->create("Band", "stage");
        m_editor->setKindOpen("stage", false);
        QVERIFY(m_editor->remove());
        QVERIFY(m_editor->openKinds().contains("stage"));

        m_editor->create("Welcome", "title");
        m_editor->setKindOpen("title", false);
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QCOMPARE(m_editor->templateId(), idText(builtInTitleTemplateId()));
        QVERIFY(m_editor->openKinds().contains("title"));
    }

    // Saved elsewhere while an edit here is pending: the edit isn't lost.
    void anotherTemplateSavedMeanwhileKeepsThePendingEdit()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        Template other = builtInLyricsTemplate();
        other.id = QUuid();
        other.name = "Other";
        QVERIFY(m_templates->save(other).ok);
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
        m_editor->flush();
        QCOMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
    }

    // #122 review (1): another program holding the library's write lock doesn't hold up the
    // GUI; the edit stays and saves once the library is free.
    void aBusyLibraryKeepsTheEditAndSavesItLater()
    {
        m_editor->create("Ours");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            m_editor->setStyle(map("{'color': '#ffcc00'}"));
            QElapsedTimer t;
            t.start();
            m_editor->flush();
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_editor->error().contains("in use"), qPrintable(m_editor->error()));
            QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
            QCOMPARE(storedStyle().color, QStringLiteral("#ffffff"));
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
        QVERIFY(m_editor->error().isEmpty());
    }

    // #351. Before a restore closes the library, the editor saves the edit it holds, or names
    // the template while the busy library won't take it. Closing would drop it, and the backup
    // made before the restore would miss it.
    void aHeldEditIsSavedBeforeTheLibraryCloses()
    {
        m_editor->create("Ours");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            m_editor->setStyle(map("{'color': '#ffcc00'}"));
            QCOMPARE(m_songs->saveHeldEdits(), QStringList{"Ours"});
            QVERIFY(other.releaseLock());
        }
        QCOMPARE(m_songs->saveHeldEdits(), QStringList());
        QCOMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
    }

    // #351. A restore closes the library and opens it again. Theme keeps the operator's template
    // meanwhile, and shows it as the restored library has it.
    void theTemplateStaysOpenThroughARestore()
    {
        m_editor->create("Ours");
        const QString id = m_editor->templateId();
        const QString folder = m_songs->library()->folder();
        m_songs->closeLibrary();
        QCOMPARE(m_editor->templateId(), id);
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_editor->templateId(), id);
        QVERIFY(!m_editor->builtIn());
    }

    // #161: adding, removing and re-sourcing boxes doesn't wait on a busy library either.
    void aBusyLibraryKeepsBoxEditsAndSavesThemLater()
    {
        m_editor->create("Band", "stage");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QElapsedTimer t;
            t.start();
            m_editor->addRegion("notes");
            m_editor->selectRegion("title");
            m_editor->removeRegion();
            m_editor->selectRegion("next");
            m_editor->setRegionSource("message");
            m_editor->flush();
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY2(m_editor->error().contains("in use"), qPrintable(m_editor->error()));
            QVERIFY(stored().region("title"));
            QVERIFY(other.releaseLock());
        }
        QTRY_VERIFY(!stored().region("title"));
        QVERIFY(stored().region("notes"));
        QCOMPARE(stored().region("next")->source, RegionSource::Message);
        QVERIFY(m_editor->error().isEmpty());
    }

    // #122 second review (1): at quit the outputs are closing anyway, so the editor's last
    // save waits out another program's lock rather than losing the edit.
    void quittingWaitsForABusyLibraryToSaveTheLastEdit()
    {
        m_editor->create("Ours");
        const QString folder = m_songs->library()->folder();
        std::atomic<bool> tried = false;
        std::atomic<bool> locked = false;
        // Another program on its own thread: the GUI thread is blocked in the save meanwhile.
        std::thread other([&] {
            OtherProgram program(folder);
            locked = program.holdWriteLock();
            tried = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            program.releaseLock();
        });
        QTRY_VERIFY(tried);
        if (!locked) {
            other.join();   // a std::thread left joinable at return would abort the whole test program
            QFAIL("the other program couldn't take the write lock");
        }
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        const QString id = m_editor->templateId();
        m_editor.reset();
        other.join();
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).regions[0].style.color, QStringLiteral("#ffcc00"));
    }

    void anEditThatCantBeSavedAtQuitIsLogged()
    {
        m_editor->create("Ours");
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Ours.*not saved"));
        m_editor.reset();
    }

    // #122 second review (2): a name given while the library is busy is saved with the retry.
    void aRenameWhileBusyIsSavedLater()
    {
        m_editor->create("Ours");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            m_editor->setStyle(map("{'color': '#ffcc00'}"));
            m_editor->rename("Christmas");
            QCOMPARE(m_editor->name(), QStringLiteral("Christmas"));
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(stored().name, QStringLiteral("Christmas"));
        QCOMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
    }

    // #122 second review (3): another library with the same template (a copy of this one)
    // doesn't get the edit that was pending here.
    void aPendingEditDoesntLandInAnotherLibrary()
    {
        const QString id = m_editor->create("Ours");
        const QString copy = m_dir.filePath("copy");
        QVERIFY(QDir().mkpath(copy));
        QSqlQuery vacuum(m_songs->library()->database());
        QVERIFY2(vacuum.exec(QStringLiteral("VACUUM INTO '%1'").arg(copy + "/library.sqlite")), qPrintable(vacuum.lastError().text()));
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_songs->openLibrary(copy));
        QCOMPARE(m_editor->templateId(), id);   // the copy has it too
        m_editor->flush();
        QCOMPARE(stored().regions[0].style.color, QStringLiteral("#ffffff"));
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffffff"));
    }

    // #122 review (2): an edit that couldn't be saved isn't dropped by moving to another template.
    void aFailedSaveKeepsTheTemplateSelected()
    {
        const QString ours = m_editor->create("Ours");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            m_editor->setStyle(map("{'color': '#ffcc00'}"));
            m_editor->select(idText(builtInLyricsTemplateId()));
            QCOMPARE(m_editor->templateId(), ours);
            QVERIFY(!m_editor->error().isEmpty());
            QVERIFY(m_editor->create("Another").isEmpty());
            QVERIFY(m_editor->duplicate().isEmpty());
            QCOMPARE(m_editor->templateId(), ours);
            QVERIFY(!m_editor->error().isEmpty());
            QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
        QCOMPARE(m_templates->templates().size(), builtInTemplates().size() + 1);
    }

    // #122 review (3): a refused name leaves the style edits made before it.
    void aRefusedRenameKeepsTheStyleEdits()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        m_editor->rename(QString(templatelimits::kTextLength + 1, 'x'));
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->name(), QStringLiteral("Ours"));
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
        QCOMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
    }

    // A control showing a refused value goes back to the template's.
    void aRefusedValueSnapsTheControlBack()
    {
        m_editor->create("Ours");
        QSignalSpy changed(m_editor.get(), &TemplateEditor::templateChanged);
        m_editor->setStyle(map("{'maxSize': 2}"));
        QCOMPARE(changed.count(), 1);
    }

    // Style edits don't rebuild the list (which would reset its scroll mid-drag).
    void theListChangesOnlyWhenItsNamesDo()
    {
        m_editor->create("Ours");
        QSignalSpy entries(m_templates, &TemplateLibrary::entriesChanged);
        for (int i = 1; i <= 5; ++i) {
            m_editor->setStyle({{"lineHeight", 1 + i / 10.0}});
            m_editor->flush();
        }
        QCOMPARE(entries.count(), 0);
        m_editor->rename("Christmas");
        QCOMPARE(entries.count(), 1);
    }

    // Edit > Undo reverts a style edit and saves the template, and Redo reapplies it (#404).
    void aStyleEditIsUndoneAndRedone()
    {
        m_editor->create("Ours");
        QVERIFY(!m_editor->canUndo());
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        QVERIFY(m_editor->canUndo());
        m_editor->undo();
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffffff"));
        QVERIFY(m_editor->flush());
        QCOMPARE(storedStyle().color, QStringLiteral("#ffffff"));
        QVERIFY(!m_editor->canUndo());
        QVERIFY(m_editor->canRedo());
        m_editor->redo();
        QVERIFY(m_editor->flush());
        QCOMPARE(storedStyle().color, QStringLiteral("#ffcc00"));
        QVERIFY(!m_editor->canRedo());
    }

    // Dragging a slider, or dragging a frame and then nudging it, makes one step.
    void editsThatKeepComingAreOneStep()
    {
        m_editor->create("Ours");
        const QRectF start = storedStyle().frame;
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        for (double h : {1.1, 1.2, 1.3})
            m_editor->setStyle({{"lineHeight", h}});
        for (double dx : {0.01, 0.02})
            m_editor->dragFrame(start, kAllEdges, dx, 0, false);
        m_editor->resizeFrame(Qt::Horizontal, 0.5, false);
        m_editor->undo();
        QCOMPARE(m_editor->style().value("frame").toMap().value("x").toDouble(), start.x());
        QCOMPARE(m_editor->style().value("frame").toMap().value("w").toDouble(), start.width());
        QCOMPARE(m_editor->style().value("lineHeight").toDouble(), 1.3);
        m_editor->undo();
        QCOMPARE(m_editor->style().value("lineHeight").toDouble(), builtInLyricsTemplate().regions[0].style.lineHeight);
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
    }

    // Undo reverts adding, naming, moving and removing boxes, and selects the box each edit changed.
    void boxEditsAreUndone()
    {
        m_editor->create("Band", "stage");
        const QStringList ids = regionIds(*m_editor);
        m_editor->addRegion("fixed_text");
        m_editor->renameRegion("Count-in");
        m_editor->moveRegion(-1);
        m_editor->selectRegion(ids.first());
        m_editor->removeRegion();
        QVERIFY(m_editor->flush());
        QVERIFY(!regionIds(*m_editor).contains(ids.first()));

        m_editor->undo();
        QCOMPARE(m_editor->regionId(), ids.first());
        QVERIFY(regionIds(*m_editor).contains(ids.first()));
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor).last(), QStringLiteral("fixed_text"));
        m_editor->undo();
        QCOMPARE(m_editor->regionName(), QStringLiteral("Fixed text"));
        m_editor->undo();
        QCOMPARE(regionIds(*m_editor), ids);
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().regions.size(), ids.size());
        QVERIFY(!m_editor->canUndo());
    }

    void renamingTheTemplateIsUndone()
    {
        m_editor->create("Ours");
        m_editor->rename("Christmas");
        QSignalSpy named(m_editor.get(), &TemplateEditor::nameChanged);
        m_editor->undo();
        QCOMPARE(m_editor->name(), QStringLiteral("Ours"));
        QVERIFY(named.count() > 0);   // the name field shows it
        QVERIFY(m_editor->flush());
        QCOMPARE(stored().name, QStringLiteral("Ours"));
    }

    void anotherTemplateStartsItsOwnHistory()
    {
        const QString ours = m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        m_editor->create("Another");
        QVERIFY(!m_editor->canUndo());
        m_editor->select(ours);
        QVERIFY(!m_editor->canUndo());
        m_editor->select(idText(builtInLyricsTemplateId()));
        QVERIFY(!m_editor->canUndo());
    }

    // If another window's editor or a song's template change saves the template, undo would
    // overwrite that save, so the editor resets its history. The editor finds a save by another
    // program when undo rereads the library.
    void aChangeFromOutsideClearsTheHistory()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        QVERIFY(m_editor->canUndo());
        Template outside = stored();
        outside.regions[0].style.lineHeight = 1.5;
        QVERIFY(m_templates->save(outside).ok);
        QVERIFY(!m_editor->canUndo());
        QCOMPARE(m_editor->style().value("lineHeight").toDouble(), 1.5);

        m_editor->setStyle(map("{'color': '#00ff00'}"));
        QVERIFY(m_editor->flush());
        outside = stored();
        outside.regions[0].style.lineHeight = 1.7;
        QVERIFY(TemplateStore(*m_songs->library()).save(outside).ok);   // the editor isn't told
        m_editor->undo();
        QVERIFY(!m_editor->canUndo());
        QVERIFY2(m_editor->error().contains("changed outside"), qPrintable(m_editor->error()));
        QCOMPARE(m_editor->style().value("lineHeight").toDouble(), 1.7);
        QCOMPARE(storedStyle().color, QStringLiteral("#00ff00"));
    }

    // When the library refuses a save, the editor shows the library's copy and resets the history
    // to it. Undo never goes back past what the library holds.
    void aRefusedSaveStartsTheHistoryAgain()
    {
        m_editor->create("Ours");
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        QSqlQuery q(m_songs->library()->database());
        QVERIFY2(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON template BEGIN SELECT RAISE(ABORT, 'refused'); END"),
                 qPrintable(q.lastError().text()));
        m_editor->setStyle(map("{'lineHeight': 1.5}"));
        QVERIFY(!m_editor->flush());
        QVERIFY(!m_editor->error().isEmpty());
        QCOMPARE(m_editor->style().value("lineHeight").toDouble(), builtInLyricsTemplate().regions[0].style.lineHeight);
        QCOMPARE(m_editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
        QVERIFY(!m_editor->canUndo());
    }

    // If another program removes the template, undo leaves it removed instead of writing it back.
    void aTemplateRemovedOutsideIsntWrittenBack()
    {
        const QUuid id = QUuid::fromString(m_editor->create("Ours"));
        m_editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(m_editor->flush());
        QVERIFY(TemplateStore(*m_songs->library()).remove(id).ok);   // the editor isn't told
        m_editor->undo();
        QVERIFY(m_editor->builtIn());
        QVERIFY(!m_editor->canUndo());
        m_editor->flush();
        QVERIFY(!TemplateStore(*m_songs->library()).load(id));
    }

    void aBuiltInHasNothingToUndo()
    {
        m_editor->setStyle(map("{'color': '#ff0000'}"));
        QVERIFY(!m_editor->canUndo());
    }

private:
    // The stored copy of the template being edited.
    Template stored() const { return m_templates->templates().value(QUuid::fromString(m_editor->templateId())); }
    // The editor's latest error message, or "".
    QString problems() const { return (m_editor->warnings() + QStringList{m_editor->error()}).join(QString()); }
    // The text that TemplateEditor.regions has under `key` for box `id`.
    QString boxValue(const QString &id, const QString &key) const
    {
        for (const QVariant &r : m_editor->regions()) {
            if (const QVariantMap box = r.toMap(); box.value("id") == id)
                return box.value(key).toString();
        }
        return QStringLiteral("no box ") + id;
    }
    RegionStyle storedStyle() const { return stored().regions.value(0).style; }

    std::unique_ptr<TemplateEditor> m_editor;
};

QTEST_MAIN(TemplateEditorTest)
#include "tst_templateeditor.moc"
