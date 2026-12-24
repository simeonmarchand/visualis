#include "live/liveitem.h"
#include "output/regionlayout.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <memory>
#include <optional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// The audience output's size, 1080 lines high.
const QSize kWide(1920, 1080);

// The frame is short, so a few lines are enough to reach its smallest size.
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

class RegionLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    // The mark and the pre-service check (#583) say what the audience output cuts off, so this test
    // compares the C++ answer with the output's own text item. Each row adds `unit` to `start` one word at
    // a time, until after the output starts to cut.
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

    // One word can't wrap. The rows above grow by words, so they don't cover these cases.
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

    // A verse number is 70% of the words' size and small capitals are 80%, however far the text shrinks
    // (#592). So shrunk text measures the same as that text at that size in a style that can't shrink.
    // Text one pixel larger doesn't fit. Each row adds words to a reading one at a time, so the text
    // shrinks through the sizes. With close lines, Text.Fit needs up to a pixel more room than the text
    // takes. This is also true for lyrics.
    void sizeTagsShrinkWithTheText_data()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<QStringList>("unit");
        QTest::addColumn<QRectF>("dragged");
        const QStringList numbers{" <font size=\"1\">17</font> For", " God", " so", " loved", " the", " world"};
        const auto row = [&](const char *name, auto edit, const QStringList &unit = {}, const QRectF &dragged = {}) {
            RegionStyle style = lyricBox();
            edit(style);
            QTest::newRow(name) << style << (unit.isEmpty() ? numbers : unit) << dragged;
        };
        const auto same = [](RegionStyle &) {};
        row("verse numbers", same);
        row("small LORD", same, {" The", " L<font size=\"2\">ORD</font>", " is", " my", " shepherd"});
        row("while the box is dragged in Edit", same, {}, QRectF(0.3, 0.3, 0.3, 0.15));
        row("line height 0.8", [](RegionStyle &s) { s.lineHeight = 0.8; });
        row("line height 0.9", [](RegionStyle &s) { s.lineHeight = 0.9; });
        row("line height 0.96", [](RegionStyle &s) { s.lineHeight = 0.96; });
        row("line height 1.6", [](RegionStyle &s) { s.lineHeight = 1.6; });
        row("letters apart", [](RegionStyle &s) { s.letterSpacing = 0.1; });
        row("letters close", [](RegionStyle &s) { s.letterSpacing = -0.05; });
        row("padding", [](RegionStyle &s) { s.fill.enabled = true; s.fill.padding = 0.04; });
    }

    void sizeTagsShrinkWithTheText()
    {
        QFETCH(RegionStyle, style);
        QFETCH(QStringList, unit);
        QFETCH(QRectF, dragged);
        const auto fixedAt = [&](int pixelSize) {
            RegionStyle fixed = style;
            fixed.maxSize = fixed.minSize = pixelSize / 1080.0;
            fixed.letterSpacing = style.letterSpacing * 92 / pixelSize;   // the spacing doesn't shrink
            return fixed;
        };
        QString text = QStringLiteral("<font size=\"1\">16</font>");
        int shrunkTexts = 0;
        for (int i = 0; i < 60; ++i) {
            text += unit[i % unit.size()];
            const TextDrawn shrunk = drawn(region(text, style, true), dragged);
            QCOMPARE(drawn(region(text, fixedAt(shrunk.pixelSize), true), dragged), shrunk);
            if (shrunk.cut || shrunk.pixelSize == 92)
                continue;
            ++shrunkTexts;
            const TextDrawn larger = drawn(region(text, fixedAt(shrunk.pixelSize + 1), true), dragged);
            QVERIFY2(larger.spare < (style.lineHeight < 1 ? 1 : 0),
                     qPrintable(QStringLiteral("%1 px also fits: %2").arg(shrunk.pixelSize + 1).arg(text)));
        }
        QVERIFY2(shrunkTexts >= 5, qPrintable(QString::number(shrunkTexts)));
    }

    // A line that is all verse number is as wide as plain text at 70% of the size.
    void aVerseNumberIsSeventyPercentOfTheShrunkSize()
    {
        RegionStyle style = lyricBox();
        style.frame.setHeight(0.05);
        const TextDrawn number = drawn(region("<font size=\"1\">16</font>", style, true));
        QVERIFY2(number.pixelSize < 92, qPrintable(QString::number(number.pixelSize)));
        style.maxSize = style.minSize = qRound(number.pixelSize * 0.7) / 1080.0;
        QCOMPARE(number.width, drawn(region("16", style)).width);
    }

    // Qt rounds 70% of 45 and 85 px up, although as doubles both are just under the half.
    void verseNumbersRoundAsQtRoundsThem_data()
    {
        QTest::addColumn<int>("pixelSize");
        QTest::newRow("45") << 45;
        QTest::newRow("85") << 85;
    }

    void verseNumbersRoundAsQtRoundsThem()
    {
        QFETCH(int, pixelSize);
        const QString number = QStringLiteral("<font size=\"1\">%1</font>").arg(QString(20, '1'));
        RegionStyle style = lyricBox();
        style.maxSize = style.minSize = pixelSize / 1080.0;
        int cuts = 0, widths = 0;
        for (double width = 0.1; width < 0.5; width += 0.001, ++widths) {
            style.frame.setWidth(width);
            const ContentRegion r = region(number, style, true);
            const std::optional<bool> drawn = outputCuts(r, kWide);
            QCOMPARE(drawn, std::optional(textIsCut(r, kWide)));
            cuts += *drawn;
        }
        QVERIFY(cuts > 0 && cuts < widths);
    }

    void textThatFitsKeepsItsFullSize()
    {
        QCOMPARE(drawn(region("<font size=\"1\">16</font> For God", lyricBox(), true)).pixelSize, 92);
    }

    // Text.Fit already shrinks styled text without size tags, so that text draws as plain text does.
    void styledTextWithoutSizeTagsIsLeftToTextFit()
    {
        QString text = QStringLiteral("For");
        for (int i = 0; i < 40; ++i) {
            text += i % 5 ? QStringLiteral(" world") : QStringLiteral(" God");
            const QString styled = QString(text).replace("God", "<font color=\"#ff5555\">God</font>");
            QCOMPARE(fittedPixelSize(region(styled, lyricBox(), true), kWide), 92);
            QCOMPARE(drawn(region(styled, lyricBox(), true)), drawn(region(text)));
        }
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
    // This is how the audience output's text item draws a region, in pixels.
    struct TextDrawn {
        int pixelSize = 0;   // of the words
        double width = 0;
        double height = 0;
        int lines = 0;
        bool cut = false;
        double spare = 0;   // the height left in the box; negative when the text doesn't fit
        bool operator==(const TextDrawn &) const = default;
        friend char *toString(const TextDrawn &d)
        {
            return qstrdup(qPrintable(QStringLiteral("%1 px, %2 x %3 in %4 lines, cut %5")
                                          .arg(d.pixelSize).arg(d.width).arg(d.height).arg(d.lines).arg(d.cut)));
        }
    };

    TextDrawn drawn(const ContentRegion &r, const QRectF &dragged = {})
    {
        QQuickItem *item = drawnItem(r, kWide, dragged);
        if (!item)
            return {};
        item->ensurePolished();   // as before a frame; a changed smallest size waits for it
        TextDrawn d{item->property("fontInfo").value<QJSValue>().property("pixelSize").toInt(),
                    item->property("contentWidth").toDouble(), item->property("contentHeight").toDouble(),
                    item->property("lineCount").toInt(), item->property("truncated").toBool()};
        d.spare = d.cut || d.width > item->width() ? -1 : item->height() - d.height;
        return d;
    }

    // Reads from the audience output's text item whether it cuts `r`'s text. Returns nullopt when there is
    // no text item.
    std::optional<bool> outputCuts(const ContentRegion &r, QSize size)
    {
        const QQuickItem *item = drawnItem(r, size);
        return item ? std::optional(item->property("truncated").toBool()) : std::nullopt;
    }

    // Returns the audience output's text item, showing `r`. `dragged` is a frame that Edit previews.
    QQuickItem *drawnItem(const ContentRegion &r, QSize size, const QRectF &dragged = {})
    {
        if (!m_engine) {
            m_engine = std::make_unique<QQmlApplicationEngine>();
            QQmlComponent component(m_engine.get());
            component.setData("import Visualis.Ui\nAudienceLyrics { showsLive: false }", {});
            m_lyrics.reset(qobject_cast<QQuickItem *>(component.create()));
            if (!m_lyrics) {
                qWarning() << component.errorString();
                return nullptr;
            }
        }
        m_lyrics->setSize(size);
        m_lyrics->setProperty("frameOverride", dragged);
        Content content;
        content.regions.insert(QStringLiteral("main"), r);
        m_lyrics->setProperty("content", QVariant::fromValue(content));
        const QString shown = m_lyrics->property("showingA").toBool() ? QStringLiteral("lyricsA") : QStringLiteral("lyricsB");
        QQuickItem *item = m_lyrics->findChild<QQuickItem *>(shown);
        return item && item->property("text").toString() == r.text ? item : nullptr;
    }

    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<QQuickItem> m_lyrics;
};

QTEST_MAIN(RegionLayoutTest)
#include "tst_regionlayout.moc"
