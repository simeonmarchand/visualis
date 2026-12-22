#include "library/cclilicense.h"
#include "library/library.h"
#include "library/songlibrary.h"
#include "library/templateeditor.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "output/stagelayout.h"
#include "template/templatejson.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <functional>
#include <thread>

#include "otherprogram.h"
#include "quickitems.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

QStringList names(const QVariantList &templates)
{
    QStringList out;
    for (const QVariant &v : templates)
        out << v.toMap().value("name").toString();
    return out;
}

// The ids of the editor's boxes, in list order.
QStringList regionIds(const TemplateEditor &editor)
{
    QStringList out;
    for (const QVariant &r : editor.regions())
        out << r.toMap().value("id").toString();
    return out;
}

// JSON written with single quotes, so it reads in a C++ string.
QJsonObject json(const char *text) { return QJsonDocument::fromJson(QByteArray(text).replace('\'', '"')).object(); }
QVariantMap map(const char *text) { return json(text).toVariantMap(); }

constexpr int kAllEdges = Qt::LeftEdge | Qt::TopEdge | Qt::RightEdge | Qt::BottomEdge;

} // namespace

class TemplateEditorTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_n))));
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
        QCOMPARE(m_editor->regions().last().toMap().value("source").toString(), QStringLiteral("notes"));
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
        QTest::newRow("letterSpacing") << QByteArray("{'letterSpacing': 0.1}");
        QTest::newRow("justify") << QByteArray("{'align': 'justify'}");
        QTest::newRow("opacity") << QByteArray("{'opacity': 0.5}");
        QTest::newRow("fill") << QByteArray("{'fill': {'enabled': true, 'color': '#203040', 'opacity': 0.4, 'radius': 0.02, 'padding': 0.01}}");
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
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(m_n))));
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

    void fixedScalingSetsTheSmallestSizeToTheLargest()
    {
        m_editor->create("Ours");
        m_editor->setFixedScaling(true);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.085);
        m_editor->setFixedScaling(false);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.035);
        m_editor->setStyle(map("{'maxSize': 0.02, 'minSize': 0.02}"));
        m_editor->setFixedScaling(false);
        QCOMPARE(m_editor->style().value("minSize").toDouble(), 0.015);
        QVERIFY(m_editor->flush());
        QCOMPARE(storedStyle().minSize, 0.015);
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

    // #362: the Credit line choice reaches the editor.
    void theCreditLineChoiceTurnsTheCreditOn()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        auto *combo = themeItem(window, "creditSlides");
        QVERIFY(combo);
        QCOMPARE(combo->property("currentValue").toString(), QStringLiteral("none"));
        combo->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2)));
        QCOMPARE(editor->creditSlides(), QStringLiteral("last"));
        QVERIFY(editor->flush());
        QVERIFY(m_templates->templates().value(QUuid::fromString(editor->templateId())).region("credit"));

        editor->select(builtInScriptureTemplateId().toString(QUuid::WithoutBraces));   // not offered
        QTRY_VERIFY(!themeItem(window, "creditLine")->isVisible());
    }

    // #535: the Background button opens the shared picker, and its choice reaches the editor.
    void theBackgroundButtonSetsTheTemplatesBackground()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        QQuickItem *button = nullptr;
        QTRY_VERIFY((button = themeItem(window, "templateBackground")));
        QTRY_VERIFY(button->isVisible());
        auto *picker = window->findChild<QObject *>("templateBackgroundPicker");
        QVERIFY(picker);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, QStringLiteral("#336699"))));
        QCOMPARE(editor->backgroundId(), QStringLiteral("#336699"));
        // The preview shows the slides over it.
        auto *preview = themeItem(window, "templatePreview");
        QVERIFY(preview);
        QQuickItem *color = nullptr;
        QTRY_VERIFY((color = findItem(preview, "slideColor")) && color->isVisible());
        QCOMPARE(color->property("color").value<QColor>(), QColor("#336699"));

        editor->create("Band", "stage");   // the stage has its color swatch instead
        QTRY_VERIFY(!button->isVisible());
    }

    // In Theme mode, Edit > Undo and Redo act on the template editor (#404).
    void theEditMenusUndoReachesTheTemplateEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        window->contentItem()->forceActiveFocus();
        QObject *undo = window->findChild<QObject *>("undoAction");
        QObject *redo = window->findChild<QObject *>("redoAction");
        QVERIFY(undo && redo);
        QTRY_VERIFY(undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(undo, "trigger"));
        QCOMPARE(editor->style().value("color").toString(), QStringLiteral("#ffffff"));
        QVERIFY(QMetaObject::invokeMethod(redo, "trigger"));
        QCOMPARE(editor->style().value("color").toString(), QStringLiteral("#ffcc00"));

        // A modal dialog doesn't block the native menu bar, so Undo is off while one is open.
        auto *dialog = window->findChild<QObject *>("styleColorDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(window->property("dialogOpen").toBool());
        QVERIFY(!undo->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(undo->property("enabled").toBool());
    }

    void themeModeLoadsAndAFrameDragMovesTheRegion()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);
        QTRY_VERIFY(frame->width() > 0);
        const QPointF centre = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2));
        auto *stage = themeItem(window, "templatePreview");
        QVERIFY(stage);
        const QPoint from = centre.toPoint();
        const QPoint to = from + QPoint(int(stage->width() / 4), 0);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        // A quarter of the width to the right, stopped at the edge (the frame is 0.88 wide).
        QTRY_VERIFY(editor->style()["frame"].toMap()["x"].toDouble() > 0.1);
        editor->flush();
        const QRectF f = m_templates->templates().value(QUuid::fromString(editor->templateId())).regions[0].style.frame;
        QVERIFY(qAbs(f.right() - 1) < 1e-6);
        QCOMPARE(f.y(), builtInLyricsTemplate().regions[0].style.frame.y());   // a level drag

        auto *background = themeItem(window, "backgroundTransition");
        QVERIFY(background);
        const QVariant fadeKind = QVariantMap{{"kind", "fade"}};
        QMetaObject::invokeMethod(background, "edited", Q_ARG(QVariant, fadeKind));
        QCOMPARE(editor->transitions()["background"].toMap()["kind"].toString(), QStringLiteral("fade"));

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            editor->setStyle(map("{'shadow': {'enabled': false}}"));   // the offscreen renderer can't draw shadowed text
            QTest::qWait(300);
            window->grabWindow().save(dir + "/template-editor.png");
        }
    }

    // Each handle resizes its edges. The frame follows the mouse without editing the template,
    // which changes once, on release (#200).
    void eachThemeHandleResizesItsEdges_data()
    {
        QTest::addColumn<QString>("handle");
        QTest::addColumn<QRectF>("expected");
        // From (0.3, 0.3, 0.4, 0.4), dragged 0.05 right and down.
        QTest::newRow("nw") << "handle_nw" << QRectF(0.35, 0.35, 0.35, 0.35);
        QTest::newRow("n") << "handle_n" << QRectF(0.3, 0.35, 0.4, 0.35);
        QTest::newRow("ne") << "handle_ne" << QRectF(0.3, 0.35, 0.45, 0.35);
        QTest::newRow("e") << "handle_e" << QRectF(0.3, 0.3, 0.45, 0.4);
        QTest::newRow("se") << "handle_se" << QRectF(0.3, 0.3, 0.45, 0.45);
        QTest::newRow("s") << "handle_s" << QRectF(0.3, 0.3, 0.4, 0.45);
        QTest::newRow("sw") << "handle_sw" << QRectF(0.35, 0.3, 0.35, 0.45);
        QTest::newRow("w") << "handle_w" << QRectF(0.35, 0.3, 0.35, 0.4);
    }

    void eachThemeHandleResizesItsEdges()
    {
        QFETCH(QString, handle);
        QFETCH(QRectF, expected);
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        editor->dragFrame(QRectF(0.3, 0.3, 0.4, 0.4), kAllEdges, 0, 0);
        QVERIFY(editor->flush());
        auto *frame = themeItem(window, "regionFrame");
        auto *stage = themeItem(window, "templatePreview");
        QVERIFY(frame && stage);
        QQuickItem *grip = findItem(frame, handle);
        QVERIFY(grip);
        QTRY_VERIFY(grip->isVisible() && frame->width() > 0);   // laid out

        const QPoint from = grip->mapToScene(QPointF(grip->width() / 2, grip->height() / 2)).toPoint();
        const QPoint to = from + QPoint(qRound(stage->width() * 0.05), qRound(stage->height() * 0.05));
        const QRectF before = QRectF(frame->position(), frame->size());
        QSignalSpy edits(editor, &TemplateEditor::historyChanged);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 5);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(QRectF(frame->position(), frame->size()) != before);   // the preview
        QCOMPARE(edits.count(), 0);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(edits.count(), 1);   // not templateChanged: the delayed save emits that too (#527)

        const QVariantMap f = editor->style()["frame"].toMap();
        const QRectF got(f["x"].toDouble(), f["y"].toDouble(), f["w"].toDouble(), f["h"].toDouble());
        const double px = 1.5 / stage->width();   // the mouse moves in whole pixels
        QVERIFY2(qAbs(got.x() - expected.x()) < px && qAbs(got.y() - expected.y()) < px
                     && qAbs(got.width() - expected.width()) < px && qAbs(got.height() - expected.height()) < px,
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(got.x()).arg(got.y()).arg(got.width()).arg(got.height())));
    }

    // Dragged near the middle, the frame snaps to it with the guides showing; Option drags freely.
    void aThemeFrameDragSnapsToTheCentre()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        editor->dragFrame(QRectF(0.1, 0.1, 0.4, 0.3), kAllEdges, 0, 0);
        auto *frame = themeItem(window, "regionFrame");
        auto *stage = themeItem(window, "templatePreview");
        QVERIFY(frame && stage);
        QQuickItem *guideX = findItem(frame, "snapGuideX");
        QQuickItem *guideY = findItem(frame, "snapGuideY");
        QVERIFY(guideX && guideY);
        QTRY_VERIFY(frame->width() > 0);   // laid out

        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        const QPoint mid = stage->mapToScene(QPointF(stage->width() / 2, stage->height() / 2)).toPoint();
        const QPoint near = mid + QPoint(2, -2);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + (near - from) / 2);
        QTest::mouseMove(window, near);
        QTRY_VERIFY(guideX->isVisible());
        QVERIFY(guideY->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, {}, near);
        QVERIFY(!guideX->isVisible());
        QVariantMap f = editor->style()["frame"].toMap();
        QCOMPARE(f["x"].toDouble(), 0.3);
        QCOMPARE(f["y"].toDouble(), 0.35);

        // The same drag with Option held stays off the centre.
        editor->dragFrame(QRectF(0.1, 0.1, 0.4, 0.3), kAllEdges, 0, 0);
        QTRY_COMPARE(frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint(), from);
        QTest::mousePress(window, Qt::LeftButton, Qt::AltModifier, from);
        QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::AltModifier, from + (near - from) / 2);
        QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::AltModifier, near);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(!guideX->isVisible());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::AltModifier, near);
        f = editor->style()["frame"].toMap();
        QVERIFY(f["x"].toDouble() != 0.3);
    }

    // Theme mode has Edit mode's text and box controls (#390). This test checks that each control
    // reaches the editor. The TemplateEditor tests above cover what each control does.
    void themeModesStyleButtonsReachTheEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");

        openTab(window, 2);
        click(window, themeItem(window, "copyStyleButton"));
        QVERIFY(editor->hasCopiedStyle());
        click(window, themeItem(window, "formatBoldButton"));
        QCOMPARE(editor->style().value("weight").toInt(), 700);   // from the built-in's semibold
        click(window, themeItem(window, "formatItalicButton"));
        QVERIFY(editor->style().value("italic").toBool());
        click(window, themeItem(window, "formatUnderlineButton"));
        QVERIFY(editor->style().value("underline").toBool());
        click(window, themeItem(window, "formatStrikeoutButton"));
        QVERIFY(editor->style().value("strikeout").toBool());
        click(window, themeItem(window, "pasteStyleButton"));
        QVERIFY(!editor->style().value("italic").toBool());
        QCOMPARE(editor->style().value("weight").toInt(), 600);

        openTab(window, 1);
        editor->setStyle(map("{'frame': {'x': 0.2, 'w': 0.4}}"));
        click(window, scrolledTo(window, themeItem(window, "alignBox_left")));
        QCOMPARE(editor->style().value("frame").toMap().value("x").toDouble(), editor->safeAreaX());

        click(window, scrolledTo(window, themeItem(window, "fillSectionHeader")));
        click(window, scrolledTo(window, themeItem(window, "fillEnabledCheck")));
        QVERIFY(editor->style().value("fill").toMap().value("enabled").toBool());
        QVERIFY(!themeItem(window, "resetBoxFrame")->isVisible());   // a template has nothing to reset to
    }

    // In Theme mode, the Box controls' lock makes the size fields keep the box's aspect ratio, and the
    // Stroke and Shadow sections edit the box's stroke and shadow (#400).
    void theThemeBoxLockStrokeAndShadowEditTheTemplate()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        editor->setStyle(map("{'frame': {'x': 0.2, 'y': 0.2, 'w': 0.4, 'h': 0.2}}"));

        openTab(window, 1);
        click(window, scrolledTo(window, themeItem(window, "boxAspectLock")));
        QTRY_VERIFY(themeItem(window, "boxAspectLock")->property("active").toBool());
        QMetaObject::invokeMethod(themeItem(window, "boxStepper_w"), "valueEdited", Q_ARG(double, 960));   // of 1920
        QCOMPARE(editor->style().value("frame").toMap().value("h").toDouble(), 0.25);

        click(window, scrolledTo(window, themeItem(window, "strokeSectionHeader")));
        click(window, scrolledTo(window, themeItem(window, "strokeEnabledCheck")));
        QVERIFY(editor->style().value("boxStroke").toMap().value("enabled").toBool());
        click(window, scrolledTo(window, themeItem(window, "boxShadowSectionHeader")));
        click(window, scrolledTo(window, themeItem(window, "boxShadowEnabledCheck")));
        QVERIFY(editor->style().value("boxShadow").toMap().value("enabled").toBool());
    }

    // A built-in template can't be edited, but its look can be copied for a template that can.
    void aBuiltInsStyleCanBeCopiedInThemeMode()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        QVERIFY(editor->builtIn());   // Lyrics, at startup

        QQuickItem *copy = themeItem(window, "copyStyleButton");
        QVERIFY(copy && copy->isEnabled());
        QVERIFY(!themeItem(window, "formatBoldButton")->isEnabled());
        QVERIFY(!themeItem(window, "boxStepper_x")->isEnabled());
        QVERIFY(!themeItem(window, "safeAreaX")->isEnabled());
        openTab(window, 2);
        click(window, copy);
        QVERIFY(editor->hasCopiedStyle());
        QVERIFY(!themeItem(window, "pasteStyleButton")->isEnabled());   // nothing can be pasted onto it
    }

    void themeModesStyleChoicesReachTheEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");

        QQuickItem *caps = themeItem(window, "capitalizationChoice");
        QVERIFY(caps);
        caps->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(caps, "activated", Q_ARG(int, 1));
        QCOMPARE(editor->style().value("capitalization").toString(), QStringLiteral("all_caps"));

        QQuickItem *align = themeItem(window, "textHAlignControl");
        QVERIFY(align);
        QMetaObject::invokeMethod(align, "activated", Q_ARG(int, 3));
        QCOMPARE(editor->style().value("align").toString(), QStringLiteral("justify"));

        QQuickItem *size = themeItem(window, "textSizeStepper");
        QVERIFY(size);
        QMetaObject::invokeMethod(size, "valueEdited", Q_ARG(double, 108));
        QCOMPARE(editor->style().value("maxSize").toDouble(), 0.1);

        QQuickItem *scaling = themeItem(window, "textScalingChoice");
        QVERIFY(scaling);
        QMetaObject::invokeMethod(scaling, "activated", Q_ARG(int, 1));
        QCOMPARE(editor->style().value("minSize").toDouble(), 0.1);

        QQuickItem *opacity = themeItem(window, "boxOpacitySlider");
        QVERIFY(opacity);
        opacity->setProperty("value", 0.4);
        QMetaObject::invokeMethod(opacity, "moved");
        QCOMPARE(editor->style().value("opacity").toDouble(), 0.4);

        // The letter spacing control is in a popup. Once the popup opens, the test finds it in the window's overlay.
        openTab(window, 2);
        click(window, themeItem(window, "typographySettingsButton"));
        QQuickItem *spacing = nullptr;
        QTRY_VERIFY((spacing = findItem(window->contentItem(), "letterSpacingStepper")));
        QMetaObject::invokeMethod(spacing, "valueEdited", Q_ARG(double, 0.1));
        QCOMPARE(editor->style().value("letterSpacing").toDouble(), 0.1);
    }

    // Escape mid-drag puts the frame back and leaves the template as it was.
    void escapeCancelsAThemeFrameDrag()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        QVERIFY(editor->flush());
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);
        QTRY_VERIFY(frame->width() > 0);
        const QRectF before = QRectF(frame->position(), frame->size());
        const QVariantMap styleBefore = editor->style();
        auto *fieldX = themeItem(window, "boxStepper_x");
        QVERIFY(fieldX);
        const double xBefore = fieldX->property("value").toDouble();

        QSignalSpy changed(editor, &TemplateEditor::templateChanged);
        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-40, 20);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + QPoint(-20, 10));
        QTest::mouseMove(window, to);
        QTRY_VERIFY(frame->property("dragging").toBool());
        QVERIFY(fieldX->property("value").toDouble() < xBefore);   // the X field follows the drag
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!frame->property("dragging").toBool());
        QCOMPARE(QRectF(frame->position(), frame->size()), before);
        QCOMPARE(fieldX->property("value").toDouble(), xBefore);
        QTest::mouseMove(window, to + QPoint(-10, 0));   // still held: stays cancelled
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(editor->style(), styleBefore);
        QCOMPARE(QRectF(frame->position(), frame->size()), before);
    }

    // The lyrics preview draws only the main region, so dragging another one doesn't move it.
    void draggingAnotherLyricsRegionLeavesTheLyricsWhereTheyAre()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Ours");
        QVERIFY(editor->flush());
        Template t = m_templates->templates().value(QUuid::fromString(editor->templateId()));
        TextRegion extra = t.regions[0];
        extra.id = QStringLiteral("extra");
        extra.name = QStringLiteral("Extra");
        extra.style.frame = QRectF(0.1, 0.1, 0.3, 0.2);
        t.regions << extra;
        QVERIFY(m_templates->save(t).ok);
        QTRY_COMPARE(editor->regions().size(), 2);
        editor->selectRegion("extra");
        auto *frame = themeItem(window, "regionFrame");
        auto *lyrics = themeItem(window, "lyricsA");
        QVERIFY(frame && lyrics);
        QTRY_VERIFY(frame->width() > 0 && lyrics->width() > 0);
        const QPointF lyricsAt = lyrics->mapToScene(QPointF(0, 0));

        const QPoint from = frame->mapToScene(QPointF(frame->width() / 2, frame->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + QPoint(20, 10));
        QTest::mouseMove(window, from + QPoint(40, 20));
        QTRY_VERIFY(frame->property("dragging").toBool());
        QCOMPARE(lyrics->mapToScene(QPointF(0, 0)), lyricsAt);
        QTest::mouseRelease(window, Qt::LeftButton, {}, from + QPoint(40, 20));
    }

    void theSampleTextFieldKeepsItsPlaceWhateverItHolds()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *frame = themeItem(window, "sampleTextFrame");
        auto *scroll = themeItem(window, "sampleTextScroll");
        auto *sample = themeItem(window, "sampleText");
        auto *longLines = themeItem(window, "longLinesButton");
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && frame && scroll && sample && longLines && name);
        QVERIFY(!frame->isVisible());   // the drawer starts closed
        click(window, themeItem(window, "sampleTextToggle"));
        QTRY_VERIFY(frame->isVisible());
        // A grab runs the layouts' polish, so every geometry read below is settled. The frame is
        // measured, not the text inside it, which moves when it scrolls.
        const auto place = [&] {
            window->grabWindow();
            return QRectF(frame->mapToScene(QPointF(0, 0)), frame->size());
        };
        const QRectF before = place();
        const qreal nameRight = name->mapToScene(QPointF(name->width(), 0)).x();
        QVERIFY(before.width() > 100 && before.height() > 40);

        sample->setProperty("text", QString());
        QCOMPARE(place(), before);

        sample->forceActiveFocus();
        QVERIFY(sample->hasActiveFocus());
        for (const QChar c : QStringLiteral("Amazing grace"))
            QTest::keyClick(window, c.toLatin1());
        QCOMPARE(sample->property("text").toString(), QStringLiteral("Amazing grace"));
        QCOMPARE(editor->sampleText(), QStringLiteral("Amazing grace"));   // what the preview shows
        QCOMPARE(place(), before);

        sample->setProperty("text", QStringLiteral("How sweet the sound ").repeated(40));
        QCOMPARE(place(), before);
        sample->setProperty("text", QString(600, QLatin1Char('w')));   // one word, no break
        QCOMPARE(place(), before);

        QTest::mouseClick(window, Qt::LeftButton, {}, longLines->mapToScene(QPointF(10, 10)).toPoint());
        QVERIFY(sample->property("text").toString().endsWith(QStringLiteral("as long as life endures")));
        QCOMPARE(place(), before);
        QCOMPARE(name->mapToScene(QPointF(name->width(), 0)).x(), nameRight);

        // The last line is below the frame until the field scrolls to it.
        const auto lastLineInFrame = [&] {
            window->grabWindow();
            QRectF cursor;
            QMetaObject::invokeMethod(sample, "positionToRectangle", Q_RETURN_ARG(QRectF, cursor),
                                      Q_ARG(int, sample->property("length").toInt()));
            return place().contains(sample->mapRectToScene(cursor));
        };
        QVERIFY(!lastLineInFrame());
        auto *flickable = scroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(flickable);
        flickable->setProperty("contentY", flickable->property("contentHeight").toReal() - flickable->height());
        QVERIFY(lastLineInFrame());

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            window->grabWindow().save(dir + "/template-editor-sample.png");
    }

    // The toolbar's and the outputs' Templates buttons open Theme mode.
    void theTemplatesButtonsOpenThemeMode()
    {
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *toolbar = window->findChild<QQuickItem *>("toolbarTemplatesButton");
        QVERIFY(toolbar);
        QVERIFY(QMetaObject::invokeMethod(toolbar, "clicked"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        auto *rail = window->findChild<QQuickItem *>("rightRail");
        QVERIFY(rail);
        QVERIFY(QMetaObject::invokeMethod(rail, "templatesRequested"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
    }

    // Edit Stage… (#559) opens Theme mode on the stage output's template. It does this from Show and
    // from another template in Theme mode. The list scrolls to the stage output's template.
    void theEditStageButtonOpensTheStageTemplate()
    {
        for (int i = 0; i < 25; ++i)
            QVERIFY(!m_editor->create(QStringLiteral("Stage %1").arg(i, 2, 10, QChar('0')), "stage").isEmpty());
        // The template is in the middle of the list, so scrolling to the end doesn't bring it into view.
        const QString chosen = m_templates->stageEntries().value(17).toMap().value("id").toString();
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        stage->choose(chosen);
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *button = findItem(window->contentItem(), "toolbarEditStageButton");
        QVERIFY(editor && button);
        const auto inView = [&](const QString &id) {
            QQuickItem *row = themeItem(window, "stageTemplate_" + id);
            QQuickItem *list = themeItem(window, "templateSections");
            return row && row->isVisible() && list->height() > 0 && sceneRect(list).contains(sceneRect(row));
        };

        window->resize(1100, 640);   // while Theme mode's panes are hidden
        QTRY_COMPARE(window->contentItem()->height(), 640.0);
        click(window, button);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QCOMPARE(editor->templateId(), chosen);
        QTRY_VERIFY(inView(chosen));
        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty())
            window->grabWindow().save(dir + "/edit-stage.png");

        editor->select(idText(builtInLyricsTemplateId()));
        editor->setKindOpen("stage", false);
        stage->choose({});
        click(window, button);
        QCOMPARE(editor->templateId(), idText(builtInStageTemplateId()));
        QTRY_VERIFY(inView(idText(builtInStageTemplateId())));
    }

    // The list scrolls by the pane's height as it is now, not as it was when Theme mode last showed (#559).
    void theEditStageButtonScrollsByThePanesHeightNow()
    {
        for (int i = 0; i < 25; ++i)
            QVERIFY(!m_editor->create(QStringLiteral("Stage %1").arg(i, 2, 10, QChar('0')), "stage").isEmpty());
        const auto stageId = [&](int i) { return m_templates->stageEntries().value(i).toMap().value("id").toString(); };
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *button = findItem(window->contentItem(), "toolbarEditStageButton");
        QVERIFY(button);
        const auto inView = [&](const QString &name) {
            QQuickItem *shown = themeItem(window, name);
            return shown && shown->isVisible() && sceneRect(themeItem(window, "templateSections")).contains(sceneRect(shown));
        };

        // The first visit. The section's header fits above a row near the top of the list.
        stage->choose(stageId(5));
        click(window, button);
        QTRY_VERIFY(inView("stageTemplate_" + stageId(5)));
        QTRY_VERIFY(inView("stageTemplateHeader"));

        // Already on that template, with the list scrolled away from it.
        themeItem(window, "templateSections")->setProperty("contentY", 480);
        QTRY_VERIFY(!inView("stageTemplate_" + stageId(5)));
        click(window, button);
        QTRY_VERIFY(inView("stageTemplate_" + stageId(5)));

        // The window gets shorter while Theme mode is hidden.
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        window->resize(1100, 640);
        QTRY_COMPARE(window->contentItem()->height(), 640.0);
        window->grabWindow();
        stage->choose(stageId(17));
        click(window, button);
        QTRY_VERIFY(inView("stageTemplate_" + stageId(17)));
    }

    // The delete confirmation takes the keys, like any dialog.
    void theDeleteConfirmationTakesTheKeys()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *remove = themeItem(window, "deleteTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && remove && confirm);
        QVERIFY(!remove->isEnabled());   // the built-in
        editor->create("Ours");
        QVERIFY(remove->isEnabled());
        QVERIFY(window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY(window->property("dialogOpen").toBool());
        QVERIFY(!window->property("keysEnabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
        QTRY_VERIFY(window->property("keysEnabled").toBool());
    }

    // #363: the New, row, Duplicate and Delete controls in Theme mode's Title section call the editor.
    void theTitleSectionMakesPicksCopiesAndDeletesTitleTemplates()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *create = themeItem(window, "newTitleTemplateButton");
        auto *duplicate = themeItem(window, "duplicateTitleTemplateButton");
        auto *remove = themeItem(window, "deleteTitleTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && create && duplicate && remove && confirm);
        QVERIFY(!duplicate->isEnabled());   // a lyrics template is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(editor->kind(), QStringLiteral("title"));
        const QString made = editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !editor->builtIn());

        QQuickItem *builtIn = nullptr;
        QTRY_VERIFY((builtIn = themeItem(window, "titleTemplate_" + idText(builtInTitleTemplateId()))));
        QVERIFY(!themeItem(window, "template_" + idText(builtInTitleTemplateId())));   // not among the lyrics
        click(window, builtIn);
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(editor->name(), QStringLiteral("Title copy"));
        QCOMPARE(editor->kind(), QStringLiteral("title"));
        const QString copy = editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY2(confirm->property("message").toString().contains("Text items"),
                 qPrintable(confirm->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));
    }

    // #385: the New, row, Duplicate and Delete controls in Theme mode's Lower Thirds section call
    // the editor, and lower thirds hide the full-screen background controls.
    void theLowerThirdSectionMakesPicksCopiesAndDeletesLowerThirdTemplates()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *create = themeItem(window, "newLowerThirdTemplateButton");
        auto *duplicate = themeItem(window, "duplicateLowerThirdTemplateButton");
        auto *remove = themeItem(window, "deleteLowerThirdTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && create && duplicate && remove && confirm);
        QVERIFY(!duplicate->isEnabled());   // a lyrics template is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(editor->kind(), QStringLiteral("lower_third"));
        QCOMPARE(editor->name(), QStringLiteral("New lower third"));
        const QString made = editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !editor->builtIn());
        QVERIFY(!themeItem(window, "templateBackground")->isVisible());
        QVERIFY(!themeItem(window, "backgroundTransition")->isVisible());
        // #387: Theme mode's Show on combo edits the lower-third template's route.
        auto *routeCombo = themeItem(window, "lowerThirdRoute");
        QVERIFY(routeCombo && routeCombo->isVisible());
        routeCombo->setProperty("currentIndex", 2);   // Livestream only
        QMetaObject::invokeMethod(routeCombo, "activated", Q_ARG(int, 2));
        QCOMPARE(editor->lowerThirdRoute(), QStringLiteral("livestream"));

        QQuickItem *builtIn = nullptr;
        const QString builtInId = idText(builtInLowerThirdTemplateId());
        QTRY_VERIFY((builtIn = themeItem(window, "lowerThirdTemplate_" + builtInId)));
        QVERIFY(!themeItem(window, "template_" + builtInId));   // not among the lyrics
        click(window, builtIn);
        QCOMPARE(editor->templateId(), builtInId);
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(editor->name(), QStringLiteral("Lower Third copy"));
        QCOMPARE(editor->kind(), QStringLiteral("lower_third"));
        const QString copy = editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(editor->kind(), QStringLiteral("lower_third"));
    }

    // #509: the New, row, Duplicate and Delete controls in Theme mode's Scripture section call the editor.
    void theScriptureSectionMakesPicksCopiesAndDeletesScriptureTemplates()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *create = themeItem(window, "newScriptureTemplateButton");
        auto *duplicate = themeItem(window, "duplicateScriptureTemplateButton");
        auto *remove = themeItem(window, "deleteScriptureTemplateButton");
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QVERIFY(editor && create && duplicate && remove && confirm);
        QVERIFY(!duplicate->isEnabled());   // a lyrics template is selected

        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QCOMPARE(editor->kind(), QStringLiteral("scripture"));
        QCOMPARE(editor->name(), QStringLiteral("New scripture template"));
        const QString made = editor->templateId();
        QVERIFY(!QUuid::fromString(made).isNull() && !editor->builtIn());

        QQuickItem *builtIn = nullptr;
        const QString sideBySide = idText(builtInSideBySideScriptureTemplateId());
        QTRY_VERIFY((builtIn = themeItem(window, "scriptureTemplate_" + sideBySide)));
        QVERIFY(!themeItem(window, "template_" + sideBySide));   // not among the lyrics
        click(window, builtIn);
        QCOMPARE(editor->templateId(), sideBySide);
        QVERIFY(!remove->isEnabled());   // a built-in

        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(duplicate, "clicked"));
        QCOMPARE(editor->name(), QStringLiteral("Scripture side by side copy"));
        QCOMPARE(editor->kind(), QStringLiteral("scripture"));
        const QString copy = editor->templateId();

        QTRY_VERIFY(remove->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        QTRY_VERIFY(confirm->property("opened").toBool());
        QVERIFY2(confirm->property("message").toString().contains("Readings"),
                 qPrintable(confirm->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
        QTRY_VERIFY(!m_templates->templates().contains(QUuid::fromString(copy)));
        QVERIFY(m_templates->templates().contains(QUuid::fromString(made)));
        QCOMPARE(editor->kind(), QStringLiteral("scripture"));
    }

    // While a Theme combo box's popup is open, Main's app-wide keys are blocked. Cmd+1 doesn't
    // leave Theme, and Esc closes the popup (#457).
    void everyThemeComboBoxHoldsTheAppKeys()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QQuickItem *view = findItem(window->contentItem(), QStringLiteral("themeView"));
        QVERIFY(view);
        QList<QQuickItem *> seen;
        for (int tab = 0; tab < 4; ++tab) {
            if (tab == 3)   // a stage box's Box tab has a source to choose
                window->findChild<TemplateEditor *>()->create("Band", "stage");
            openTab(window, tab == 3 ? 1 : tab);
            for (QQuickItem *combo : visibleComboBoxes(view)) {
                const QString failure = popupHoldsModeKeys(window, combo->property("popup").value<QObject *>(), "theme");
                QVERIFY2(failure.isEmpty(), qPrintable(itemName(combo) + ": " + failure));
                seen << combo;
            }
        }
        for (const char *name : {"fontFamily", "transitionKind", "creditSlides", "regionSource"})
            QVERIFY2(seen.contains(themeItem(window, name)), name);
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);   // works again once they close
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

    // Leaving Theme saves the edit at once, not when the save timer would have.
    void leavingThemeModeSavesTheEdit()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString id = editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QCOMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));
    }

    // Leaving Theme while another program holds the library doesn't wait: the edit stays
    // and saves once the library is free.
    void leavingThemeModeWhileTheLibraryIsBusyDoesntWait()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString id = editor->create("Ours");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            editor->setStyle(map("{'color': '#ffcc00'}"));
            QElapsedTimer t;
            t.start();
            QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
            QVERIFY2(editor->error().contains("in use"), qPrintable(editor->error()));
            QCOMPARE(styleOf(id).color, QStringLiteral("#ffffff"));
            QVERIFY(other.releaseLock());
        }
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));
    }

    // Closing while the library stays busy: the last save at quit waits, then logs the loss.
    void anEditThatCantBeSavedAtCloseIsLogged()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        editor->setStyle(map("{'color': '#ffcc00'}"));
        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        window->close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Ours.*not saved"));
        m_engine.reset();
    }

    // Closing the window saves the edit and a name still being typed.
    void closingTheWindowSavesTheEditAndTheNameBeingTyped()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && name);
        const QString id = editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(window, c.toLatin1());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));

        // Closing quits the app; a test has nothing to quit.
        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        window->close();
        const Template saved = m_templates->templates().value(QUuid::fromString(id));
        QCOMPARE(saved.name, QStringLiteral("Ours Christmas"));
        QCOMPARE(saved.regions.value(0).style.color, QStringLiteral("#ffcc00"));
    }

    // #265: the picked template's row has the sidebar's 2px accent bar, and a disabled row is muted.
    void thePickedTemplateRowHasTheAccentBar()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString other = editor->create("Other");
        const QString ours = editor->create("Ours");
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");

        QQuickItem *picked = nullptr, *rest = nullptr;
        QTRY_VERIFY((picked = themeItem(window, "template_" + ours)) && (rest = themeItem(window, "template_" + other)));
        QQuickItem *bar = findItem(picked, "edgeBar");
        QTRY_VERIFY(bar && bar->isVisible());
        QCOMPARE(bar->width(), 2.0);
        QCOMPARE(bar->property("color").value<QColor>(), theme->property("accent").value<QColor>());
        QVERIFY(!findItem(rest, "edgeBar")->isVisible());

        rest->setEnabled(false);
        QCOMPARE(rest->opacity(), theme->property("disabledOpacity").toReal());
    }

    // Picking another template in the list saves the edit and a name still being typed first.
    void pickingAnotherTemplateSavesTheEditFirst()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && name);
        const QString other = editor->create("Other");
        const QString ours = editor->create("Ours");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(window, c.toLatin1());

        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = themeItem(window, "template_" + other)));
        QTest::mouseClick(window, Qt::LeftButton, {}, entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint());
        QCOMPARE(editor->templateId(), other);
        const Template saved = m_templates->templates().value(QUuid::fromString(ours));
        QCOMPARE(saved.name, QStringLiteral("Ours Christmas"));
        QCOMPARE(saved.regions.value(0).style.color, QStringLiteral("#ffcc00"));
        // Out of the field, so the next key doesn't rename the template just picked.
        QVERIFY(!name->hasActiveFocus());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Other"));
    }

    // New and Duplicate save a name still being typed before they move to the new template.
    void duplicatingSavesTheNameBeingTyped()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        auto *duplicate = themeItem(window, "duplicateTemplateButton");
        auto *create = themeItem(window, "newTemplateButton");
        QVERIFY(editor && name && duplicate && create);
        const QString ours = editor->create("Ours");
        const auto typeAfterTheName = [&](const QString &suffix) {
            name->forceActiveFocus();
            QTRY_VERIFY(name->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_End);
            for (const QChar c : suffix)
                QTest::keyClick(window, c.toLatin1());
        };
        const auto clickOn = [&](QQuickItem *item) {
            QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        };

        typeAfterTheName(" Christmas");
        clickOn(duplicate);
        QCOMPARE(m_templates->templates().value(QUuid::fromString(ours)).name, QStringLiteral("Ours Christmas"));
        QCOMPARE(editor->name(), QStringLiteral("Ours Christmas copy"));
        QVERIFY(!name->hasActiveFocus());

        const QString copy = editor->templateId();
        typeAfterTheName(" Eve");
        clickOn(create);
        QCOMPARE(m_templates->templates().value(QUuid::fromString(copy)).name, QStringLiteral("Ours Christmas copy Eve"));
        QVERIFY(!name->hasActiveFocus());
    }

    // An edit made while the name is being typed (a drag, a colour, the save that follows)
    // doesn't put the old name back in the field.
    void editingTheStyleKeepsTheNameBeingTyped()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *name = themeItem(window, "templateName");
        QVERIFY(editor && name);
        const QString id = editor->create("Ours");
        name->forceActiveFocus();
        QTRY_VERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        for (const QChar c : QStringLiteral(" Christmas"))
            QTest::keyClick(window, c.toLatin1());

        editor->setStyle(map("{'color': '#ffcc00'}"));
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));   // saved, and the library re-read
        QCOMPARE(name->property("text").toString(), QStringLiteral("Ours Christmas"));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).name, QStringLiteral("Ours Christmas"));
    }

    // A number being typed survives a style save landing meanwhile, and is saved on leaving.
    void aFadeLengthBeingTypedSurvivesASaveAndIsKept()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *background = themeItem(window, "backgroundTransition");
        QVERIFY(editor && background);
        const QString id = editor->create("Ours");
        editor->setTransition("background", {{"kind", "fade"}});
        QQuickItem *input = typeInto(window, findItem(background, "transitionMs"), "1250");
        QVERIFY(input);

        editor->setStyle(map("{'color': '#ffcc00'}"));
        QTRY_COMPARE(styleOf(id).color, QStringLiteral("#ffcc00"));   // saved, and the library re-read
        QCOMPARE(input->property("text").toString(), QStringLiteral("1250"));

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).transitions.background.ms, 1250);
    }

    // Closing doesn't take focus out of a field, so the close does: a number being typed is saved.
    void aSafeAreaBeingTypedIsSavedOnClose()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString id = editor->create("Ours");
        QVERIFY(typeInto(window, themeItem(window, "safeAreaX"), "7"));

        QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
        window->close();
        QCOMPARE(m_templates->templates().value(QUuid::fromString(id)).safeAreaX, 0.07);
    }

    // #161: a stage template picked in the list is edited on a stage-shaped canvas: one frame
    // per box, a click on a box selects it, and Add box adds one.
    void aStageTemplateIsEditedOnItsOwnCanvas()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString band = editor->create("Band", "stage");
        editor->create("Ours");
        QVERIFY(!themeItem(window, "template_" + band));   // not among the lyrics

        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = themeItem(window, "stageTemplate_" + band)));
        QVERIFY(entry->isEnabled());
        click(window, entry);
        QCOMPARE(editor->templateId(), band);
        auto *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY(preview);
        QTRY_VERIFY(preview->isVisible());
        QTRY_COMPARE(findItem(preview, "stageText_current")->property("text").toString(), editor->sampleText());

        // Default's first box is selected; another box is a click away.
        QVERIFY(themeItem(window, "regionFrame"));
        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = themeItem(window, "stageBox_title")));
        click(window, title);
        QCOMPARE(editor->regionId(), QStringLiteral("title"));

        // One press on a box that isn't selected selects it and drags it.
        auto *clock = themeItem(window, "stageBox_clock");
        auto *canvas = themeItem(window, "templatePreview");
        QVERIFY(clock && canvas);
        const QPoint from = clock->mapToScene(QPointF(clock->width() / 2, clock->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-int(canvas->width() / 10), int(canvas->height() / 10));
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        const QRectF moved = editor->regions()[2].toMap().value("style").value<RegionStyle>().frame;
        const QRectF before = builtInStageTemplate().region("clock")->style.frame;
        QVERIFY2(qAbs(moved.x() - (before.x() - 0.1)) < 0.01 && qAbs(moved.y() - (before.y() + 0.1)) < 0.01,
                 qPrintable(QStringLiteral("%1, %2").arg(moved.x()).arg(moved.y())));

        auto *add = themeItem(window, "addBox");
        QVERIFY(add);
        QCOMPARE(add->property("tooltipText").toString(), QStringLiteral("Add box"));
        click(window, add);
        QQuickItem *notes = nullptr;
        QTRY_VERIFY((notes = findItem(window->contentItem(), "addStageBox_notes")) && notes->isVisible());
        click(window, notes);
        QTRY_COMPARE(editor->regionId(), QStringLiteral("notes"));
        QCOMPARE(editor->regions().size(), builtInStageTemplate().regions.size() + 1);
        QVERIFY(themeItem(window, "stageBox_notes"));

        auto *remove = themeItem(window, "removeBox");
        QVERIFY(remove && remove->isEnabled());
        click(window, remove);
        QCOMPARE(editor->regions().size(), builtInStageTemplate().regions.size());
        click(window, themeItem(window, "stageBox_clock"));
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        QTest::keyClick(window, Qt::Key_Delete);   // as the trash button (#553)
        QCOMPARE(editor->regions().size(), builtInStageTemplate().regions.size() - 1);
        QVERIFY(!themeItem(window, "stageBox_clock"));

        // A lyrics template goes back to the lyrics preview with its one frame.
        click(window, themeItem(window, "template_" + idText(builtInLyricsTemplateId())));
        QCOMPARE(editor->kind(), QStringLiteral("lyrics"));
        QTRY_VERIFY(!themeItem(window, "stageTemplatePreview"));
        QVERIFY(themeItem(window, "canvasSafeAreaGuide"));
        QVERIFY(!themeItem(window, "regionSource")->isVisible());

        if (const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR"); !dir.isEmpty()) {
            click(window, themeItem(window, "stageTemplate_" + band));
            QTest::qWait(300);
            window->grabWindow().save(dir + "/stage-template-editor.png");
        }
    }

    // In a stage template's Objects list, a click selects a box, the eye button hides it, a
    // double-click renames it, and a drag moves it (#522).
    void theStageObjectsListReachesTheEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QQuickItem *objects = nullptr;
        QTRY_VERIFY((objects = themeItem(window, "templateObjects")) && objects->isVisible());

        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = themeItem(window, "templateObject_title")));
        click(window, title);
        QCOMPARE(editor->regionId(), QStringLiteral("title"));

        // Once the box is hidden, the stage preview doesn't draw it, and its caption says it's hidden.
        click(window, themeItem(window, "templateObjectVisibility_clock"));
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        QTRY_VERIFY(!findItem(themeItem(window, "stageTemplatePreview"), "stageText_clock"));
        QVERIFY(themeItem(window, "stageCaption_clock")->property("text").toString().endsWith("hidden"));
        click(window, themeItem(window, "templateObjectVisibility_clock"));
        QTRY_VERIFY(findItem(themeItem(window, "stageTemplatePreview"), "stageText_clock"));

        title = themeItem(window, "templateObject_title");
        QTest::mouseDClick(window, Qt::LeftButton, {}, title->mapToScene(QPointF(20, title->height() / 2)).toPoint());
        QQuickItem *rename = nullptr;
        QTRY_VERIFY((rename = themeItem(window, "templateObjectRename_title")) && rename->hasActiveFocus());
        for (const QChar c : QStringLiteral("Song"))
            QTest::keyClick(window, c.toLatin1());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(editor->regionName(), QStringLiteral("Song"));
        QCOMPARE(editor->regionId(), QStringLiteral("title"));

        // A rename open while an undo from the menu bar reorders the rows is saved to the box
        // that was double-clicked, not the one that moves into its row.
        editor->selectRegion("clock");
        editor->moveRegion(-1);
        QCOMPARE(regionIds(*editor), (QStringList{"group", "clock", "title", "current", "next"}));
        QQuickItem *clockRow = nullptr;
        QTRY_VERIFY((clockRow = themeItem(window, "templateObject_clock")));
        QTest::mouseDClick(window, Qt::LeftButton, {}, clockRow->mapToScene(QPointF(20, clockRow->height() / 2)).toPoint());
        QTRY_VERIFY((rename = themeItem(window, "templateObjectRename_clock")) && rename->hasActiveFocus());
        for (const QChar c : QStringLiteral("Time"))
            QTest::keyClick(window, c.toLatin1());
        editor->undo();
        QCOMPARE(regionIds(*editor), (QStringList{"group", "title", "clock", "current", "next"}));
        auto nameOf = [editor](const QString &id) {
            for (const QVariant &r : editor->regions()) {
                if (r.toMap().value("id") == id)
                    return r.toMap().value("name").toString();
            }
            return QString();
        };
        QTRY_COMPARE(nameOf("clock"), QStringLiteral("Time"));
        QCOMPARE(nameOf("title"), QStringLiteral("Song"));

        // After a drag up one row, "current" no longer draws under the clock box.
        QCOMPARE(regionIds(*editor), (QStringList{"group", "title", "clock", "current", "next"}));
        QQuickItem *current = themeItem(window, "templateObject_current");
        QVERIFY(current);
        const QPoint from = current->mapToScene(QPointF(30, current->height() / 2)).toPoint();
        const QPoint to = from - QPoint(0, int(current->height()));
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QTRY_COMPARE(regionIds(*editor), (QStringList{"group", "title", "current", "clock", "next"}));
        QCOMPARE(editor->regionId(), QStringLiteral("current"));
    }

    // In an Objects list long enough to scroll, a row drag still moves the box, not the list (#522).
    void aRowDragReordersALongObjectsList()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        for (int i = 0; i < 5; ++i)
            editor->addRegion("fixed_text");
        QCOMPARE(editor->regions().size(), 10);
        QQuickItem *list = nullptr;
        QTRY_VERIFY((list = themeItem(window, "templateObjectsList")) && list->height() > 0);
        window->grabWindow();
        QVERIFY2(list->property("contentHeight").toReal() > list->height(), "the list doesn't scroll");
        QCOMPARE(list->property("contentY").toReal(), 0.0);

        const QStringList before = regionIds(*editor);
        QQuickItem *title = themeItem(window, "templateObject_title");
        QVERIFY(title);
        const QPoint from = title->mapToScene(QPointF(30, title->height() / 2)).toPoint();
        const QPoint to = from + QPoint(0, int(title->height()));
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QStringList expected = before;
        expected.move(1, 2);
        QTRY_COMPARE(regionIds(*editor), expected);
        QCOMPARE(list->property("contentY").toReal(), 0.0);
    }

    // A group pill sets its own text color and has no outline, so a note explaining why replaces
    // those controls (#519).
    void aPillBoxShowsWhyItHasNoTextColor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        openTab(window, 2);
        editor->selectRegion("group");
        QQuickItem *note = nullptr;
        QTRY_VERIFY((note = themeItem(window, "textColorNote")) && note->isVisible());
        QVERIFY(!themeItem(window, "textColorRow")->isVisible());
        QVERIFY(!themeItem(window, "outlineSectionHeader")->isVisible());

        editor->selectRegion("title");
        QTRY_VERIFY(themeItem(window, "textColorRow")->isVisible());
        QVERIFY(themeItem(window, "outlineSectionHeader")->isVisible());
        QVERIFY(!note->isVisible());
    }

    // A box at the screen's edge keeps its handles and caption visible on the pasteboard (#522).
    // A stage template shows the safe area that the align buttons use, and the user can set it.
    void theStageCanvasShowsItsEdgesAndSafeArea()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        editor->selectRegion("group");
        editor->setStyle(map("{'frame': {'x': 0, 'y': 0}}"));
        QVERIFY(editor->warnings().isEmpty());

        auto *pasteboard = themeItem(window, "canvasViewport");
        auto *screen = themeItem(window, "templatePreview");
        QQuickItem *handle = nullptr;
        QTRY_VERIFY((handle = findItem(themeItem(window, "regionFrame"), "handle_nw")));
        window->grabWindow();
        QVERIFY(!sceneRect(screen).contains(sceneRect(handle)));
        QVERIFY(sceneRect(pasteboard).contains(sceneRect(handle)));
        auto *caption = themeItem(window, "stageCaption_group");
        QVERIFY(caption);
        QVERIFY(sceneRect(caption).bottom() <= sceneRect(screen).top() + 0.5);
        QVERIFY(sceneRect(pasteboard).contains(sceneRect(caption)));

        // A hidden box's outline and caption draw over the stage's opaque background, and a press
        // where no shown box covers it selects it.
        editor->selectRegion("clock");
        editor->setRegionHidden(true);
        editor->selectRegion("title");
        QQuickItem *clock = nullptr;
        QTRY_VERIFY((clock = themeItem(window, "stageBox_clock")) && clock->property("hidden").toBool());
        QQuickItem *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY2(drawnOver(clock, preview), "a hidden box is drawn under the stage preview");
        click(window, clock);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));

        // The guide draws on top of the stage's opaque background, not under it.
        auto *guide = themeItem(window, "canvasSafeAreaGuide");
        QVERIFY(guide && guide->isVisible());
        QVERIFY2(drawnOver(guide, preview), "the safe-area guide is drawn under the stage preview");
        openTab(window, 0);
        QQuickItem *sides = scrolledTo(window, themeItem(window, "safeAreaX"));
        QVERIFY(sides && sides->isVisible());
        QVERIFY(typeInto(window, sides, "5"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(editor->safeAreaX(), 0.05);
    }

    // Theme mode's box controls add, name, move and delete a lyrics template's text boxes (#397).
    // A stage box's source and clock controls stay hidden.
    void aLyricsTemplatesBoxControlsReachTheEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");

        QQuickItem *add = nullptr;
        QTRY_VERIFY((add = themeItem(window, "addBox")) && add->isVisible());
        QCOMPARE(add->property("tooltipText").toString(), QStringLiteral("Add text box"));
        QVERIFY(!themeItem(window, "regionSource")->isVisible());
        auto *remove = themeItem(window, "removeBox");
        QVERIFY(remove && !remove->isEnabled());   // "main" stays
        click(window, add);
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text"));
        QTRY_VERIFY(remove->isEnabled());

        auto *text = themeItem(window, "fixedText");
        QTRY_VERIFY(text->isVisible());   // adding a box opens the Box tab
        text->setProperty("text", "Sing along");
        QVERIFY(QMetaObject::invokeMethod(text, "textEdited"));
        QCOMPARE(editor->fixedText(), QStringLiteral("Sing along"));

        // A name being typed survives the last edit's save, and a button commits it.
        auto *name = themeItem(window, "regionName");
        QVERIFY(name);
        QCOMPARE(name->property("text").toString(), QStringLiteral("Text"));
        name->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        for (const char c : QByteArray("Label"))
            QTest::keyClick(window, c);
        editor->setStyle(map("{'color': '#ffcc00'}"));
        QVERIFY(editor->flush());
        QCOMPARE(name->property("text").toString(), QStringLiteral("Label"));

        auto *up = themeItem(window, "moveBoxUp");
        auto *down = themeItem(window, "moveBoxDown");
        QVERIFY(up && down);
        QTRY_VERIFY(up->isEnabled() && !down->isEnabled());
        click(window, up);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        QCOMPARE(editor->regionName(), QStringLiteral("Label"));
        QTRY_VERIFY(down->isEnabled() && !up->isEnabled());
        click(window, down);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // Picking another box commits the name being typed to the box it was typed for.
        name->forceActiveFocus();
        QVERIFY(QMetaObject::invokeMethod(name, "selectAll"));
        for (const char c : QByteArray("Footer"))
            QTest::keyClick(window, c);
        auto *panel = themeItem(window, "textStylePanel");
        QVERIFY(panel);
        QVERIFY(QMetaObject::invokeMethod(panel, "regionChosen", Q_ARG(QString, "main")));
        QCOMPARE(editor->regionId(), QStringLiteral("main"));
        QCOMPARE(editor->regions().last().toMap().value("name").toString(), QStringLiteral("Footer"));
        QTRY_COMPARE(name->property("text").toString(), QStringLiteral("Lyrics"));
        editor->selectRegion("text");

        click(window, remove);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // Edit Stage… (#559) picks the template, not a box, even if it was selected already with a box the
    // user picked earlier.
    void theEditStageButtonDisarmsTheDeleteKey()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        auto *stage = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        const auto forget = qScopeGuard([stage] { stage->choose({}); });
        stage->choose(editor->create("Band", "stage"));
        editor->addRegion("clock");
        const QStringList boxes = regionIds(*editor);
        window->grabWindow();
        click(window, themeItem(window, "regionFrame"));
        QVERIFY(themeItem(window, "themeView")->property("boxArmed").toBool());

        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "show")));
        click(window, findItem(window->contentItem(), "toolbarEditStageButton"));
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(regionIds(*editor), boxes);
    }

    // Delete or Backspace on the canvas removes the selected box, as the trash button does (#553).
    // The key doesn't remove a box that can't be removed. A key typed in a field goes to the field.
    void theDeleteKeyRemovesTheSelectedBox()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        const QString ours = editor->create("Ours");
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);

        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text"));
        click(window, frame);
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(regionIds(*editor), QStringList{"main"});

        // The key can't remove "main", so it removes nothing and logs no warning.
        QCOMPARE(editor->regionId(), QStringLiteral("main"));
        click(window, frame);
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
        QVERIFY(editor->warnings().isEmpty());

        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text"));
        openTab(window, 1);
        auto *name = themeItem(window, "regionName");
        QVERIFY(name);
        QTRY_VERIFY(name->isVisible());
        name->forceActiveFocus();
        QVERIFY(name->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Delete);      // nothing after the caret
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(name->property("text").toString(), QStringLiteral("Tex"));
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        // When a focused control doesn't accept the key, the view receives it.
        openTab(window, 2);
        auto *font = themeItem(window, "fontFamily");
        QVERIFY(font);
        font->forceActiveFocus();
        QVERIFY(font->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // The key pressed with a modifier belongs to another command and removes nothing.
        click(window, frame);
        QTest::keyClick(window, Qt::Key_Backspace, Qt::ControlModifier);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // Holding the key removes only the selected box. The box selected after it stays.
        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regions().size(), 3);
        click(window, frame);
        QTest::keyPress(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, {}, true);
        QCoreApplication::sendEvent(window, &repeat);
        QTest::keyRelease(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        // A second press leaves the box the removal selected: the user didn't pick it.
        QCOMPARE(editor->regionId(), QStringLiteral("text"));
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        // A box added with the removed box's id wasn't picked either.
        editor->addRegion("fixed_text");
        QTRY_COMPARE(editor->regionId(), QStringLiteral("text2"));
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text", "text2"}));
        editor->removeRegion();
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));

        // Opening a template selects its first box, which the user didn't pick, so the key
        // leaves it until a box is pressed.
        editor->moveRegion(-1);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        editor->create("Other");
        click(window, themeItem(window, "template_" + ours));
        QTRY_COMPARE(editor->templateId(), ours);
        QVERIFY(editor->regionRemovable());
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        // The template was picked, so the key asks about the template instead (#557).
        auto *confirm = window->findChild<QObject *>("confirmDeleteTemplate");
        QTRY_VERIFY(confirm->property("opened").toBool());
        QCOMPARE(confirm->property("title").toString(), QStringLiteral("Delete \"Ours\"?"));
        QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
        QTRY_VERIFY(!confirm->property("visible").toBool());
        const QString builtIn = builtInLyricsTemplateId().toString(QUuid::WithoutBraces);
        click(window, themeItem(window, "template_" + builtIn));
        QTRY_COMPARE(editor->templateId(), builtIn);
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!confirm->property("visible").toBool());
        QVERIFY(editor->setProperty("templateId", ours));
        click(window, themeItem(window, "duplicateTemplateButton"));
        QTRY_VERIFY(editor->templateId() != ours);
        QVERIFY(editor->regionRemovable());
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"text", "main"}));
        click(window, frame);
        click(window, themeItem(window, "template_" + editor->templateId()));   // already open
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // Changing tabs, or opening or closing the sample text, disarms the Delete key: the user has moved
    // on from the box. Picking a box also leaves the Template tab, and that keeps the key armed.
    void aTabOrDrawerChangeDisarmsTheDeleteKey()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        editor->addRegion("fixed_text");
        const QStringList both{"main", "text"};
        QCOMPARE(regionIds(*editor), both);
        auto *toggle = themeItem(window, "sampleTextToggle");
        auto *inspector = themeItem(window, "templateInspector");
        QVERIFY(toggle && inspector);

        const auto pickThen = [&](const std::function<void()> &change) {
            click(window, themeItem(window, "templateObject_text"));
            change();
            QTest::keyClick(window, Qt::Key_Delete);
        };
        pickThen([&] { openTab(window, 1); });
        QCOMPARE(regionIds(*editor), both);
        pickThen([&] { click(window, toggle); });   // opens the drawer
        QCOMPARE(regionIds(*editor), both);
        pickThen([&] { click(window, toggle); });   // closes it
        QCOMPARE(regionIds(*editor), both);

        openTab(window, 0);
        pickThen([&] { QCOMPARE(inspector->property("tab").toString(), QStringLiteral("box")); });
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // The clock format controls call the editor, show only for a clock box, and update the
    // preview's clock (#394).
    void theClockControlsReachTheEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        openTab(window, 1);
        editor->selectRegion("title");
        QQuickItem *hours = nullptr;
        QTRY_VERIFY((hours = themeItem(window, "clockHoursChoice")));
        QVERIFY(!hours->isVisible());
        editor->selectRegion("clock");
        QTRY_VERIFY(hours->isVisible());

        hours->setProperty("currentIndex", 0);
        QMetaObject::invokeMethod(hours, "activated", Q_ARG(int, 0));
        QCOMPARE(editor->clockFormat().value("twelveHour").toBool(), true);
        auto *amPm = themeItem(window, "clockAmPm");
        QVERIFY(amPm);
        QTRY_VERIFY(amPm->isEnabled());
        click(window, amPm);
        QCOMPARE(editor->clockFormat().value("amPm").toBool(), false);
        auto *seconds = themeItem(window, "clockSeconds");
        QVERIFY(seconds);
        click(window, seconds);
        QCOMPARE(editor->clockFormat().value("seconds").toBool(), false);

        // 12-hour with no AM/PM and no seconds: "1:05".
        auto *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY(preview);
        static const QRegularExpression shortClock(QStringLiteral("^(1[0-2]|[1-9]):[0-5][0-9]$"));
        QTRY_VERIFY2(shortClock.match(findItem(preview, "stageText_clock")->property("text").toString()).hasMatch(),
                     qPrintable(findItem(preview, "stageText_clock")->property("text").toString()));

        hours->setProperty("currentIndex", 1);
        QMetaObject::invokeMethod(hours, "activated", Q_ARG(int, 1));
        QCOMPARE(editor->clockFormat().value("twelveHour").toBool(), false);
        QTRY_VERIFY(!amPm->isEnabled());   // a 24-hour clock has no AM/PM
    }

    // Edits in the background swatch and the fixed-text field update the editor. The text field shows
    // only for a fixed-text box, and the preview draws both (#395).
    void theBackgroundAndFixedTextControlsReachTheEditor()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");

        QQuickItem *swatch = nullptr;
        QTRY_VERIFY((swatch = themeItem(window, "stageBackgroundSwatch")));
        QTRY_VERIFY(swatch->isVisible());
        auto *dialog = window->findChild<QObject *>("stageBackgroundDialog");
        QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(swatch, "clicked"));
        dialog->setProperty("selectedColor", QColor("#336699"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(editor->backgroundColor(), QStringLiteral("#336699"));
        auto *preview = themeItem(window, "stageTemplatePreview");
        QVERIFY(preview);
        QTRY_COMPARE(findItem(preview, "stageBackground")->property("color").value<QColor>(), QColor("#336699"));

        openTab(window, 1);
        editor->selectRegion("title");
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = themeItem(window, "fixedText")));
        QVERIFY(!field->isVisible());
        editor->addRegion("fixed_text");
        QTRY_VERIFY(field->isVisible());
        QCOMPARE(field->property("text").toString(), QStringLiteral("Text"));
        field->setProperty("text", "NEXT");
        QVERIFY(QMetaObject::invokeMethod(field, "textEdited"));
        QCOMPARE(editor->fixedText(), QStringLiteral("NEXT"));
        QTRY_COMPARE(findItem(preview, "stageText_fixed_text")->property("text").toString(), QStringLiteral("NEXT"));
    }

    // #217 review: pressing another box takes focus out of a field first, so a value being typed
    // lands on the box it was typed for, and the next Enter can't apply it to the other box.
    void aValueBeingTypedStaysWithItsBox()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        QCOMPARE(editor->regionId(), QStringLiteral("group"));
        const QRectF nextBefore = frameOf(editor, "next");
        openTab(window, 1);
        QVERIFY(typeInto(window, themeItem(window, "boxStepper_x"), "576"));   // 30% of 1920
        click(window, themeItem(window, "stageBox_next"));
        QCOMPARE(editor->regionId(), QStringLiteral("next"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(frameOf(editor, "group").x(), 0.3);
        QCOMPARE(frameOf(editor, "next"), nextBefore);
    }

    // A stage box and its text follow a drag before the template changes, once, on release (#200).
    void aStageBoxDragPreviewsUntilRelease()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Band", "stage");
        QQuickItem *box = nullptr;
        QTRY_VERIFY((box = themeItem(window, "stageBox_clock")) && box->width() > 0);
        QQuickItem *text = themeItem(window, "stageText_clock");
        auto *canvas = themeItem(window, "templatePreview");
        QVERIFY(text && canvas);
        const QRectF before = frameOf(editor, "clock");
        const qreal boxX = box->mapToScene(QPointF(0, 0)).x();
        const qreal textX = text->mapToScene(QPointF(0, 0)).x();

        QSignalSpy edits(editor, &TemplateEditor::historyChanged);
        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        const QPoint to = from + QPoint(-int(canvas->width() / 10), 0);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QCOMPARE(editor->regionId(), QStringLiteral("clock"));
        for (int i = 1; i <= 5; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 5);
        QTRY_VERIFY(box->mapToScene(QPointF(0, 0)).x() < boxX - 10);
        QVERIFY(text->mapToScene(QPointF(0, 0)).x() < textX - 10);
        QCOMPARE(edits.count(), 0);
        QCOMPARE(frameOf(editor, "clock"), before);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(edits.count(), 1);   // not templateChanged: the delayed save emits that too (#527)
        QVERIFY(qAbs(frameOf(editor, "clock").x() - (before.x() - 0.1)) < 0.01);
    }

    // Choosing another box mid-drag cancels the drag: nothing moves on release.
    void choosingAnotherBoxMidDragCancelsIt()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        createLaidOut(window, editor, "Band", "stage");
        QQuickItem *box = nullptr;
        QTRY_VERIFY((box = themeItem(window, "stageBox_next")) && box->width() > 0);
        auto *frame = themeItem(window, "regionFrame");
        QVERIFY(frame);
        const QRectF next = frameOf(editor, "next");
        const QRectF current = frameOf(editor, "current");

        const QPoint from = box->mapToScene(QPointF(box->width() / 2, box->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        QTest::mouseMove(window, from + QPoint(20, 10));
        QTest::mouseMove(window, from + QPoint(40, 20));
        QTRY_VERIFY(frame->property("dragging").toBool());
        editor->selectRegion("current");
        QVERIFY(!frame->property("dragging").toBool());
        QTest::mouseRelease(window, Qt::LeftButton, {}, from + QPoint(40, 20));
        QCOMPARE(frameOf(editor, "next"), next);
        QCOMPARE(frameOf(editor, "current"), current);
    }

    // #217 review: a box inside the selected one can still be picked and dragged; a press
    // goes to the smallest box under it.
    void aBoxInsideTheSelectedOneCanBePicked()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Band", "stage");
        editor->addRegion("notes");   // lands inside "current"
        editor->selectRegion("current");
        const QRectF current = frameOf(editor, "current");
        QVERIFY(current.contains(frameOf(editor, "notes")));

        QQuickItem *notes = nullptr;
        QTRY_VERIFY((notes = themeItem(window, "stageBox_notes")));
        click(window, notes);
        QCOMPARE(editor->regionId(), QStringLiteral("notes"));

        // Back to the outer box by pressing it outside the inner one.
        auto *canvas = themeItem(window, "templatePreview");
        QVERIFY(canvas);
        const QPoint outer = canvas->mapToScene(QPointF(canvas->width() * (current.x() + 0.05),
                                                        canvas->height() * (current.y() + 0.05))).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, {}, outer);
        QCOMPARE(editor->regionId(), QStringLiteral("current"));

        // A drag starting on the inner box moves it, not the selected outer one.
        const QRectF notesBefore = frameOf(editor, "notes");
        const QPoint from = notes->mapToScene(QPointF(notes->width() / 2, notes->height() / 2)).toPoint();
        const QPoint to = from + QPoint(int(canvas->width() / 10), 0);
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(editor->regionId(), QStringLiteral("notes"));
        QCOMPARE(frameOf(editor, "current"), current);
        QVERIFY2(qAbs(frameOf(editor, "notes").x() - (notesBefore.x() + 0.1)) < 0.01,
                 qPrintable(QString::number(frameOf(editor, "notes").x())));

        // Size decides, not list order: a later, larger box over an earlier one leaves the
        // earlier one pickable.
        editor->setStyle(map("{'frame': {'x': 0, 'y': 0.6, 'w': 1, 'h': 0.4}}"));
        QVERIFY(frameOf(editor, "notes").contains(frameOf(editor, "next")));
        click(window, themeItem(window, "stageBox_next"));
        QCOMPARE(editor->regionId(), QStringLiteral("next"));
    }

    // The three panes fit the window side by side, down to its smallest width (#554). Every control
    // fits its pane (#165). The sidebar and the outputs rail are hidden to make room.
    void theLayoutFitsBetween900And1280_data()
    {
        QTest::addColumn<int>("windowWidth");
        QTest::newRow("900") << 900;
        QTest::newRow("1150") << 1150;
        QTest::newRow("1280") << 1280;
    }

    void theLayoutFitsBetween900And1280()
    {
        QFETCH(int, windowWidth);
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        window->resize(windowWidth, 800);
        QTRY_COMPARE(window->width(), windowWidth);
        auto *editor = window->findChild<TemplateEditor *>();
        for (const QString &hidden : {"sidebar", "rightRail", "toggleRightRail"}) {
            auto *item = window->findChild<QQuickItem *>(hidden);
            QVERIFY2(item && !item->isVisible(), qPrintable(hidden));
        }
        auto *view = window->findChild<QQuickItem *>("themeView");
        auto *left = themeItem(window, "templateListPane");
        auto *canvas = themeItem(window, "templateCanvas");
        auto *right = themeItem(window, "templateInspector");
        QVERIFY(editor && view && left && canvas && right);
        editor->create("Ours");
        // The split view lays out on its own polish, after the window's resize arrives.
        QTRY_COMPARE(qRound(sceneRect(view).width()), windowWidth);
        window->grabWindow();   // runs the layouts' polish
        const auto placed = [&] {
            return QStringLiteral("panes at %1..%2, %3..%4, %5..%6")
                .arg(sceneRect(left).left()).arg(sceneRect(left).right()).arg(sceneRect(canvas).left())
                .arg(sceneRect(canvas).right()).arg(sceneRect(right).left()).arg(sceneRect(right).right());
        };
        QVERIFY2(sceneRect(left).right() <= sceneRect(canvas).left() && sceneRect(canvas).right() <= sceneRect(right).left()
                     && sceneRect(right).right() <= windowWidth + 0.5, qPrintable(placed()));
        QVERIFY2(canvas->width() >= 380, qPrintable(placed()));

        const auto fits = [&](QQuickItem *pane, const QStringList &names) {
            QList<QQuickItem *> items;
            for (const QString &name : names)
                items << findItem(pane, name);
            for (qsizetype i = 0; i < items.size(); ++i) {
                QVERIFY2(items[i], qPrintable(names[i]));
                const QRectF r = sceneRect(items[i]), p = sceneRect(pane);
                QVERIFY2(r.width() > 20 && r.left() >= p.left() - 0.5 && r.right() <= p.right() + 0.5,
                         qPrintable(names[i] + QStringLiteral(" at %1..%2, the pane %3..%4")
                                    .arg(r.left()).arg(r.right()).arg(p.left()).arg(p.right())));
                for (qsizetype j = 0; j < i; ++j)
                    QVERIFY2(!r.intersects(sceneRect(items[j])), qPrintable(names[i] + " overlaps " + names[j]));
            }
        };
        fits(left, {"newLowerThirdTemplateButton", "duplicateLowerThirdTemplateButton", "deleteLowerThirdTemplateButton",
                    "addBox", "moveBoxUp", "moveBoxDown", "removeBox"});
        const QList<QStringList> tabs{
            {"templateName", "templateBackground", "safeAreaX", "safeAreaY", "contentTransition", "backgroundTransition", "creditSlides"},
            {"regionName", "alignBox_left", "alignBox_bottom", "boxStepper_x", "boxStepper_y", "boxStepper_w", "boxStepper_h"},
            {"copyStyleButton", "pasteStyleButton", "fontFamily", "formatBoldButton", "typographySettingsButton",
             "textHAlignControl", "textVAlignControl"}};
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        for (int tab = 0; tab < tabs.size(); ++tab) {
            openTab(window, tab);
            window->grabWindow();
            fits(right, tabs[tab]);
            if (QTest::currentTestFailed())
                return;
            if (!dir.isEmpty())
                window->grabWindow().save(dir + QStringLiteral("/theme-mode-%1-tab%2.png").arg(windowWidth).arg(tab));
        }
    }

    // A header opens and closes its kind (#554). New works while the kind is closed. A click on a row
    // selects its template.
    void theTemplateListFoldsByKind()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *rows = themeItem(window, "titleTemplateList");
        auto *header = themeItem(window, "titleTemplateHeader");
        QVERIFY(editor && rows && header);
        QVERIFY(themeItem(window, "templateList")->isVisible());   // the selected template's kind
        QVERIFY(!rows->isVisible());
        click(window, header);
        QTRY_VERIFY(rows->isVisible());
        click(window, themeItem(window, "titleTemplate_" + idText(builtInTitleTemplateId())));
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));
        click(window, header);
        QTRY_VERIFY(!rows->isVisible());
        QCOMPARE(editor->templateId(), idText(builtInTitleTemplateId()));

        // A disabled button does nothing, and the click doesn't reach the header under it.
        auto *remove = themeItem(window, "deleteTitleTemplateButton");
        QVERIFY(remove && !remove->isEnabled());   // a built-in is selected
        click(window, remove);
        QVERIFY(!editor->openKinds().contains("title"));

        click(window, themeItem(window, "newTitleTemplateButton"));
        QCOMPARE(editor->name(), QStringLiteral("New title template"));
        QTRY_VERIFY(rows->isVisible());
        QVERIFY(themeItem(window, "titleTemplate_" + editor->templateId())->isVisible());
    }

    // The Template tab has the template's controls (#554). The Box and Text tabs have the selected
    // box's controls.
    // Picking a box while the Template tab is open switches to Box or Text, whichever was used last.
    // New goes back to the Template tab.
    void eachInspectorTabShowsItsControls()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        const QStringList controls{"templateName", "regionName", "fontFamily"};
        const auto shown = [&] {
            window->grabWindow();
            QStringList names;
            for (const QString &name : controls) {
                if (themeItem(window, name)->isVisible())
                    names << name;
            }
            return names;
        };
        QCOMPARE(shown(), QStringList{"templateName"});

        click(window, themeItem(window, "templateObject_main"));
        QCOMPARE(shown(), QStringList{"fontFamily"});
        QVERIFY(!themeItem(window, "templateObjectVisibility_main")->isVisible());   // only the stage hides boxes
        openTab(window, 1);
        QCOMPARE(shown(), QStringList{"regionName"});
        openTab(window, 0);
        QCOMPARE(shown(), QStringList{"templateName"});
        click(window, themeItem(window, "regionFrame"));
        QCOMPARE(shown(), QStringList{"regionName"});
        click(window, themeItem(window, "newTemplateButton"));
        QCOMPARE(shown(), QStringList{"templateName"});
    }

    // Adding a box opens the Box tab on it. A refused add doesn't change the tab, since the old box is
    // still selected.
    void onlyAnAddedBoxOpensTheBoxTab()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        while (editor->regions().size() < templatelimits::kRegions - 1)
            editor->addRegion("fixed_text");
        auto *inspector = themeItem(window, "templateInspector");
        QVERIFY(inspector);
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("template"));
        click(window, themeItem(window, "addBox"));
        QCOMPARE(editor->regions().size(), templatelimits::kRegions);
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("box"));

        openTab(window, 0);
        click(window, themeItem(window, "addBox"));
        QCOMPARE(editor->regions().size(), templatelimits::kRegions);
        QVERIFY(!editor->warnings().isEmpty());
        QCOMPARE(inspector->property("tab").toString(), QStringLiteral("template"));
    }

    // Changing tabs applies a value being typed in the tab that hides.
    void aValueBeingTypedIsAppliedWhenItsTabCloses()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        editor->create("Ours");
        QVERIFY(typeInto(window, themeItem(window, "safeAreaX"), "7"));
        openTab(window, 2);
        QCOMPARE(editor->safeAreaX(), 0.07);
    }

    void theInspectorsShowButtonReturnsToShow()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        click(window, themeItem(window, "editBackToShow"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QTRY_VERIFY(window->findChild<QQuickItem *>("sidebar")->isVisible());
        QVERIFY(window->findChild<QQuickItem *>("rightRail")->isVisible());
    }

    // The canvas pans when it's zoomed in, but a press on a box drags the box (#554).
    void aStageBoxDragsOnAZoomedCanvas()
    {
        QQuickWindow *window = themeMode();
        QVERIFY(window);
        auto *editor = window->findChild<TemplateEditor *>();
        auto *canvas = themeItem(window, "templateCanvas");
        auto *viewport = themeItem(window, "canvasViewport");
        QVERIFY(editor && canvas && viewport);
        editor->create("Band", "stage");
        editor->selectRegion("next");
        editor->setStyle(map("{'frame': {'x': 0.1, 'y': 0.1, 'w': 0.1, 'h': 0.1}}"));
        canvas->setProperty("zoomScale", 1.0);
        QTRY_VERIFY(viewport->property("interactive").toBool());
        window->grabWindow();
        const QPointF panned(viewport->property("contentX").toReal(), viewport->property("contentY").toReal());
        const QPoint from = themeItem(window, "stageBox_next")->mapToScene(QPointF(60, 30)).toPoint();
        QVERIFY(sceneRect(viewport).contains(from));
        QTest::mousePress(window, Qt::LeftButton, Qt::AltModifier, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseEvent(QTest::MouseMove, window, Qt::NoButton, Qt::AltModifier, from + QPoint(96, 0) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::AltModifier, from + QPoint(96, 0));
        QVERIFY2(qAbs(frameOf(editor, "next").x() - 0.15) < 0.002, qPrintable(QString::number(frameOf(editor, "next").x())));
        QCOMPARE(QPointF(viewport->property("contentX").toReal(), viewport->property("contentY").toReal()), panned);
    }

private:
    // List delegates have no QObject parent, so they're found through the item tree.
    static QQuickItem *findItem(QQuickItem *item, const QString &name)
    {
        if (item->objectName() == name)
            return item;
        for (QQuickItem *child : item->childItems()) {
            if (QQuickItem *found = findItem(child, name))
                return found;
        }
        return nullptr;
    }

    static QRectF frameOf(TemplateEditor *editor, const QString &regionId)
    {
        for (const QVariant &r : editor->regions()) {
            if (r.toMap().value("id").toString() == regionId)
                return r.toMap().value("style").value<RegionStyle>().frame;
        }
        return {};
    }

    // Creates a template and lays the window out. The canvas moves when the built-in template's note
    // disappears, so a test that uses positions on the canvas must call this first.
    static void createLaidOut(QQuickWindow *window, TemplateEditor *editor, const QString &name,
                              const QString &kind = QStringLiteral("lyrics"))
    {
        editor->create(name, kind);
        window->grabWindow();
    }

    // Lays the window out first (grabWindow runs the layouts' polish), so a row just added is
    // where it's drawn.
    static void click(QQuickWindow *window, QQuickItem *item)
    {
        QVERIFY(item);
        window->grabWindow();
        QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }

    // Types `text` into a VStepper's text field to replace its contents. The field keeps focus afterward.
    // Returns the field.
    static QQuickItem *typeInto(QQuickWindow *window, QQuickItem *stepper, const QString &text)
    {
        auto *input = stepper ? findItem(stepper, QStringLiteral("valueInput")) : nullptr;
        if (!input)
            return nullptr;
        input->forceActiveFocus();
        if (!input->hasActiveFocus())
            return nullptr;
        QMetaObject::invokeMethod(input, "selectAll");
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
        return input->property("text").toString() == text ? input : nullptr;
    }

    // Opens the inspector tab at `index` in Theme mode. 0 is Template, 1 is Box and 2 is Text.
    static void openTab(QQuickWindow *window, int index)
    {
        QVERIFY(QMetaObject::invokeMethod(themeItem(window, QStringLiteral("inspectorTabs")), "activated", Q_ARG(int, index)));
    }

    // Scrolls `item`'s inspector tab until `item` is at the top, or as far as the tab can scroll.
    static QQuickItem *scrolledTo(QQuickWindow *window, QQuickItem *item)
    {
        QQuickItem *flickable = item;
        while (flickable && !flickable->inherits("QQuickFlickable"))
            flickable = flickable->parentItem();
        auto *content = flickable ? flickable->property("contentItem").value<QQuickItem *>() : nullptr;
        if (!content)
            return nullptr;
        window->grabWindow();   // lays the tab out
        const qreal bottom = std::max(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        flickable->setProperty("contentY", std::clamp(item->mapToItem(content, QPointF(0, 0)).y(), 0.0, bottom));
        return item;
    }

    // Whether `upper` is drawn over `lower`. This compares the two ancestors that are siblings.
    static bool drawnOver(QQuickItem *upper, QQuickItem *lower)
    {
        QList<QQuickItem *> above;
        for (QQuickItem *i = upper; i; i = i->parentItem())
            above.prepend(i);
        QList<QQuickItem *> below;
        for (QQuickItem *i = lower; i; i = i->parentItem())
            below.prepend(i);
        qsizetype n = 0;
        while (n < above.size() && n < below.size() && above[n] == below[n])
            ++n;
        if (n == 0 || n >= above.size() || n >= below.size())
            return false;   // one holds the other, or they share nothing
        const QList<QQuickItem *> siblings = above[n]->parentItem()->childItems();
        return above[n]->z() > below[n]->z()
            || (above[n]->z() == below[n]->z() && siblings.indexOf(above[n]) > siblings.indexOf(below[n]));
    }

    static QRectF sceneRect(QQuickItem *item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }

    // An item of Theme mode's, by objectName. Searched from the view, not the window: Edit
    // mode has the same style controls and names.
    static QQuickItem *themeItem(QQuickWindow *window, const QString &name)
    {
        QQuickItem *view = findItem(window->contentItem(), QStringLiteral("themeView"));
        return view ? findItem(view, name) : nullptr;
    }

    // The operator window in Theme mode, or null.
    QQuickWindow *themeMode()
    {
        m_engine->loadFromModule("Visualis.Ui", "Main");
        auto *window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            return nullptr;
        QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "theme"));
        window->grabWindow();   // lays the panes out where the sidebar and the rail were
        return window->property("mode").toString() == QStringLiteral("theme") ? window : nullptr;
    }

    // The stored copy of the template being edited.
    Template stored() const { return m_templates->templates().value(QUuid::fromString(m_editor->templateId())); }
    RegionStyle storedStyle() const { return stored().regions.value(0).style; }
    RegionStyle styleOf(const QString &id) const { return m_templates->templates().value(QUuid::fromString(id)).regions.value(0).style; }

    QTemporaryDir m_dir;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<TemplateEditor> m_editor;
    SongLibrary *m_songs = nullptr;
    TemplateLibrary *m_templates = nullptr;
    LiveState *m_live = nullptr;
};

QTEST_MAIN(TemplateEditorTest)
#include "tst_templateeditor.moc"
