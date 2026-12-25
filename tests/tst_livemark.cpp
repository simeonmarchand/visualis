#include "live/liveitem.h"
#include "live/livemark.h"
#include "live/livestate.h"

#include <QLoggingCategory>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

const QUuid kPicture = QUuid::createUuid(), kOther = QUuid::createUuid(), kLogo = QUuid::createUuid(),
            kMissing = QUuid::createUuid();

LiveItem textItem(const QString &body, const QJsonObject &overrides = {})
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Text;
    item.title = "Welcome";
    item.body = body;
    item.overrides = overrides;
    return liveItem(item, std::nullopt, templateSet({}), {});
}

LiveItem mediaItem(const QUuid &asset)
{
    ServiceItem item;
    item.id = QUuid::createUuid();
    item.kind = ServiceItem::Kind::Media;
    item.title = "Countdown";
    item.ref = asset;
    return liveItem(item, std::nullopt, templateSet({}), {});
}

LiveItem lowerThirdItem(const QString &route, const QString &body = "Jane Doe")
{
    return textItem(body, {{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)},
                           {"lowerThirdRoute", route}});
}

LiveItem onBackground(LiveItem item, SlideBackground::Source source = SlideBackground::Source::Slide,
                      const QUuid &asset = kPicture)
{
    item.slides[0].background = SlideBackground{BackgroundRef::media(asset), {}, source};
    return item;
}

// Returns the item that a row names.
LiveItem itemNamed(const QString &name)
{
    if (name == "text")
        return textItem("Welcome!");
    if (name == "text on a background")
        return onBackground(textItem("Welcome!"));
    if (name == "blank")
        return textItem("");
    if (name == "blank with its own picture")
        return onBackground(textItem(""));
    if (name == "blank with its item's picture")
        return onBackground(textItem(""), SlideBackground::Source::Item);
    if (name == "blank with a missing picture")
        return onBackground(textItem(""), SlideBackground::Source::Slide, kMissing);
    if (name == "blank on its song's background")
        return onBackground(textItem(""), SlideBackground::Source::Song);
    if (name == "blank on its song's missing background")
        return onBackground(textItem(""), SlideBackground::Source::Song, kMissing);
    if (name == "presentation") {
        LiveItem item = textItem("");
        item.slides[0].content->image = "/media/deck/slide-1.png";
        return item;
    }
    if (name == "media")
        return mediaItem(kPicture);
    if (name == "missing media")
        return mediaItem(kMissing);
    if (name == "lower third on both")
        return lowerThirdItem("both");
    if (name == "lower third on main")
        return lowerThirdItem("main");
    if (name == "lower third on livestream")
        return lowerThirdItem("livestream");
    if (name == "blank lower third on both")
        return lowerThirdItem("both", "");
    if (name == "blank lower third on main")
        return lowerThirdItem("main", "");
    if (name == "blank lower third on livestream")
        return lowerThirdItem("livestream", "");
    if (name == "blank lower third on main, on its song's background")
        return onBackground(lowerThirdItem("main", ""), SlideBackground::Source::Song);
    if (name == "blank lower third on livestream, on its song's background")
        return onBackground(lowerThirdItem("livestream", ""), SlideBackground::Source::Song);
    qFatal("no item %s", qPrintable(name));
}

// Gives `live` a logo and media files that are all there except kMissing.
void prepare(LiveState &live)
{
    live.setMediaCheck([](const QUuid &id) {
        MediaCheck c;
        c.status = id == kMissing ? MediaStatus::Missing : MediaStatus::Ok;
        c.path = id == kMissing ? QString() : QStringLiteral("/media/still.jpg");
        return c;
    });
    live.setLogo(kLogo);
}

void run(LiveState &live, const QString &action)
{
    if (action == "clear text")
        live.clearText();
    else if (action == "clear background")
        live.clearBackground();
    else if (action == "clear lower third")
        live.clearLowerThird();
    else if (action == "clear all")
        live.clearAll();
    else if (action == "show background")
        live.showBackground();
    else if (action == "other background")
        live.setBackground(BackgroundRef::media(kOther), {});
    else if (action == "no background")
        live.pickBackground("");
    else if (action == "black")
        live.goToBlack();
    else if (action == "logo")
        live.goToLogo();
    else if (action == "lose the logo file")
        live.setLogo(kMissing);
    else if (action == "slide live")
        live.goToSlide(0);
    else
        qFatal("no action %s", qPrintable(action));
}

} // namespace

// Tests the rule for the mark on the live slide (#577). tst_showview checks that Show draws it.
class LiveMarkTest : public QObject
{
    Q_OBJECT

private slots:
    void theMarkSaysWhatTheAudienceSees_data()
    {
        QTest::addColumn<QString>("item");
        QTest::addColumn<QStringList>("actions");
        QTest::addColumn<QString>("mark");

        const auto row = [](const char *item, const QStringList &actions, const char *mark) {
            QTest::addRow("%s: %s", item, qPrintable(actions.join(", "))) << QString(item) << actions << QString(mark);
        };
        row("text", {}, "LIVE");
        row("text", {"clear text"}, "CLEARED");
        row("text", {"clear all"}, "CLEARED");
        row("text", {"clear lower third"}, "LIVE");
        row("text", {"clear text", "slide live"}, "LIVE");
        row("text on a background", {"clear background"}, "LIVE");
        row("text on a background", {"clear text"}, "CLEARED");
        row("text on a background", {"clear all", "show background"}, "CLEARED");

        // A cover hides every layer, so its word replaces a clear's. Uncovering shows the clear's word again.
        row("text", {"black"}, "BLACK");
        row("text", {"logo"}, "LOGO");
        row("text", {"clear text", "black"}, "BLACK");
        row("text", {"logo", "clear text"}, "LOGO");
        row("text", {"clear text", "logo", "logo"}, "CLEARED");
        row("text", {"black", "black"}, "LIVE");
        row("text", {"logo", "logo"}, "LIVE");
        row("text", {"black", "logo"}, "LOGO");
        row("text", {"black", "slide live"}, "LIVE");
        row("text", {"black", "clear all"}, "CLEARED");   // Clear All also uncovers
        row("text", {"lose the logo file", "logo"}, "BLACK");   // what the audience sees

        // For slides with no text, the mark depends on what the slide put up.
        row("presentation", {"clear background"}, "LIVE");
        row("presentation", {"clear text"}, "CLEARED");
        row("media", {}, "LIVE");
        row("media", {"clear text"}, "LIVE");
        row("media", {"clear background"}, "CLEARED");
        row("media", {"clear background", "show background"}, "LIVE");
        row("media", {"clear all"}, "CLEARED");
        row("media", {"other background"}, "CLEARED");
        row("media", {"black"}, "BLACK");
        row("missing media", {}, "CLEARED");
        row("blank", {}, "LIVE");
        row("blank", {"clear background"}, "LIVE");
        row("blank", {"clear all"}, "CLEARED");
        // A picture set on the slide or its item is what the slide shows, as with a media item. A
        // background it inherits is only behind it, so another one can take its place.
        for (const char *item : {"blank with its own picture", "blank with its item's picture"}) {
            row(item, {}, "LIVE");
            row(item, {"clear text"}, "LIVE");
            row(item, {"other background"}, "CLEARED");
            row(item, {"other background", "slide live"}, "LIVE");
            row(item, {"clear background"}, "CLEARED");
            row(item, {"clear all"}, "CLEARED");
        }
        row("blank with a missing picture", {}, "CLEARED");
        row("blank with a missing picture", {"other background"}, "CLEARED");
        row("blank on its song's background", {"clear text"}, "LIVE");
        row("blank on its song's background", {"other background"}, "LIVE");
        row("blank on its song's background", {"clear background"}, "CLEARED");
        row("blank on its song's background", {"clear all"}, "CLEARED");
        row("blank on its song's background", {"no background"}, "CLEARED");
        row("blank on its song's missing background", {}, "CLEARED");

        // A lower third's route decides which outputs draw it (#387). A clear or a cover also removes it
        // from the livestream, so their words replace STREAM.
        const std::pair<const char *, const char *> routes[] = {
            {"lower third on both", "LIVE"}, {"lower third on main", "LIVE"}, {"lower third on livestream", "STREAM"}};
        for (const auto &[item, up] : routes) {
            row(item, {}, up);
            row(item, {"clear text"}, up);
            row(item, {"clear background"}, up);
            row(item, {"clear lower third"}, "CLEARED");
            row(item, {"clear lower third", "slide live"}, up);
            row(item, {"clear all"}, "CLEARED");
            row(item, {"black"}, "BLACK");
            row(item, {"black", "black"}, up);
            row(item, {"clear lower third", "black"}, "BLACK");
            row(item, {"logo"}, "LOGO");
            row(item, {"logo", "logo"}, up);
            row(item, {"clear lower third", "logo"}, "LOGO");
            row(item, {"lose the logo file", "logo"}, "BLACK");
        }

        // A blank lower third is like any blank slide. It follows its background, and with none it is up
        // until its layer is cleared.
        row("blank lower third on both", {}, "LIVE");
        row("blank lower third on main", {"clear text"}, "LIVE");
        row("blank lower third on main", {"clear lower third"}, "CLEARED");
        row("blank lower third on livestream", {}, "STREAM");
        row("blank lower third on livestream", {"clear lower third"}, "CLEARED");
        for (const char *item : {"blank lower third on main, on its song's background",
                                 "blank lower third on livestream, on its song's background"}) {
            row(item, {}, "LIVE");
            row(item, {"clear lower third"}, "LIVE");
            row(item, {"clear background"}, "CLEARED");
            row(item, {"no background"}, "CLEARED");
        }
    }
    void theMarkSaysWhatTheAudienceSees()
    {
        QFETCH(QString, item);
        QFETCH(QStringList, actions);
        QFETCH(QString, mark);
        LiveState live;
        prepare(live);
        const LiveMark liveMark(&live);

        QVERIFY(live.show(itemNamed(item)));
        for (const QString &action : std::as_const(actions))
            run(live, action);
        QCOMPARE(liveMark.text(), mark);
    }

    // The end of the sentence about a slide that is live but not seen (#578).
    void theReasonSaysWhyTheAudienceDoesNotSeeTheSlide()
    {
        LiveState live;
        prepare(live);
        const LiveMark mark(&live);
        QVERIFY(live.show(textItem("Welcome!")));
        QCOMPARE(mark.offScreenReason(), QString());
        QCOMPARE(mark.sentence(), QStringLiteral("On screen now"));
        live.clearText();
        QCOMPARE(mark.offScreenReason(), QStringLiteral("cleared"));
        QCOMPARE(mark.sentence(), QStringLiteral("Live, but cleared"));
        live.goToBlack();
        QCOMPARE(mark.offScreenReason(), QStringLiteral("black"));
        live.goToLogo();
        QCOMPARE(mark.offScreenReason(), QStringLiteral("covered by the logo"));
        QVERIFY(live.show(lowerThirdItem("livestream")));
        QCOMPARE(mark.offScreenReason(), QStringLiteral("on the livestream only"));
    }

    // Reflow reserves this much space.
    void theLongestWordsAreKnown()
    {
        QCOMPARE(LiveMark::longestText(), QStringLiteral("CLEARED"));
        QCOMPARE(LiveMark::longestCoverText(), QStringLiteral("BLACK"));   // the toolbar's Clear All reserves this
    }

    // The word for the whole output, which the right rail shows. It counts everything that's on,
    // whichever slide put it there.
    void theOutputsWordCountsEverythingThatIsOn_data()
    {
        QTest::addColumn<QStringList>("items");
        QTest::addColumn<QStringList>("actions");
        QTest::addColumn<QString>("word");

        const auto row = [](const QStringList &items, const QStringList &actions, const char *word) {
            QTest::addRow("%s: %s", qPrintable(items.join(" then ")), qPrintable(actions.join(", ")))
                << items << actions << QString(word);
        };
        const QString stream = "lower third on livestream";
        row({}, {}, "CLEARED");
        row({}, {"black"}, "BLACK");
        row({}, {"logo"}, "LOGO");
        row({}, {"other background"}, "LIVE");
        row({"text"}, {}, "LIVE");
        row({"text"}, {"clear text"}, "CLEARED");
        row({"text"}, {"clear text", "black"}, "BLACK");
        row({"text on a background"}, {"clear text"}, "LIVE");
        row({"text on a background"}, {"clear all"}, "CLEARED");
        row({"text"}, {"logo"}, "LOGO");
        row({"text"}, {"lose the logo file", "logo"}, "BLACK");
        row({"lower third on main"}, {}, "LIVE");
        row({"lower third on both"}, {}, "LIVE");
        row({stream}, {}, "STREAM");
        row({stream}, {"other background"}, "LIVE");
        row({stream}, {"clear lower third"}, "CLEARED");
        row({stream}, {"black"}, "BLACK");
        row({"text", stream}, {}, "LIVE");
        row({"text", stream}, {"clear text"}, "STREAM");
        row({stream, "text"}, {}, "LIVE");
        row({stream, "text"}, {"clear text"}, "STREAM");   // the lower third is still on the livestream
        row({"blank"}, {}, "LIVE");
        // The empty text layer that a blank slide leaves up draws nothing.
        row({"blank", stream}, {}, "STREAM");
        row({"blank", "media"}, {"clear background"}, "CLEARED");
        row({"blank lower third on livestream"}, {}, "STREAM");
        row({"blank lower third on livestream", "text"}, {"clear text"}, "CLEARED");
        row({"blank lower third on main", "text"}, {"clear text"}, "CLEARED");
    }
    void theOutputsWordCountsEverythingThatIsOn()
    {
        QFETCH(QStringList, items);
        QFETCH(QStringList, actions);
        QFETCH(QString, word);
        LiveState live;
        prepare(live);
        const LiveMark liveMark(&live);

        for (const QString &item : std::as_const(items))
            QVERIFY(live.show(itemNamed(item)));
        for (const QString &action : std::as_const(actions))
            run(live, action);
        QCOMPARE(liveMark.outputText(), word);
    }

    // Goes through every mix of an item, the item before it with every layer cleared or none, clears, no
    // background, and a cover. Neither word is LIVE while the audience output draws nothing. The
    // exception is a blank slide or blank lower third with no background. It is LIVE until its own layer
    // is cleared, because blank is what the operator took live.
    void neitherWordIsLiveOverABlackScreen()
    {
        QLoggingCategory::setFilterRules("visualis.live.info=false");   // or it logs every item
        const auto restoreLog = qScopeGuard([] { QLoggingCategory::setFilterRules({}); });
        QMap<QString, LiveItem> items;
        for (const char *name : {"text", "text on a background", "blank", "blank with its own picture",
                                 "blank with a missing picture", "blank on its song's background",
                                 "blank on its song's missing background", "presentation", "media", "missing media",
                                 "lower third on both", "lower third on main", "lower third on livestream",
                                 "blank lower third on main", "blank lower third on livestream",
                                 "blank lower third on main, on its song's background",
                                 "blank lower third on livestream, on its song's background"})
            items[name] = itemNamed(name);
        const QStringList clears{"clear text", "clear background", "clear lower third"};
        const auto clear = [&](LiveState &live, int mask) {
            for (int i = 0; i < clears.size(); ++i) {
                if (mask & (1 << i))
                    run(live, clears[i]);
            }
        };
        const QList<QStringList> covers{{}, {"black"}, {"logo"}, {"lose the logo file", "logo"}};
        const QStringList before = QStringList{""} + items.keys();

        int drawn = 0, black = 0;
        for (const QString &first : before) {
            for (auto item = items.cbegin(); item != items.cend(); ++item) {
                for (int mix = 0; mix < 2 * 8 * 2 * int(covers.size()); ++mix) {
                    const int clearsBefore = mix % 2 ? 7 : 0, clearsAfter = mix / 2 % 8;
                    const bool noBackground = mix / 16 % 2;
                    const QStringList cover = covers[mix / 32];
                    LiveState live;
                    prepare(live);
                    const LiveMark mark(&live);
                    if (!first.isEmpty())
                        live.show(items[first]);
                    clear(live, clearsBefore);
                    live.show(*item);
                    clear(live, clearsAfter);
                    if (noBackground)
                        run(live, "no background");
                    for (const QString &action : cover)
                        run(live, action);

                    const auto text = [](const Content &layer) { return !layer.regions.value("main").text.isEmpty(); };
                    const bool draws = cover.isEmpty()
                        && ((!live.textCleared() && (text(live.content()) || !live.content().image.isEmpty()))
                            || (!live.backgroundCleared() && !live.backgroundId().isEmpty())
                            || (!live.lowerThirdCleared() && text(live.lowerThird()) && live.lowerThird().showsOnMain()));
                    const bool liveBlank = cover.isEmpty()
                        && ((item.key() == "blank" && !live.textCleared())
                            || (item.key() == "blank lower third on main" && !live.lowerThirdCleared()));
                    const bool streams = cover.isEmpty() && !live.lowerThirdCleared()
                        && !live.lowerThird().showsOnMain()
                        && (text(live.lowerThird()) || item.key() == "blank lower third on livestream");
                    ++(draws ? drawn : black);
                    const QString what = QStringLiteral("%1 (clears %2) then %3 (clears %4)%5 %6: %7, output %8")
                        .arg(first).arg(clearsBefore).arg(item.key()).arg(clearsAfter)
                        .arg(noBackground ? ", no background" : "", cover.join(", "), mark.text(), mark.outputText());
                    QVERIFY2(draws || liveBlank || mark.text() != "LIVE", qPrintable(what));
                    QVERIFY2((mark.outputText() == "LIVE") == (draws || liveBlank), qPrintable(what));
                    QVERIFY2((mark.outputText() == "STREAM") == (streams && !draws && !liveBlank), qPrintable(what));
                }
            }
        }
        QVERIFY(drawn > 1000 && black > 1000);   // the mixes reach both sides
    }

    // A media item leaves the previous lyrics up. The mark is about the item's picture, and clearing
    // the lyrics doesn't change that picture.
    void aMediaItemOverHeldTextFollowsItsPicture()
    {
        LiveState live;
        const LiveMark mark(&live);
        QVERIFY(live.show(textItem("Welcome!")));
        QVERIFY(live.show(mediaItem(kPicture)));
        QVERIFY(live.heldContent());
        live.clearText();
        QCOMPARE(mark.state(), LiveMark::Live);
        live.clearBackground();
        QCOMPARE(mark.state(), LiveMark::Cleared);
    }

    void anItemWithNoSlideShowingIsNotLive()
    {
        LiveState live;
        const LiveMark mark(&live);
        QVERIFY(!live.show(textItem("Welcome!"), 5));
        QCOMPARE(mark.state(), LiveMark::Cleared);

        LiveItem noSlides = textItem("Welcome!");
        noSlides.slides.clear();
        QVERIFY(!live.show(noSlides));
        QCOMPARE(mark.state(), LiveMark::Cleared);
    }

    // changed() fires only when a word changes, so a slide move doesn't redraw the marks.
    // A prop (#376) is on the screen, but it isn't the slide.
    void aPropCountsForTheOutputButNotForTheSlide()
    {
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        const Prop gone{.id = QUuid::createUuid(), .name = "Gone", .kind = PropKind::Picture, .media = kMissing};
        LiveState live;
        live.props()->setSaved({giving, gone});
        QVERIFY(live.show(textItem("Welcome!")));
        live.clearText();
        const LiveMark mark(&live);
        QCOMPARE(mark.outputState(), LiveMark::Cleared);
        live.props()->toggle(gone.id);   // its picture isn't there, so it draws nothing
        QCOMPARE(mark.outputState(), LiveMark::Cleared);
        live.props()->toggle(giving.id);
        QCOMPARE(mark.outputState(), LiveMark::Live);
        QCOMPARE(mark.state(), LiveMark::Cleared);
        QCOMPARE(LiveMark::uncoveredOutputStateOf(live), LiveMark::Live);
        live.goToBlack();
        QCOMPARE(mark.outputState(), LiveMark::Black);
        live.clearAll();
        QCOMPARE(mark.outputState(), LiveMark::Cleared);
    }

    void itReportsOnlyAChangeOfAWord()
    {
        LiveState live;
        QVERIFY(live.show(textItem("Welcome!")));
        const LiveMark mark(&live);
        QSignalSpy changed(&mark, &LiveMark::changed);
        live.clearBackground();
        QCOMPARE(changed.count(), 0);
        live.clearText();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(mark.state(), LiveMark::Cleared);
        live.goToSlide(0);
        QCOMPARE(changed.count(), 2);
        QCOMPARE(mark.state(), LiveMark::Live);
    }
};

QTEST_GUILESS_MAIN(LiveMarkTest)
#include "tst_livemark.moc"
