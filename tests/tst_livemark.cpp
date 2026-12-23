#include "live/liveitem.h"
#include "live/livemark.h"
#include "live/livestate.h"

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

LiveItem lowerThirdItem(const QString &route)
{
    return textItem("Jane Doe", {{"template", builtInLowerThirdTemplateId().toString(QUuid::WithoutBraces)},
                                 {"lowerThirdRoute", route}});
}

LiveItem onBackground(LiveItem item)
{
    item.slides[0].background = SlideBackground{BackgroundRef::media(kPicture), {}, SlideBackground::Source::Slide};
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
    if (name == "blank on a background")
        return onBackground(textItem(""));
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
    qFatal("no item %s", qPrintable(name));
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
        row("blank on a background", {"clear text"}, "LIVE");
        row("blank on a background", {"other background"}, "LIVE");
        row("blank on a background", {"clear background"}, "CLEARED");
        row("blank on a background", {"clear all"}, "CLEARED");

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
    }
    void theMarkSaysWhatTheAudienceSees()
    {
        QFETCH(QString, item);
        QFETCH(QStringList, actions);
        QFETCH(QString, mark);
        LiveState live;
        live.setMediaCheck([](const QUuid &id) {
            MediaCheck c;
            c.status = id == kMissing ? MediaStatus::Missing : MediaStatus::Ok;
            c.path = id == kMissing ? QString() : QStringLiteral("/media/still.jpg");
            return c;
        });
        live.setLogo(kLogo);
        const LiveMark liveMark(&live);

        QVERIFY(live.show(itemNamed(item)));
        for (const QString &action : std::as_const(actions))
            run(live, action);
        QCOMPARE(liveMark.text(), mark);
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

    // changed() fires only when the word changes, so a slide move doesn't redraw the marks.
    void itReportsOnlyAChangeOfTheMark()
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
