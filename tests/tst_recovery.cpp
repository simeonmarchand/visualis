#include "live/livejournal.h"
#include "live/livestate.h"
#include "library/songlibrary.h"
#include "template/templatejson.h"
#include "live/recovery.h"
#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "template/overrides.h"

#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include "childprocess.h"

using namespace visualis;

namespace {

// A song taken live from the library, through the built-in template.
LiveItem libraryItem(const Song &song, const QUuid &arrangement = {})
{
    return liveSong(song, arrangement, templateSet({}), {});
}

LiveItem mediaItem(const QUuid &asset, const QString &title = QStringLiteral("Countdown"),
                   const TemplateSet &templates = templateSet({}), const QJsonObject &overrides = {})
{
    ServiceItem item{QUuid::createUuid(), ServiceItem::Kind::Media, title, asset, {}, {}, {}, {}, {}, overrides, {}};
    return liveItem(item, std::nullopt, templates, {});
}

Song sample()
{
    Song s;
    s.id = QUuid::createUuid();
    s.title = "Joy to the World";   // public domain
    s.groups = {
        Group{QUuid::createUuid(), "Verse 1", "#0078cc", {"Joy to the world", "Let earth receive her King"}},
        Group{QUuid::createUuid(), "Chorus", "#cc004f", {"And heaven and nature sing"}},
    };
    return s;
}

// A stored template, as TemplateLibrary loads it.
Template stored(const QString &font)
{
    Template t = builtInLyricsTemplate();
    t.id = QUuid::createUuid();
    t.name = font;
    t.regions[0].style.fontFamily = font;
    t.transitions.content = {TransitionKind::Fade, 250};
    return *templateFromJson(templateToJson(t)).tmpl;
}

// One group of `slides` slides, played `steps` times: structurally small, huge expanded.
Song repeated(int slides, int steps)
{
    Song s;
    s.title = "Huge";
    QStringList text;
    for (int i = 0; i < slides; ++i)
        text << QString::number(i);
    s.groups = {Group{QUuid::createUuid(), "Verse", "", text}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", QList<QUuid>(steps, s.groups[0].id), {}}};
    return s;
}

// Two slides (public domain).
const char *kLyrics = "Verse 1\nJoy to the world\n\nChorus\nAnd heaven and nature sing\n";

// The child side of the --crash-live test: opens the library in argv[2], takes a song live
// with the journal in argv[3] running, says "live <song id>", and waits to be killed.
int crashLiveChild(char **argv)
{
    SongLibrary songs;
    if (!songs.openLibrary(QString::fromLocal8Bit(argv[2])) || !songs.createFromPaste("Joy to the World", kLyrics))
        return 1;
    const std::optional<Song> song = songs.loadSong(QUuid::fromString(songs.selectedId()));
    LiveState live;
    Recovery recovery;
    recovery.start(QString::fromLocal8Bit(argv[3]), &live);
    if (!song || !live.show(libraryItem(*song), 1))
        return 1;
    return childprocess::readyUntilParentGoes("live", songs.selectedId().toUtf8());
}

} // namespace

// A "crash" here is a Recovery that never gets finish(): the next one finds its journal.
class RecoveryTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(m_dir.isValid()); m_path = m_dir.filePath(QString("journal-%1.json").arg(++m_n)); }

    void aFirstStartRestoresNothing()
    {
        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start(m_path, &live));
        QVERIFY(recovery.message().isEmpty());
        QVERIFY(!QFile::exists(m_path));   // nothing live yet
    }

    void everyChangeIsJournaled()
    {
        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        live.show(libraryItem(sample()), 0);
        QCOMPARE(readJournal(m_path).snapshot->slideIndex, 0);
        live.next();
        QCOMPARE(readJournal(m_path).snapshot->slideIndex, 1);
        live.clearText();
        QVERIFY(readJournal(m_path).snapshot->textCleared);
    }

    // A macro (#428) writes the journal once, after its last step, so the journal never holds a partly run macro.
    void aMacroIsJournaledOnce()
    {
        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        const Prop one{.id = QUuid::createUuid(), .name = "One", .text = "One"}, two{.id = QUuid::createUuid(), .name = "Two", .text = "Two"};
        live.props()->setSaved({one, two});
        int steps = 0;
        connect(live.props(), &PropState::changed, this, [&] {   // after Recovery has heard of the step
            ++steps;
            QVERIFY2(!QFile::exists(m_path), "the journal was written between two steps");
        });
        int sent = 0;
        connect(&live, &LiveState::changed, this, [&] { ++sent; });
        const auto id = [](const Prop &p) { return p.id.toString(QUuid::WithoutBraces); };
        runMacro(live, Macro{.id = QUuid::createUuid(), .name = "Props", .steps = {{"show_prop", id(one)}, {"show_prop", id(two)}}});
        QCOMPARE(steps, 2);
        QCOMPARE(sent, 1);
        const SnapshotResult journal = readJournal(m_path);
        QVERIFY(journal.snapshot);
        QCOMPARE(journal.snapshot->props.size(), 2);
    }

    void afterACrashTheSameSlideComesBack()
    {
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(libraryItem(sample()), 0);
            live.next();
            live.next();
            live.clearBackground();
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.songTitle(), QStringLiteral("Joy to the World"));
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.currentText(), QStringLiteral("And heaven and nature sing"));
        QVERIFY(live.backgroundCleared());
        QVERIFY(recovery.message().contains("slide 3 of 3"));
        recovery.dismiss();
        QVERIFY(recovery.message().isEmpty());
    }

    // #360: a crash while black comes back black, with the slide still under it.
    void afterACrashTheCoverComesBack()
    {
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(libraryItem(sample()), 1);
            live.goToBlack();
            QCOMPARE(readJournal(m_path).snapshot->cover, LiveState::Cover::Black);
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QCOMPARE(live.slideIndex(), 1);
        QVERIFY2(recovery.message().contains("black"), qPrintable(recovery.message()));
    }

    // The stage message (#373) comes back for the time it had left, and the banner tells the operator.
    void afterACrashTheStageMessageComesBack()
    {
        const StageMessage wrapUp{QUuid::createUuid(), "Wrap up", 600};
        QDateTime clearsAt;
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.stageMessage()->setSaved({wrapUp});
            live.show(libraryItem(sample()), 1);
            live.stageMessage()->show(wrapUp.id);
            clearsAt = live.stageMessage()->live().clearsAt;
        }   // no finish(): the process died

        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.slideIndex(), 1);
            QCOMPARE(live.stageMessage()->live().message, wrapUp);
            QCOMPARE(live.stageMessage()->live().clearsAt, clearsAt);
            QVERIFY2(recovery.message().contains("stage message"), qPrintable(recovery.message()));
            live.stageMessage()->clear();
        }   // and died again with the message cleared

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QVERIFY(live.stageMessage()->text().isEmpty());
        QVERIFY(!recovery.message().contains("stage message"));
    }

    // Props (#376) are restored both with a slide and on their own, and the banner names them.
    void afterACrashThePropsComeBack()
    {
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.props()->setSaved({giving});
            live.props()->toggle(giving.id);
        }   // no finish(): the process died
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.props()->live().size(), 1);
            QCOMPARE(live.props()->live().first().prop, giving);
            QVERIFY2(recovery.message().contains("Back on a prop as of"), qPrintable(recovery.message()));
            live.show(libraryItem(sample()), 1);
        }
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.slideIndex(), 1);
            QCOMPARE(live.props()->live().size(), 1);
            QVERIFY2(recovery.message().contains(", with a prop up"), qPrintable(recovery.message()));
            live.clearAll();
        }
        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        QVERIFY(live.props()->live().isEmpty());
        QVERIFY(!recovery.message().contains("prop"));
    }

    void aStageMessageAloneComesBackUnlessItsTimeRanOut()
    {
        const StageMessage wrapUp{QUuid::createUuid(), "Wrap up", 0};
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.stageMessage()->setSaved({wrapUp});
            live.stageMessage()->show(wrapUp.id);
        }   // no finish(): the process died
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.stageMessage()->text(), "Wrap up");
            QVERIFY(!live.stageMessage()->live().clearsAt.isValid());
            QVERIFY2(recovery.message().contains("Back on the stage message"), qPrintable(recovery.message()));
        }

        LiveSnapshot ranOut;
        ranOut.savedAt = QDateTime::currentDateTimeUtc();
        ranOut.stageMessage = {{wrapUp.id, "Wrap up", 30}, ranOut.savedAt.addSecs(-1)};
        QVERIFY(writeJournal(m_path, ranOut));
        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start(m_path, &live));   // nothing left to come back to
        QVERIFY(live.stageMessage()->text().isEmpty());
        QVERIFY(recovery.message().isEmpty());
    }

    // #51: a crash mid-service comes back to the same item and slide, and Next carries on
    // into the next item once the service is open again.
    void afterACrashMidServiceTheSameItemComesBack()
    {
        Song second = sample();
        second.title = "O Come All Ye Faithful";
        const ServiceItem a{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", {}, {}, {}, {}, {}, {}, {}, {}};
        const ServiceItem b{QUuid::createUuid(), ServiceItem::Kind::Song, "O Come", {}, {}, {}, {}, {}, {}, {}, {}};
        const QList<LiveItem> items{liveItem(a, sample(), templateSet({}), {}), liveItem(b, second, templateSet({}), {})};
        const QUuid service = QUuid::createUuid();
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, items);
            QVERIFY(live.goToItem(0, 1));
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.serviceId(), service);
        QCOMPARE(live.itemId(), a.id);
        QCOMPARE(live.slideIndex(), 1);
        live.setService(service, items);   // the operator window opens the service again
        QCOMPARE(live.itemIndex(), 0);
        QVERIFY(live.next());
        QVERIFY(live.next());
        QCOMPARE(live.itemIndex(), 1);
        QCOMPARE(live.songTitle(), QStringLiteral("O Come All Ye Faithful"));
        QCOMPARE(readJournal(m_path).snapshot->item, b.id);
    }

    // #156: a crash after another service was opened brings back the live item's own service
    // as the live one, though the open one is the other: the banner still names it.
    void afterACrashTheLiveItemKeepsItsService()
    {
        const ServiceItem a{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", {}, {}, {}, {}, {}, {}, {}, {}};
        const ServiceItem other{QUuid::createUuid(), ServiceItem::Kind::Song, "Other", {}, {}, {}, {}, {}, {}, {}, {}};
        const QUuid sunday = QUuid::createUuid();
        const QUuid evening = QUuid::createUuid();
        const QList<LiveItem> eveningItems{liveItem(other, sample(), templateSet({}), {})};
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(sunday, {liveItem(a, sample(), templateSet({}), {})});
            QVERIFY(live.goToItem(0, 1));
            live.setService(evening, eveningItems);   // the operator opens Evening
            QVERIFY(live.goToSlide(2));   // and steps Sunday's song on
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        live.setService(evening, eveningItems);   // the operator window opens Evening again
        QCOMPARE(live.itemId(), a.id);
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.liveServiceIdString(), sunday.toString(QUuid::WithoutBraces));
    }

    // #109 with #25: a Visualis that's killed mid-service leaves its library lock behind. The
    // restart still opens the library, as main.cpp does, and the live song comes back from it.
    void afterAKillTheLibraryOpensAndTheLiveSongComesBack()
    {
        const QString folder = m_dir.filePath(QString("library-%1").arg(m_n));
        QProcess crashed;
        const std::optional<QByteArray> live = childprocess::start(crashed, {"--crash-live", folder, m_path}, "live");
        QVERIFY(live);
        const QString songId = QString::fromUtf8(*live);
        crashed.kill();   // SIGKILL: no destructors, no unlock, no finish()
        QVERIFY(crashed.waitForFinished(5000));
        QVERIFY(QFile::exists(QDir(folder).filePath("library.lock")));

        SongLibrary songs;
        QVERIFY2(songs.openLibrary(folder), qPrintable(songs.error()));
        LiveState restored;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &restored));
        QCOMPARE(restored.songId(), songId);
        songs.select(restored.songId());
        QCOMPARE(songs.selectedId(), songId);
        QCOMPARE(songs.selectedSlides().size(), 2);
    }

    // #93: what comes back is what was on screen, rendered again from the journal alone (the
    // library may not open): the item, its overrides, its template.
    void recoveryRendersTheSameItemFromTheJournalAlone()
    {
        const Template t = stored("Georgia");
        ServiceItem item{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", {}, {}, {}, {}, {}, {}, {}, {}};
        item.overrides = {{"template", t.id.toString(QUuid::WithoutBraces)},
                          {"regions", QJsonObject{{"main", QJsonObject{{"weight", 800}}}}}};
        item.customSequence = {"Intro", "Verse 1", "Chorus"};
        Song song = sample();
        song.groups[1].slideOverrides = {QJsonObject{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}}};
        const LiveItem shown = liveItem(item, song, templateSet({t}), {});
        const QUuid service = QUuid::createUuid();
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, {shown});
            QVERIFY(live.goToItem(0, 2));
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.serviceId(), service);
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Georgia"));
    }

    // #205: a scripture slide comes back from the journal alone: its passage, reference and
    // attribution are in the song the expansion made, so nothing is looked up again (no
    // network, no bibles.sqlite).
    void aScriptureSlideComesBackFromTheJournalAlone()
    {
        struct OneVerseAtATime : VerseSource {
            PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override
            {
                return {Passage{translation, ranges,
                                {Verse{"JHN", 3, 16, 16, false, "For God so loved the world",
                                       "For God so loved the <i>world</i>", false},
                                 Verse{"JHN", 3, 17, 17, false, "For God sent not his Son", "For God sent not his Son",
                                       false}}},
                        {}};
            }
        } source;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.title = item.body = QStringLiteral("John 3:16-17");
        RegionStyle style;
        style.maxSize = style.minSize = 0.1;
        const ScriptureExpansion expanded = expandScripture(item, source, {{"KJV", "KJV"}}, {}, style,
                                                            BudgetTextMeasure(30, 1, 0.1));
        QVERIFY(expanded.song && expanded.song->groups.size() == 2);
        const LiveItem shown = liveItem(item, expanded.song, templateSet({}), {});
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(QUuid::createUuid(), {shown});
            QVERIFY(live.goToItem(0, 1));
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.content().regions["reference"].text, QStringLiteral("John 3:17"));
        QCOMPARE(live.content().regions["attribution"].text, QStringLiteral("KJV"));
        QCOMPARE(live.item().templateId(), builtInScriptureTemplateId());
    }

    // #417: recovery restores a reading's reference template, so the reference shows as it did before.
    void aReadingsReferenceTemplateComesBack()
    {
        Template look = builtInScriptureTemplate();
        look.id = QUuid::createUuid();
        look.name = QStringLiteral("Lower left");
        look.region(QStringLiteral("reference"))->style.fontFamily = QStringLiteral("Menlo");
        look = *templateFromJson(templateToJson(look)).tmpl;
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.title = item.body = QStringLiteral("John 3:16");
        itempassage::setReferenceTemplate(item.passage, look.id);
        Song song;
        song.title = item.title;
        song.defaultTemplate = builtInScriptureTemplateId();
        song.groups = {Group{QUuid::createUuid(), "John 3:16", {}, {"16 For God so loved"}}};
        song.groups[0].regionText = {{"reference", "John 3:16"}, {"attribution", "KJV"}};
        const LiveItem shown = liveItem(item, song, templateSet({look}), {});
        QCOMPARE(shown.slides[0].content->regions["reference"].style.fontFamily, QStringLiteral("Menlo"));
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(QUuid::createUuid(), {shown});
            QVERIFY(live.goToItem(0, 0));
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content().regions["reference"].style.fontFamily, QStringLiteral("Menlo"));
    }

    // #531: a slide's own template comes back from the journal even though the library is gone.
    void aSlidesOwnTemplateComesBack()
    {
        const Template own = stored(QStringLiteral("Futura"));
        Song song = sample();
        song.groups[0].fitSlideOverrides();
        overrides::setTemplate(song.groups[0].slideOverrides[1], own.id);
        ServiceItem item{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = song.title, .ref = song.id};
        const LiveItem shown = liveItem(item, song, templateSet({own}), {});
        QCOMPARE(shown.slides[1].content->regions["main"].style.fontFamily, QStringLiteral("Futura"));
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(QUuid::createUuid(), {shown});
            QVERIFY(live.goToItem(0, 1));
        }   // no finish(): the process died

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Futura"));
    }

    void aLibrarySongComesBackInItsTemplate()
    {
        const Template t = stored("Avenir");
        Song song = sample();
        song.defaultTemplate = t.id;
        const LiveItem shown = liveSong(song, {}, templateSet({t}), {});
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(shown, 1);
        }
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Avenir"));
    }

    // #362: recovery restores the credit with the license it showed, using only the journal.
    void theCreditComesBackWithItsLicense()
    {
        Template t = stored("Avenir");
        t.creditSlides = CreditSlides::First;
        t.regions << creditRegion(t);
        t = *templateFromJson(templateToJson(t)).tmpl;   // as TemplateLibrary loads it
        Song song = sample();
        song.defaultTemplate = t.id;
        song.credits.ccliNumber = "1234567";
        const LiveItem shown = liveSong(song, {}, templateSet({t}), "7654321");
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(shown, 0);
        }
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content().regions["credit"].text,
                 QStringLiteral("Joy to the World\nCCLI Song # 1234567 · CCLI License # 7654321"));
    }

    // A ServiceItem::Kind::Text item carries its own content slide: its body text and style
    // come back from the journal alone, and the journal writes no heldContent.
    void aTextItemComesBackWithItsBodyAndStyleAndNoHeldContent()
    {
        const Template t = stored("Georgia");
        ServiceItem item{QUuid::createUuid(), ServiceItem::Kind::Text, "Welcome", {}, {}, {},
                         QStringLiteral("Welcome to church!\nGlad you're here."), {}, {}, {}, {}};
        item.overrides = {{"template", t.id.toString(QUuid::WithoutBraces)},
                          {"regions", QJsonObject{{"main", QJsonObject{{"weight", 800}, {"color", "#ffcc00"}}}}}};
        const LiveItem shown = liveItem(item, std::nullopt, templateSet({t}), {});
        const QUuid service = QUuid::createUuid();

        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, {shown});
            QVERIFY(live.goToItem(0));
            const SnapshotResult journal = readJournal(m_path);
            QVERIFY(journal.snapshot && !journal.snapshot->heldContent);
            QFile f(m_path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(!f.readAll().contains("heldContent"));
        }   // no finish(): crash

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.serviceId(), service);
        QCOMPARE(live.itemId(), item.id);
        QCOMPARE(live.songTitle(), QStringLiteral("Welcome"));
        QCOMPARE(live.slideIndex(), 0);
        QCOMPARE(live.currentText(), QStringLiteral("Welcome to church!\nGlad you're here."));
        QCOMPARE(live.item(), shown);
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Georgia"));
        QCOMPARE(live.content().regions["main"].style.weight, 800);
        QCOMPARE(live.content().regions["main"].style.color, QStringLiteral("#ffcc00"));
        QCOMPARE(live.content().transition, (Transition{TransitionKind::Fade, 250}));
        QVERIFY(!readJournal(m_path).snapshot->heldContent);
    }

    // Lyrics held under a media item still name their song after a crash (#378).
    void heldLyricsComeBackWithTheirSong()
    {
        const Song song = sample();
        const ServiceItem item{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = song.title, .ref = song.id};
        const QUuid service = QUuid::createUuid();
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, {liveItem(item, song, templateSet({}), {}), mediaItem(QUuid::createUuid())});
            QVERIFY(live.goToItem(0) && live.goToItem(1));
        }   // no finish(): crash
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.currentText(), QStringLiteral("Joy to the world"));
        QCOMPARE(live.content().song, (LayerSong{song.id, service, song.title, {}, {}}));
    }

    // #98: the background layer is an asset id in LiveState, so it comes back with the rest.
    void theBackgroundComesBackToo()
    {
        const QUuid still = QUuid::createUuid();
        const Transition fade{TransitionKind::Fade, 700};
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setBackground(BackgroundRef::media(still), fade);   // a background with no song live
            live.clearBackground();
        }
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.background(), (BackgroundLayer{BackgroundRef::media(still), true, fade}));
        QVERIFY(!live.hasSlide());
        QVERIFY(recovery.message().contains("the background"));
    }

    void aSongAndItsBackgroundComeBackTogether()
    {
        const QUuid still = QUuid::createUuid();
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(libraryItem(sample()), 1);
            live.setBackground(BackgroundRef::media(still), {});
            live.next();
        }
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.background().background.mediaAsset(), still);
    }

    // #128: lyrics held on screen under a media item survive a crash (including two crashes
    // in a row, cleared text, chained media items, and an untitled media item).
    void heldLyricsUnderAMediaItemComeBackAfterACrash()
    {
        const Template t = stored("Georgia");
        ServiceItem songServiceItem{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", {}, {}, {}, {}, {}, {}, {}, {}};
        songServiceItem.overrides = {{"template", t.id.toString(QUuid::WithoutBraces)},
                                     {"regions", QJsonObject{{"main", QJsonObject{{"weight", 800}}}}}};
        Song song = sample();
        song.groups[1].slideOverrides = {QJsonObject{{"regions", QJsonObject{{"main", QJsonObject{{"color", "#ffcc00"}}}}}}};
        const LiveItem songLive = liveItem(songServiceItem, song, templateSet({t}), {});

        const QUuid asset1 = QUuid::createUuid();
        const QUuid asset2 = QUuid::createUuid();
        const LiveItem media1 = mediaItem(asset1, QStringLiteral("Motion 1"));
        const LiveItem media2 = mediaItem(asset2, QString());   // untitled media item
        const QUuid service = QUuid::createUuid();
        Content expected = *songLive.slides[2].content;
        expected.song = LayerSong{songLive.song.id, service, songLive.song.title, {}, {}};

        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, {songLive, media1, media2});
            QVERIFY(live.goToItem(0, 2));   // Chorus: "And heaven and nature sing"
            QVERIFY(!readJournal(m_path).snapshot->heldContent);   // normal slide writes no heldContent
            QVERIFY(live.goToItem(1));
            QCOMPARE(live.content(), expected);
        }   // no finish(): crash

        // Survives two crashes in a row without touching the controls.
        for (int crash = 0; crash < 2; ++crash) {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.itemId(), media1.id());
            QCOMPARE(live.background().background.mediaAsset(), asset1);
            QCOMPARE(live.content(), expected);
            QCOMPARE(live.currentText(), QStringLiteral("And heaven and nature sing"));
            QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Georgia"));
            QCOMPARE(live.content().regions["main"].style.weight, 800);
            QCOMPARE(live.content().regions["main"].style.color, QStringLiteral("#ffcc00"));
            QCOMPARE(live.content().transition, (Transition{TransitionKind::Fade, 250}));
            QVERIFY(!live.textCleared());
            QVERIFY2(recovery.message().contains(QStringLiteral("Back on \"Motion 1\", slide 1 of 1 ")),
                     qPrintable(recovery.message()));
        }

        // Chained into a second (untitled) media item with cleared text: still comes back.
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            live.setService(service, {songLive, media1, media2});
            live.clearText();
            QVERIFY(live.goToItem(2));
        }
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.itemId(), media2.id());
            QCOMPARE(live.background().background.mediaAsset(), asset2);
            QVERIFY(live.textCleared());
            QCOMPARE(live.content(), expected);
            QCOMPARE(live.currentText(), QStringLiteral("And heaven and nature sing"));
            QVERIFY2(recovery.message().contains(QStringLiteral("Back on slide 1 of 1 ")),
                     qPrintable(recovery.message()));
        }
    }

    // Pre-#128 journals have no "heldContent"; recovery restores the media item and background
    // without crashing.
    void anOldMediaJournalWithoutHeldContentStillRestores()
    {
        const QUuid asset = QUuid::createUuid();
        const QUuid itemId = QUuid::createUuid();
        const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        const QByteArray old = QByteArrayLiteral(
            "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":0,\"textCleared\":false,"
            "\"backgroundCleared\":false,\"backgroundAsset\":\"") + asset.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\",\"serviceItem\":{\"id\":\"") + itemId.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\",\"kind\":\"media\",\"title\":\"Countdown\",\"ref\":\"")
            + asset.toString(QUuid::WithoutBraces).toUtf8()
            + QByteArrayLiteral("\"},\"savedAt\":\"") + now.toUtf8() + QByteArrayLiteral("\"}");
        QFile f(m_path);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(old) == old.size());
        f.close();

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.itemId(), itemId);
        QCOMPARE(live.background().background.mediaAsset(), asset);
        QCOMPARE(live.content(), Content());
    }

    // Even if the song and template that put up the held lyrics are gone when the service
    // reopens after a crash, recovery still restores the held lyrics and media item intact.
    void heldLyricsSurviveWhenOriginalSongAndTemplateAreDeleted()
    {
        const Template t = stored("Georgia");
        ServiceItem songServiceItem{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", {}, {}, {}, {}, {}, {}, {}, {}};
        songServiceItem.overrides = {{"template", t.id.toString(QUuid::WithoutBraces)}};
        const LiveItem songLive = liveItem(songServiceItem, sample(), templateSet({t}), {});
        const QUuid asset = QUuid::createUuid();
        const LiveItem media = mediaItem(asset, QStringLiteral("Motion"));
        const QUuid service = QUuid::createUuid();
        Content expected = *songLive.slides[1].content;
        expected.song = LayerSong{songLive.song.id, service, songLive.song.title, {}, {}};

        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, {songLive, media});
            QVERIFY(live.goToItem(0, 1));
            QVERIFY(live.goToItem(1));
        }

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        // Reopen the service after the song was deleted and the custom template removed.
        live.setService(service, {liveItem(songServiceItem, std::nullopt, templateSet({}), {}), media});
        QCOMPARE(live.itemId(), media.id());
        QCOMPARE(live.background().background.mediaAsset(), asset);
        QCOMPARE(live.content(), expected);
        QCOMPARE(live.currentText(), QStringLiteral("Let earth receive her King"));
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Georgia"));
    }

    // Damaged held content or a missing template in the journal fails soft: the rest of the
    // state restores without crashing or blanking anything else, and what was skipped is logged.
    void damagedHeldContentAndMissingTemplateAreSkippedAndLogged()
    {
        const QUuid asset = QUuid::createUuid();
        const LiveItem media = mediaItem(asset, QStringLiteral("Motion"));
        const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);

        // 1. Unusable heldContent (no "main" region): skipped and logged; media & background stay.
        {
            LiveSnapshot base;
            base.song = media.song;
            base.serviceItem = media.source;
            base.slideIndex = 0;
            base.background = {BackgroundRef::media(asset), false, {}};
            base.savedAt = QDateTime::currentDateTimeUtc();
            QByteArray json = snapshotToJson(base);
            json.chop(1);
            json += R"(,"heldContent":{"regions":{"footer":{"text":"orphan"}}}})";
            QFile f(m_path);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(json) == json.size());
            f.close();

            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("^journal: held content.*not restored"));
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.itemId(), media.id());
            QCOMPARE(live.background().background.mediaAsset(), asset);
            QCOMPARE(live.content(), Content());
        }

        // 2. Missing template on the live item: falls back to built-in, logs, keeps held lyrics.
        {
            const QUuid missingTemplate = QUuid::createUuid();
            const LiveItem songLive = libraryItem(sample());
            const Content expected = *songLive.slides[1].content;
            ServiceItem mediaWithMissingTemplate = *media.source;
            mediaWithMissingTemplate.overrides = {{"template", missingTemplate.toString(QUuid::WithoutBraces)}};

            LiveSnapshot s;
            s.song = media.song;
            s.serviceItem = mediaWithMissingTemplate;
            s.slideIndex = 0;
            s.background = {BackgroundRef::media(asset), false, {}};
            s.heldContent = expected;
            s.savedAt = QDateTime::currentDateTimeUtc();
            QVERIFY(writeJournal(m_path, s));

            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("^(?!journal:).*built-in"));
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.itemId(), mediaWithMissingTemplate.id);
            QCOMPARE(live.background().background.mediaAsset(), asset);
            QCOMPARE(live.content(), expected);
        }

        // 3. Held content with an invalid style property: falls back that property, logs, keeps text.
        {
            const QByteArray json = QByteArrayLiteral(
                "{\"format\":\"visualis-live\",\"version\":1,\"slideIndex\":0,"
                "\"backgroundAsset\":\"") + asset.toString(QUuid::WithoutBraces).toUtf8()
                + QByteArrayLiteral("\",\"serviceItem\":{\"id\":\"")
                + media.id().toString(QUuid::WithoutBraces).toUtf8()
                + QByteArrayLiteral("\",\"kind\":\"media\",\"title\":\"Motion\",\"ref\":\"")
                + asset.toString(QUuid::WithoutBraces).toUtf8()
                + QByteArrayLiteral("\"},\"heldContent\":{\"regions\":{\"main\":{\"text\":\"Still standing\","
                  "\"style\":{\"color\":\"not-a-color\"}}}},\"savedAt\":\"")
                + now.toUtf8() + QByteArrayLiteral("\"}");
            QFile f(m_path);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(json) == json.size());
            f.close();

            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("^journal: heldContent.*color"));
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.background().background.mediaAsset(), asset);
            QCOMPARE(live.currentText(), QStringLiteral("Still standing"));
            QCOMPARE(live.content().regions["main"].style.color, QStringLiteral("#ffffff"));
        }
    }

    // A journal whose template parses with a repair still restores the item, forwards the
    // repair warning into the snapshot, and logs it with the "journal:" prefix.
    void aRepairedJournalTemplateRestoresAndLogsItsWarning()
    {
        Template t = stored("Georgia");
        t.regions[0].style.color = QStringLiteral("#ffcc00");
        Song song = sample();
        song.defaultTemplate = t.id;
        const LiveItem shown = liveSong(song, {}, templateSet({t}), {});

        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(shown, 1);
        }   // crash

        QFile f(m_path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray json = f.readAll();
        f.close();
        QVERIFY(json.contains("#ffcc00"));
        json.replace("#ffcc00", "not-a-color");
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(json) == json.size());
        f.close();

        const SnapshotResult parsed = readJournal(m_path);
        QVERIFY2(parsed.snapshot, qPrintable(parsed.error));
        QCOMPARE(parsed.snapshot->templates.size(), 1);
        QVERIFY2(!parsed.snapshot->warnings.isEmpty()
                     && parsed.snapshot->warnings[0].startsWith(QStringLiteral("templates[0]: "))
                     && parsed.snapshot->warnings[0].contains(QStringLiteral("color")),
                 qPrintable(parsed.snapshot->warnings.join('\n')));

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("^journal: templates\\[0\\]:.*color"));
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.songTitle(), QStringLiteral("Joy to the World"));
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.currentText(), QStringLiteral("Let earth receive her King"));
        QCOMPARE(live.content().regions["main"].style.fontFamily, QStringLiteral("Georgia"));
        QCOMPARE(live.content().regions["main"].style.color, QStringLiteral("#ffffff"));
    }

    // A journal from before #98 held the video's file URL. Its background isn't restored; the
    // rest is.
    void aJournalWithABackgroundUrlRestoresTheRest()
    {
        LiveSnapshot old;
        old.song = sample();
        old.slideIndex = 1;
        old.background.cleared = true;
        old.savedAt = QDateTime::currentDateTimeUtc();
        QByteArray json = snapshotToJson(old);
        json.replace("\"backgroundCleared\"", "\"background\":\"file:///Users/op/blue.mp4\",\"backgroundCleared\"");
        QVERIFY(snapshotFromJson(json).snapshot->skippedBackgroundUrl);
        QFile f(m_path);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(json) == json.size());
        f.close();

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
    }

    // A restored background whose file has gone since is left out, with the alert, so the
    // output shows black only because nothing was ever there to show.
    void aRestoredBackgroundWhoseFileIsGoneRaisesTheAlert()
    {
        const QUuid gone = QUuid::createUuid();
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setBackground(BackgroundRef::media(gone), {});
        }
        LiveState live;
        live.setMediaCheck([](const QUuid &) {
            MediaCheck c;
            c.status = MediaStatus::Missing;
            c.message = "\"Sunrise.jpg\" is missing from the media folder.";
            return c;
        });
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.background().background.mediaAsset(), QUuid());
        QVERIFY(live.backgroundAlert().contains("Sunrise.jpg"));
    }

    void aCleanQuitLeavesNothingToRestore()
    {
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.show(libraryItem(sample()), 1);
            recovery.finish();
            live.next();   // after finish: no longer journaled
        }
        QVERIFY(!QFile::exists(m_path));
        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start(m_path, &live));
        QVERIFY(!live.hasSlide());
    }

    // #93 review: a journal from before #93 holds the rendered song and its "This service"
    // order, but no service item. It restores, and a second crash before the service is
    // opened again brings back the same order and slide.
    void aJournalFromBefore93SurvivesTwoCrashesInARow()
    {
        ServiceItem item{QUuid::createUuid(), ServiceItem::Kind::Song, "Joy", {}, {}, {}, {}, {}, {}, {}, {}};
        item.customSequence = {"Intro", "Chorus", "Verse 1", "Chorus"};
        const LiveItem shown = liveItem(item, sample(), templateSet({}), {});
        QCOMPARE(shown.arrangement, item.id);
        LiveSnapshot old;
        old.song = shown.song;
        old.arrangement = shown.arrangement;
        old.item = item.id;
        old.service = QUuid::createUuid();
        old.slideIndex = 3;
        old.savedAt = QDateTime::currentDateTimeUtc();
        QVERIFY(writeJournal(m_path, old));

        for (int crash = 0; crash < 2; ++crash) {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.slides(), shown.slides);
            QCOMPARE(live.slideIndex(), 3);
            QCOMPARE(live.itemId(), item.id);
        }   // no finish(), twice
    }

    void aJournalFromAnotherDayIsNotRestored()
    {
        LiveSnapshot old;
        old.song = sample();
        old.slideIndex = 1;
        old.savedAt = QDateTime::currentDateTimeUtc().addSecs(-(Recovery::kMaxAgeHours * 3600 + 60));
        QVERIFY(writeJournal(m_path, old));

        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start(m_path, &live));
        QVERIFY(!live.hasSlide());
    }

    // A refused song doesn't take its background with it.
    void anOversizedJournalStillRestoresItsBackground()
    {
        LiveSnapshot big;
        big.song = repeated(500, 1000);
        big.background = {BackgroundRef::media(QUuid::createUuid()), false, {}};
        big.savedAt = QDateTime::currentDateTimeUtc();
        QVERIFY(writeJournal(m_path, big));

        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        QVERIFY(live.songTitle().isEmpty());
        QCOMPARE(live.background(), big.background);
    }

    // #83: journals are capped at 4 MiB, but what they expand to isn't.
    // #360: when the song can't come back but its background can, a cover still comes back as
    // black, never the logo, so one press takes it down.
    void aRefusedJournalUnderACoverComesBackBlack()
    {
        LiveSnapshot big;
        big.song = repeated(500, 1000);
        big.background = {BackgroundRef::media(QUuid::createUuid()), false, {}};
        big.cover = LiveState::Cover::Logo;
        big.savedAt = QDateTime::currentDateTimeUtc();
        QVERIFY(writeJournal(m_path, big));

        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        QCOMPARE(live.background(), big.background);
        QCOMPARE(live.cover(), LiveState::Cover::Black);
    }

    // The stage message (#373) comes back even when the live song can't. The banner says so, since
    // the rail that shows the message may be hidden.
    void aRefusedJournalSaysTheStageMessageCameBack()
    {
        LiveSnapshot big;
        big.song = repeated(500, 1000);
        big.stageMessage = {{QUuid::createUuid(), "Wrap up", 0}, {}};
        big.savedAt = QDateTime::currentDateTimeUtc();
        QVERIFY(writeJournal(m_path, big));

        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.stageMessage()->text(), "Wrap up");
        QVERIFY2(recovery.message().contains("wasn't restored") && recovery.message().contains("stage message"),
                 qPrintable(recovery.message()));
    }

    // The stage timer (#372) includes the time the app was closed.
    void afterACrashTheStageTimerIsStillRunning()
    {
        const StageTimer sermon{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 600, {}, {}};
        LiveStageTimer running;
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.stageTimer()->setSaved({sermon});
            live.show(libraryItem(sample()), 1);
            QVERIFY(live.stageTimer()->start(sermon.id));
            running = live.stageTimer()->live();
        }   // no finish(): the process died
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.slideIndex(), 1);
            QCOMPARE(live.stageTimer()->live(), running);
            QVERIFY2(recovery.message().contains(", with the stage timer up"), qPrintable(recovery.message()));
            QVERIFY(live.stageTimer()->pause());
        }   // and died again, paused
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QVERIFY(live.stageTimer()->isPaused());
            live.stageTimer()->clear();
        }   // and again, cleared
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QVERIFY(live.stageTimer()->live().isNull());
        QVERIFY(!recovery.message().contains("stage timer"));
        // A normal quit removes it.
        live.stageTimer()->setSaved({sermon});
        live.stageTimer()->start(sermon.id);
        recovery.finish();
        QVERIFY(!QFile::exists(m_path));
        live.stageTimer()->pause();
        QVERIFY(!QFile::exists(m_path));
    }

    // So does the live service item's time (#562).
    void afterACrashTheItemsTimeIsStillRunning()
    {
        const QUuid service = QUuid::createUuid();
        ServiceItem item{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = "Joy to the World"};
        item.importSnapshot = {{"lengthSeconds", 300}};
        const LiveItem song = liveItem(item, sample(), templateSet({}), {});
        LiveItemTiming running;
        {
            LiveState live;
            const QDateTime threeMinutesAgo = QDateTime::currentDateTimeUtc().addSecs(-180);
            live.setClock([threeMinutesAgo] { return threeMinutesAgo; });
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setService(service, {song});
            QVERIFY(live.goToItem(0));
            running = live.itemTiming();
            QCOMPARE(running.startedAt, threeMinutesAgo);
        }   // no finish(): the process died
        {
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QCOMPARE(live.itemTiming(), running);
            // The journal has the time again, though nothing has moved since.
            QCOMPARE(readJournal(m_path).snapshot->itemTiming, running);
        }
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.itemTiming(), running);
        recovery.finish();   // a normal quit drops it with the journal
        QVERIFY(!QFile::exists(m_path));
    }

    void anItemsTimeStaysDownWhenTheItemWasntRestored()
    {
        LiveSnapshot s;
        s.savedAt = QDateTime::currentDateTimeUtc();
        s.song = repeated(500, 1000);   // too big to bring back
        s.itemTiming = {QUuid::createUuid(), s.savedAt.addSecs(-60), 300};
        QVERIFY(writeJournal(m_path, s));
        LiveState live;
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QVERIFY(live.itemTiming().isNull());
    }

    void theBannerNamesWhatElseCameBack_data()
    {
        QTest::addColumn<bool>("message");
        QTest::addColumn<bool>("timer");
        QTest::addColumn<int>("props");
        QTest::addColumn<QString>("names");
        QTest::newRow("message") << true << false << 0 << "the stage message";
        QTest::newRow("timer") << false << true << 0 << "the stage timer";
        QTest::newRow("message and timer") << true << true << 0 << "the stage message and the stage timer";
        QTest::newRow("prop") << false << false << 1 << "a prop";
        QTest::newRow("timer and props") << false << true << 2 << "the stage timer and 2 props";
        QTest::newRow("all") << true << true << 1 << "the stage message, the stage timer, and a prop";
    }
    void theBannerNamesWhatElseCameBack()
    {
        QFETCH(bool, message);
        QFETCH(bool, timer);
        LiveSnapshot s;
        s.savedAt = QDateTime::currentDateTimeUtc();
        if (message)
            s.stageMessage = {{QUuid::createUuid(), "Wrap up", 0}, {}};
        if (timer)
            s.stageTimer = {{QUuid::createUuid(), "Worship", StageTimer::Kind::CountUp, 300, {}, {}}, s.savedAt, {}};
        QFETCH(int, props);
        QFETCH(QString, names);
        for (int i = 0; i < props; ++i)
            s.props << Prop{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        for (const QString &text : {QStringLiteral("Back on %1 as of").arg(names), QStringLiteral(" Still up: %1.").arg(names)}) {
            QVERIFY(writeJournal(m_path, s));
            LiveState live;
            Recovery recovery;
            QVERIFY(recovery.start(m_path, &live));
            QVERIFY2(recovery.message().contains(text), qPrintable(recovery.message()));
            QCOMPARE(live.stageTimer()->live().isNull(), !timer);
            s.song = repeated(500, 1000);   // next, with a song too big to bring back
        }
    }

    // A prop whose picture is gone (#376) comes back, but the audience sees nothing of it.
    void theBannerCountsOnlyPropsThatShow()
    {
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        const Prop gone{.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = QUuid::createUuid()};
        const auto banner = [this](const PropList &props) {
            LiveSnapshot s;
            s.savedAt = QDateTime::currentDateTimeUtc();
            s.props = props;
            LiveState live;
            Recovery recovery;
            return writeJournal(m_path, s) && recovery.start(m_path, &live) ? recovery.message() : QString();
        };
        QVERIFY2(banner({giving, gone}).contains("Back on a prop as of"), qPrintable(banner({giving, gone})));
        QVERIFY2(banner({gone}).contains("Back on a prop (its picture is missing) as of"), qPrintable(banner({gone})));
    }

    // A timer that can't be correct isn't put on the stage. If the journal has nothing else in it,
    // there is nothing to restore.
    void aStageTimerFarFromItsTimeStaysDown()
    {
        LiveSnapshot s;
        s.savedAt = QDateTime::currentDateTimeUtc();
        s.stageTimer = {{QUuid::createUuid(), "Worship", StageTimer::Kind::CountUp, 300, {}, {}}, s.savedAt.addDays(-2), {}};
        QVERIFY(writeJournal(m_path, s));
        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start(m_path, &live));
        QVERIFY(live.stageTimer()->live().isNull());
        QVERIFY(recovery.message().isEmpty());
    }

    // #360: a logo whose file is missing comes back drawn black, and the notice says so.
    void aCoverWithAMissingLogoSaysItShowsBlack()
    {
        {
            LiveState live;
            Recovery recovery;
            recovery.start(m_path, &live);
            live.setLogo(QUuid::createUuid());
            live.show(libraryItem(sample()), 0);
            live.goToLogo();
        }   // no finish(): the process died

        LiveState live;
        live.setMediaCheck([](const QUuid &) {
            MediaCheck c;
            c.status = MediaStatus::Missing;
            c.message = "Logo.png is missing";
            return c;
        });
        live.setLogo(QUuid::createUuid());
        Recovery recovery;
        QVERIFY(recovery.start(m_path, &live));
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
        QVERIFY2(recovery.message().contains("its file is missing, so it shows black"), qPrintable(recovery.message()));
    }

    void anOversizedJournalIsReportedNotRestored()
    {
        LiveSnapshot big;
        big.song = repeated(500, 1000);
        big.slideIndex = 3;
        big.savedAt = QDateTime::currentDateTimeUtc();
        QVERIFY(writeJournal(m_path, big));

        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        QVERIFY(!live.hasSlide());
        QVERIFY(live.songTitle().isEmpty());
        QVERIFY2(recovery.message().contains("wasn't restored") && recovery.message().contains("too many slides"),
                 qPrintable(recovery.message()));
    }

    void aCorruptJournalIsIgnoredAndReplaced()
    {
        QFile f(m_path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"format\":\"visualis-live\",\"song\":{");   // cut off mid-write
        f.close();

        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start(m_path, &live));
        live.show(libraryItem(sample()), 0);
        QVERIFY(readJournal(m_path).snapshot);
    }

    void anUnwritableJournalDoesNotStopTheShow()
    {
        LiveState live;
        Recovery recovery;
        QVERIFY(!recovery.start("/dev/null/cannot/live-journal.json", &live));
        QVERIFY(live.show(libraryItem(sample()), 0));
        QVERIFY(live.next());
    }

    void showingNothingRemovesTheJournal()
    {
        LiveState live;
        Recovery recovery;
        recovery.start(m_path, &live);
        live.show(libraryItem(sample()), 0);
        QVERIFY(QFile::exists(m_path));
        live.restore(LiveItem{}, -1, false);
        QVERIFY(!QFile::exists(m_path));
    }

private:
    QTemporaryDir m_dir;
    QString m_path;
    int m_n = 0;
};

// With --crash-live <library> <journal>, this binary stands in for a Visualis that goes on to
// crash (#109).
CHILDPROCESS_TEST_MAIN(RecoveryTest, QTEST_MAIN_SETUP(), "--crash-live", 2, crashLiveChild)
#include "tst_recovery.moc"
