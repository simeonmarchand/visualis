#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/livetemplates.h"
#include "scripture/itempassage.h"
#include "template/overrides.h"

#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

QString idText(const QUuid &id) { return id.toString(QUuid::WithoutBraces); }

Template copyOf(Template t, const QString &name)
{
    t.id = QUuid::createUuid();
    t.name = name;
    return t;
}

QJsonObject picking(const Template &t)
{
    QJsonObject overrides;
    overrides::setTemplate(overrides, t.id);
    return overrides;
}

const Template kServices = copyOf(builtInLyricsTemplate(), "The service's");
const Template kSongs = copyOf(builtInLyricsTemplate(), "The song's");
const Template kSlides = copyOf(builtInLyricsTemplate(), "The slide's");
const Template kLowerThird = copyOf(builtInLowerThirdTemplate(), "Lower third");
const Template kVerses = copyOf(builtInScriptureTemplate(), "The verses'");
const Template kReference = copyOf(builtInScriptureTemplate(), "The reference's");

TemplateSet all() { return templateSet({kServices, kSongs, kSlides, kLowerThird, kVerses, kReference}); }

// A song of one group with two slides.
Song twoSlides(const QUuid &tmpl = {}, const QJsonObject &secondSlide = {})
{
    Song song;
    song.id = QUuid::createUuid();
    song.title = "Song";
    song.defaultTemplate = tmpl;
    Group verse{QUuid::createUuid(), "Verse 1", {}, {"One", "Two"}};
    verse.slideOverrides = {{}, secondSlide};
    song.groups = {verse};
    return song;
}

LiveItem item(ServiceItem::Kind kind, const std::optional<Song> &song, const QJsonObject &overrides = {},
              const QJsonObject &passage = {})
{
    ServiceItem i;
    i.id = QUuid::createUuid();
    i.kind = kind;
    i.title = "Item";
    i.body = "Body";
    i.ref = song ? song->id : QUuid::createUuid();
    i.overrides = overrides;
    i.passage = passage;
    return liveItem(i, song, all(), {});
}

} // namespace

// Which templates draw the live slide, for each way a slide can get one (#578).
class LiveTemplatesTest : public QObject
{
    Q_OBJECT

    using Kind = ServiceItem::Kind;

private slots:
    void nothingLiveUsesNone()
    {
        LiveState live;
        QCOMPARE(LiveTemplates(&live).ids(), QStringList());
    }

    void aSlideUsesTheTemplateItGot_data()
    {
        QTest::addColumn<LiveItem>("shown");
        QTest::addColumn<int>("slide");
        QTest::addColumn<QStringList>("used");

        QTest::newRow("the built-in, when nothing picks one")
            << item(Kind::Song, twoSlides()) << 0 << QStringList{idText(builtInLyricsTemplateId())};
        QTest::newRow("the song's") << item(Kind::Song, twoSlides(kSongs.id)) << 0 << QStringList{idText(kSongs.id)};
        QTest::newRow("the song's, live from the library")
            << liveSong(twoSlides(kSongs.id), {}, all(), {}) << 0 << QStringList{idText(kSongs.id)};
        QTest::newRow("the service item's, before the song's")
            << item(Kind::Song, twoSlides(kSongs.id), picking(kServices)) << 0 << QStringList{idText(kServices.id)};
        QTest::newRow("the slide's own, before the item's")
            << item(Kind::Song, twoSlides(kSongs.id, picking(kSlides)), picking(kServices)) << 1
            << QStringList{idText(kSlides.id)};
        QTest::newRow("not another slide's own")
            << item(Kind::Song, twoSlides(kSongs.id, picking(kSlides))) << 0 << QStringList{idText(kSongs.id)};
        QTest::newRow("a lower third's")
            << item(Kind::Text, std::nullopt, picking(kLowerThird)) << 0 << QStringList{idText(kLowerThird.id)};
        QTest::newRow("a text item's built-in")
            << item(Kind::Text, std::nullopt) << 0 << QStringList{idText(builtInTitleTemplateId())};

        QJsonObject passage;
        itempassage::setReferenceTemplate(passage, kReference.id);
        Song reading = twoSlides();
        reading.groups[0].regionText = {{kReferenceRegionId, "Romans 8:28"}};
        QTest::newRow("a reading's two: the verses' and the reference's")
            << item(Kind::Scripture, reading, picking(kVerses), passage) << 0
            << QStringList{idText(kVerses.id), idText(kReference.id)};

        // The picture is the item's own, and the template draws nothing.
        QTest::newRow("a media item uses none")
            << item(Kind::Media, std::nullopt, picking(kServices)) << 0 << QStringList();
    }
    void aSlideUsesTheTemplateItGot()
    {
        QFETCH(LiveItem, shown);
        QFETCH(int, slide);
        QFETCH(QStringList, used);
        LiveState live;
        const LiveTemplates templates(&live);
        QVERIFY(live.show(shown, slide));
        QCOMPARE(templates.ids(), used);
    }

    void anEditReachesOnlyWhatTheLiveStateRendersAgain()
    {
        const LiveItem song = item(Kind::Song, twoSlides(kSongs.id)), other = item(Kind::Text, std::nullopt);
        const QUuid service = QUuid::createUuid();
        LiveState live;
        const LiveTemplates templates(&live);
        QVERIFY(!templates.editsReachLive());   // nothing is live

        QVERIFY(live.show(liveSong(twoSlides(kSongs.id), {}, all(), {})));
        QVERIFY(templates.editsReachLive());   // a library song

        live.setService(service, {song, other}, {});
        QVERIFY(live.goToItem(0));
        QVERIFY(templates.editsReachLive());
        live.setService(service, {other}, {});   // removed from the service while live
        QCOMPARE(templates.ids(), QStringList{idText(kSongs.id)});
        QVERIFY(!templates.editsReachLive());

        live.setService(service, {song, other}, {});   // Undo puts it back
        QVERIFY(templates.editsReachLive());
        live.clearService();   // the service was deleted
        QVERIFY(!templates.editsReachLive());

        QVERIFY(live.show(item(Kind::Scripture, twoSlides())));   // a looked-up passage, in no service
        QVERIFY(!templates.editsReachLive());
    }

    // SongLibrary renders a library song again from the copy on screen, which can always be shown.
    void aLibrarySongThatIsHeldBackStillTakesAnEdit()
    {
        const LiveItem song = liveSong(twoSlides(kSongs.id), {}, all(), {});
        LiveItem disabled = song;
        disabled.slides.clear();
        LiveState live;
        const LiveTemplates templates(&live);
        QVERIFY(live.show(song));
        QVERIFY(live.update(disabled));   // every slide was disabled
        QVERIFY(!live.heldBack().isEmpty());
        QVERIFY(templates.editsReachLive());
    }

    void aServiceItemThatIsHeldBackTakesNoEdit()
    {
        const LiveItem song = item(Kind::Song, twoSlides(kSongs.id));
        LiveItem gone = song;
        gone.slides.clear();
        LiveState live;
        const LiveTemplates templates(&live);
        const QUuid service = QUuid::createUuid();
        live.setService(service, {song}, {});
        QVERIFY(live.goToItem(0));
        live.setService(service, {gone}, {});
        QVERIFY(!live.heldBack().isEmpty());
        QVERIFY(!templates.editsReachLive());
    }

    void theTemplateWhoseBackgroundTheItemShows_data()
    {
        QTest::addColumn<LiveItem>("shown");
        QTest::addColumn<QString>("used");
        const QString none;
        const auto withBackground = [](Template t) {
            t.background = BackgroundRef::solid("#336699");
            return t;
        };
        const Template blue = withBackground(copyOf(builtInLyricsTemplate(), "Blue"));

        QTest::newRow("the song's") << item(Kind::Song, twoSlides(kSongs.id)) << idText(kSongs.id);
        QTest::newRow("one that has a background")
            << liveSong(twoSlides(blue.id), {}, templateSet({blue}), {}) << idText(blue.id);
        Song song = twoSlides(kSongs.id);
        song.defaultBackground = BackgroundRef::solid("#112233");
        QTest::newRow("none, when the song sets its own") << item(Kind::Song, song) << none;
        QTest::newRow("none for a lower third") << item(Kind::Text, std::nullopt, picking(kLowerThird)) << none;
        QTest::newRow("none for a presentation") << item(Kind::Presentation, twoSlides(kSongs.id)) << none;
        QTest::newRow("none for a media item") << item(Kind::Media, std::nullopt, picking(kServices)) << none;
        QJsonObject passage;
        itempassage::setReferenceTemplate(passage, kReference.id);
        QTest::newRow("the verses', not the reference's")
            << item(Kind::Scripture, twoSlides(), picking(kVerses), passage) << idText(kVerses.id);
    }
    void theTemplateWhoseBackgroundTheItemShows()
    {
        QFETCH(LiveItem, shown);
        QFETCH(QString, used);
        LiveState live;
        const LiveTemplates templates(&live);
        QVERIFY(live.show(shown));
        QCOMPARE(templates.backgroundId(), used);
    }

    // Moving to a slide with the same template changes nothing in Theme mode.
    void itReportsOnlyAChange()
    {
        LiveState live;
        const LiveTemplates templates(&live);
        QSignalSpy changed(&templates, &LiveTemplates::changed);
        QVERIFY(live.show(item(Kind::Song, twoSlides(kSongs.id))));
        QVERIFY(live.next());
        live.clearText();
        QCOMPARE(changed.count(), 1);
    }
};

QTEST_GUILESS_MAIN(LiveTemplatesTest)
#include "tst_livetemplates.moc"
