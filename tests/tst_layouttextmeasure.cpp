#include "live/liveitem.h"
#include "scripture/layouttextmeasure.h"
#include "scripture/passage.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <memory>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// A 1000x500 output, so sizes read easily: 0.1 is a 50 px font.
const QSize kOutput(1000, 500);

RegionStyle fullFrame()
{
    RegionStyle style;
    style.frame = QRectF(0, 0, 1, 1);
    style.maxSize = 0.1;
    style.minSize = 0.02;
    return style;
}

QString words(int count)
{
    QStringList list;
    for (int i = 0; i < count; ++i)
        list << QStringLiteral("grace");
    return list.join(QLatin1Char(' '));
}

// The size a region gets on the audience output, 1080 lines high.
const QSize kWide(1920, 1080);

// A short frame, so a few lines reach its smallest size.
RegionStyle lyricBox()
{
    RegionStyle style;
    style.frame = QRectF(0.3, 0.3, 0.4, 0.2);
    style.maxSize = 0.085;
    style.minSize = 0.035;
    return style;
}

ContentRegion region(const QString &text, const RegionStyle &style = lyricBox(), bool styled = false)
{
    return ContentRegion{text, style, styled, 0};
}

} // namespace

class LayoutTextMeasureTest : public QObject
{
    Q_OBJECT

private slots:
    void shortTextFitsAtMaxSize()
    {
        const LayoutTextMeasure measure(fullFrame(), kOutput);
        QVERIFY(measure.fits(QStringLiteral("Amazing grace"), 0.1));
        QVERIFY(measure.fits(QString(), 0.1));
    }

    void longTextFitsOnlyWhenSmaller()
    {
        const LayoutTextMeasure measure(fullFrame(), kOutput);
        QVERIFY(!measure.fits(words(100), 0.1));
        QVERIFY(measure.fits(words(100), 0.02));
    }

    void aSmallerFrameHoldsLess()
    {
        const QString text = words(30);
        QVERIFY(LayoutTextMeasure(fullFrame(), kOutput).fits(text, 0.05));

        RegionStyle narrow = fullFrame();
        narrow.frame = QRectF(0.45, 0, 0.1, 1);
        QVERIFY(!LayoutTextMeasure(narrow, kOutput).fits(text, 0.05));

        RegionStyle shallow = fullFrame();
        shallow.frame = QRectF(0, 0.45, 1, 0.1);
        QVERIFY(!LayoutTextMeasure(shallow, kOutput).fits(text, 0.05));
    }

    void lineHeightAndPaddingTakeRoom()
    {
        // Six or seven lines of about 60 px in a 500 px frame: room to spare, until lines are
        // spaced three times apart or the box fill pads the text in.
        const QString text = words(40);
        QVERIFY(LayoutTextMeasure(fullFrame(), kOutput).fits(text, 0.1));

        RegionStyle spaced = fullFrame();
        spaced.lineHeight = 3.0;
        QVERIFY(!LayoutTextMeasure(spaced, kOutput).fits(text, 0.1));

        RegionStyle padded = fullFrame();
        padded.fill.enabled = true;
        padded.fill.padding = 0.2;
        QVERIFY(!LayoutTextMeasure(padded, kOutput).fits(text, 0.1));

        // A stroke with no fill also pads the text, so the text doesn't overlap the stroke (#400).
        RegionStyle stroked = fullFrame();
        stroked.fill.padding = 0.2;
        stroked.boxStroke.enabled = true;
        QVERIFY(!LayoutTextMeasure(stroked, kOutput).fits(text, 0.1));
        stroked.boxStroke.enabled = false;
        QVERIFY(LayoutTextMeasure(stroked, kOutput).fits(text, 0.1));
    }

    void aWordWiderThanTheFrameDoesntFit()
    {
        RegionStyle narrow = fullFrame();
        narrow.frame = QRectF(0, 0, 0.1, 1);
        const LayoutTextMeasure measure(narrow, kOutput);
        QVERIFY(!measure.fits(QStringLiteral("Supercalifragilisticexpialidocious"), 0.1));
    }

    void splitSlidesFitTheFrame()
    {
        const LayoutTextMeasure measure(fullFrame(), kOutput);
        QList<Verse> verses;
        for (int n = 1; n <= 20; ++n)
            verses << Verse{QStringLiteral("PSA"), 119, n, n, false, words(12), words(12), false};
        SplitOptions options;
        options.maxSize = 0.1;
        options.minSize = 0.02;

        const QList<PassageSlide> slides = splitPassage(Passage{QStringLiteral("KJV"), {}, verses}, measure, options);
        QVERIFY(slides.size() > 1);
        for (const PassageSlide &slide : slides)
            QVERIFY2(measure.fits(slide.text, 0.1), qPrintable(slide.text));
    }

    // The mark and the pre-service check (#583) say what the audience output cuts off, so the C++ answer
    // is compared with the output's own text item. Each row grows `unit` onto `start` one word at a
    // time, through the point where the output starts to cut.
    void agreesWithTheAudienceOutput_data()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<bool>("styled");
        QTest::addColumn<QString>("start");
        QTest::addColumn<QStringList>("unit");
        QTest::addColumn<QSize>("size");

        const QStringList plain{" amazing", " grace", " how", " sweet", " the", " sound", " that", " saved"};
        const auto row = [&](const char *name, auto edit, bool styled = false, const QString &start = "Oh",
                             const QStringList &unit = {}, QSize size = kWide) {
            RegionStyle style = lyricBox();
            edit(style);
            QTest::newRow(name) << style << styled << start << (unit.isEmpty() ? plain : unit) << size;
        };
        const auto same = [](RegionStyle &) {};

        row("plain", same);
        row("built-in frame", [](RegionStyle &s) { s.frame = QRectF(0.06, 0.08, 0.88, 0.84); s.minSize = 0.075; });
        row("hard line breaks", same, false, "Oh", {" amazing", " grace\nhow", " sweet", " the\nsound"});
        row("empty lines", same, false, "Oh\n\n", {" amazing", " grace\n\nhow", " sweet"});
        row("trailing breaks", same, false, "Oh", {"\n"});
        row("a break at the end", same, false, "Oh", {"\n", "amazing"});
        row("double spaces", same, false, "Oh", {"  amazing", "   grace", " how"});
        row("tabs", same, false, "Oh", {"\tamazing", " grace", " how"});
        row("letters apart", [](RegionStyle &s) { s.letterSpacing = 0.1; });
        row("letters close", [](RegionStyle &s) { s.letterSpacing = -0.05; });
        row("line height 0.8", [](RegionStyle &s) { s.lineHeight = 0.8; });
        row("line height 1.6", [](RegionStyle &s) { s.lineHeight = 1.6; });
        row("title case", [](RegionStyle &s) { s.capitalization = Capitalization::TitleCase; });
        row("all caps", [](RegionStyle &s) { s.capitalization = Capitalization::AllCaps; });
        row("padding", [](RegionStyle &s) { s.fill.enabled = true; s.fill.padding = 0.04; });
        row("bold italic", [](RegionStyle &s) { s.weight = 700; s.italic = true; });
        row("other font", [](RegionStyle &s) { s.fontFamily = "Georgia"; });
        row("platform font", [](RegionStyle &s) { s.fontFamily.clear(); });
        row("min above max", [](RegionStyle &s) { s.minSize = 0.1; });
        row("4:3", same, false, "Oh", {}, QSize(1440, 1080));
        row("one line high", [](RegionStyle &s) { s.frame.setHeight(0.05); });
        row("lower than a line", [](RegionStyle &s) { s.frame.setHeight(0.02); });
        row("accents and other scripts", same, false, "Oh", {" \u00e9l\u00e8ve", " \u4f60\u597d", " \u05e9\u05dc\u05d5\u05dd"});
        row("verse numbers", same, true, "<font size=\"1\">16</font> For",
            {" God", " so", " loved", " <font size=\"1\">17</font> the", " world"});
        row("words of Jesus", same, true, "For", {" God", " <font color=\"#ff5555\">so loved</font>", " the", " world"});
        row("translator's italics", same, true, "For", {" God", " <i>so</i>", " loved", " <i>the world</i>"});
        row("small LORD", same, true, "The", {" L<font size=\"2\">ORD</font>", " is", " my", " shepherd"});
        row("attribution", same, true, "For God<br>KJV", {" so", " loved", " the", " world<br>and"});
        row("styled breaks at the end", same, true, "For", {" God", "<br>", "<br>", "so"});
        row("nested tags", same, true, "<font size=\"1\">16</font> For",
            {" <font color=\"#ff5555\">God <i>so</i> L<font size=\"2\">ORD</font> loved</font>", " the", " world"});
        row("raw ampersand", same, true, "Smith & Sons", {" & more", " text"});
        row("verse numbers, barely shrunk", [](RegionStyle &s) { s.minSize = 0.08; }, true,
            "<font size=\"1\">16</font> For", {" God", " <font size=\"1\">17</font> so"});
        row("a number on every other word", same, true, "For", {" <font size=\"1\">17</font> the", " world"});
        row("numbers with little room to shrink", [](RegionStyle &s) { s.minSize = 0.05; }, true, "For",
            {" <font size=\"1\">17</font> the", " whole", " wide", " world", " so"});
        row("space inside a tag", same, true, "For", {" <font size=\"1\">17 </font>the", " <i> world </i> so"});
        row("escaped", same, true, "Bread &amp; wine", {" &lt;b&gt;", " &amp; more", " &quot;yes&quot;"});
        row("styled spaces and breaks", same, true, "For", {"  God", "\nso", " \u00a0loved", " the"});
        row("styled letters apart", [](RegionStyle &s) { s.letterSpacing = 0.05; }, true,
            "<font size=\"1\">16</font> For", {" God", " so", " <i>loved</i>"});
    }

    // One word can't wrap, so the rows above, which grow by words, don't reach these.
    void agreesOnLongWords_data()
    {
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("after");
        QTest::newRow("alone") << "" << "";
        QTest::newRow("after a word") << "Oh " << "";
        QTest::newRow("before a word") << "" << " oh";
        QTest::newRow("on a line of its own") << "Oh\n" << "\noh";
    }

    void agreesOnLongWords()
    {
        QFETCH(QString, before);
        QFETCH(QString, after);
        for (int letters = 1; letters < 120; ++letters) {
            const ContentRegion r = region(before + QString(letters, 'm') + after);
            const std::optional<bool> drawn = outputCuts(r, kWide);
            QVERIFY(drawn);
            QVERIFY2(*drawn == textIsCut(r, kWide), qPrintable(QStringLiteral("%1 letters: output %2").arg(letters).arg(*drawn ? "cuts" : "fits")));
        }
    }

    // Verse numbers keep their size while the text shrinks, so here the lines break better, and fit, at a
    // size above the smallest one, where they don't.
    void aSizeAboveTheSmallestCanFit()
    {
        RegionStyle style = lyricBox();
        style.frame = QRectF(0.1, 0.1, 0.369633, 0.141153);
        style.minSize = 0.0336594;
        style.letterSpacing = 0.0195715;
        style.lineHeight = 1.15269;
        const ContentRegion r = region("world righteousness the world so <font size=\"1\">55</font> world the world "
                                       "<font size=\"1\">36</font> the", style, true);
        QCOMPARE(outputCuts(r, kWide), std::optional(false));
        QVERIFY(!textIsCut(r, kWide));
    }

    void agreesWithTheAudienceOutput()
    {
        QFETCH(RegionStyle, style);
        QFETCH(bool, styled);
        QFETCH(QString, start);
        QFETCH(QStringList, unit);
        QFETCH(QSize, size);

        QString text = start;
        int pastTheEdge = 0;
        QStringList wrong;
        for (int i = 0; i < 1500 && pastTheEdge < 6; ++i) {
            const ContentRegion r = region(text, style, styled);
            const std::optional<bool> drawn = outputCuts(r, size);
            QVERIFY(drawn);
            if (*drawn != textIsCut(r, size))
                wrong << QStringLiteral("%1 words: output %2").arg(i).arg(*drawn ? "cuts" : "fits");
            pastTheEdge += *drawn;
            text += unit[i % unit.size()];
        }
        QCOMPARE(pastTheEdge, 6);
        QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("%1 wrong: %2").arg(wrong.size()).arg(wrong.first(qMin(12, wrong.size())).join("; "))));
    }

private:
    // Whether the audience output cuts `r`'s text, read from its text item. nullopt when it has none.
    std::optional<bool> outputCuts(const ContentRegion &r, QSize size)
    {
        if (!m_engine) {
            m_engine = std::make_unique<QQmlApplicationEngine>();
            QQmlComponent component(m_engine.get());
            component.setData("import Visualis.Ui\nAudienceLyrics { showsLive: false }", {});
            m_lyrics.reset(qobject_cast<QQuickItem *>(component.create()));
            if (!m_lyrics) {
                qWarning() << component.errorString();
                return std::nullopt;
            }
        }
        m_lyrics->setSize(size);
        Content content;
        content.regions.insert(QStringLiteral("main"), r);
        m_lyrics->setProperty("content", QVariant::fromValue(content));
        const QString shown = m_lyrics->property("showingA").toBool() ? QStringLiteral("lyricsA") : QStringLiteral("lyricsB");
        QQuickItem *item = m_lyrics->findChild<QQuickItem *>(shown);
        if (!item || item->property("text").toString() != r.text)
            return std::nullopt;
        return item->property("truncated").toBool();
    }

    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<QQuickItem> m_lyrics;
};

QTEST_MAIN(LayoutTextMeasureTest)
#include "tst_layouttextmeasure.moc"
