#include "live/liveitem.h"
#include "output/regionlayout.h"

#include "pixelrows.h"

#include <QFontMetricsF>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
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

    // The fill behind each line needs the place of every line the output draws (#402). Each row adds words
    // to `start` until the text is elided, so the text shrinks to the smallest size and has both kinds of break.
    void linesAreWhereTheOutputDrawsThem_data() { placedText(); }
    void linesAreWhereTheOutputDrawsThem()
    {
        QFETCH(RegionStyle, style);
        QFETCH(bool, styled);
        QFETCH(QString, start);
        QFETCH(QStringList, unit);

        QString text = start;
        int elided = 0;
        QStringList wrong;
        for (int i = 0; i < 300 && elided < 4; ++i, text += unit[(i - 1) % unit.size()]) {
            const ContentRegion r = region(text, style, styled);
            const TextDrawn output = drawn(r);
            elided += output.cut;
            const QList<QRectF> lines = drawnLines(r, kWide, fittedPixelSize(r, kWide), output.pixelSize);
            double widest = 0;
            for (const QRectF &line : lines)
                widest = std::max(widest, line.width());
            const double height = lines.isEmpty() ? 0 : lines.last().top() - lines.first().top() + lines.last().height() * style.lineHeight;
            // When lines are close together, Text counts more space below the last one. The next test
            // finds where those lines are.
            const bool sameHeight = style.lineHeight < 1 || std::abs(height - output.height) <= 1;
            if (lines.size() != output.lines || std::abs(widest - output.width) > 1 || !sameHeight)
                wrong << QStringLiteral("%1 words%2: output %3 lines, %4 x %5; C++ %6, %7 x %8")
                             .arg(i).arg(output.cut ? ", elided" : "").arg(output.lines).arg(output.width).arg(output.height)
                             .arg(lines.size()).arg(widest).arg(height);
        }
        QCOMPARE(elided, 4);
        QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("%1 wrong: %2").arg(wrong.size()).arg(wrong.first(qMin(8, wrong.size())).join("; "))));
    }

    // The test above compares sizes, and this one compares places. Each row of "H" that the output draws must
    // start, end and stand where the C++ code places its line. An H has no slant and sits on the baseline.
    void linesArePlacedWhereTheirLettersAre_data()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("styled");
        const std::pair<const char *, HAlign> across[]{{"left", HAlign::Left}, {"center", HAlign::Center},
                                                       {"right", HAlign::Right}, {"justified", HAlign::Justify}};
        const std::pair<const char *, VAlign> down[]{{"top", VAlign::Top}, {"middle", VAlign::Center}, {"bottom", VAlign::Bottom}};
        const std::pair<const char *, QString> texts[]{
            {"full size", "HH H\nH"}, {"shrunk", "HHH HH HHHH H HHH HHHH HH H\nHHHH\n\nHH HHHHH HHH HHHH"},
            {"elided", QStringLiteral("HHH HH HHHH H HHH HHHH HH H ").repeated(12)},
            {"elided at a break", QStringLiteral("HHH HH HHHH HHHHH\n").repeated(12)},
            {"elided at a break, short lines", "HHHH\nHHHH\nHHH H\nHHH H\nHHH H\nHHH H\nHHH H\nHHH H\nHH"},
            {"cut at an empty line", "HHHH\nHHHH\n\n" + QStringLiteral("HHHHHHHHHH HHHHHHHHHH ").repeated(12)},
            {"long words", "HHHHHHHHHH HHHHHHHHHHH HHHHHHHHHH HH"}};
        for (const auto &[acrossName, hAlign] : across) {
            for (const auto &[downName, vAlign] : down) {
                for (double lineHeight : {0.8, 1.0, 1.6}) {
                    for (const auto &[textName, text] : texts) {
                        RegionStyle style = lyricBox();
                        style.frame = QRectF(0.3, 0.3, 0.4, 0.3);
                        style.hAlign = hAlign;
                        style.vAlign = vAlign;
                        style.lineHeight = lineHeight;
                        style.fill.enabled = true;
                        style.fill.padding = 0.02;
                        style.shadow.enabled = false;
                        QTest::addRow("%s, %s, %.1f, %s", acrossName, downName, lineHeight, textName) << style << text << false;
                    }
                }
            }
        }
        // Text with size tags may start below the largest size, and grown text starts above it. Text places
        // its lines by the size it starts at.
        for (const auto &[downName, vAlign] : down) {
            for (double lineHeight : {0.8, 1.6}) {
                RegionStyle style = lyricBox();
                style.frame = QRectF(0.3, 0.3, 0.4, 0.3);
                style.vAlign = vAlign;
                style.lineHeight = lineHeight;
                style.fill.enabled = true;
                style.fill.padding = 0.02;
                QTest::addRow("size tags, %s, %.1f", downName, lineHeight)
                    << style << "HHH <font size=\"1\">HH</font> HHHH H HHH HHHH HH H<br>HHHH HHHH HHHH HHH" << true;
                style.growToFit = true;
                style.maxSize = 0.04;
                QTest::addRow("grown, %s, %.1f", downName, lineHeight) << style << "HHH HH\nHHHH" << false;
            }
        }
    }

    void linesArePlacedWhereTheirLettersAre()
    {
        QFETCH(RegionStyle, style);
        QFETCH(QString, text);
        QFETCH(bool, styled);
        style.fill.opacity = 0;   // only the letters are light
        const ContentRegion r = region(text, style, styled);
        const TextDrawn output = drawn(r);
        QList<QRectF> lines = drawnLines(r, kWide, fittedPixelSize(r, kWide), output.pixelSize);
        const bool endsEmpty = lines.last().width() == 0;
        lines.removeIf([](const QRectF &line) { return line.width() == 0; });
        const QList<QRect> letters = rowsOfLetters();
        QCOMPARE(letters.size(), lines.size());

        QFont font(style.fontFamily);
        font.setPixelSize(output.pixelSize);
        const QFontMetricsF metrics(font);
        const QPointF area = QPointF(0.3 * 1920 + 22, 0.3 * 1080 + 22);   // the frame plus the padding
        for (int i = 0; i < lines.size(); ++i) {
            const QRectF line = lines[i].translated(area);
            const auto near = [&](const char *side, double drawnAt, double expected) {
                return std::abs(drawnAt - expected) < 2   // up to a pixel is the letter's smooth edge
                    || (qWarning("line %d, %s: drawn at %.1f, expected %.1f", i, side, drawnAt, expected), false);
            };
            QVERIFY(near("left", letters[i].left(), line.left() + metrics.leftBearing('H')));
            QVERIFY(near("baseline", letters[i].bottom() + 1, line.top() + std::ceil(metrics.ascent())));
            // Text ends cut text with an ellipsis, unless the remaining text would fit on one line. An
            // empty last line has no ellipsis either.
            const bool ellipsis = output.cut && !endsEmpty && i == lines.size() - 1 && !text.startsWith("HHHH\nHHHH\nHHH H");
            const QChar end = ellipsis ? QChar(0x2026) : QChar('H');
            QVERIFY(near("right", letters[i].right() + 1, line.right() - metrics.rightBearing(end)));
        }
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

    // Text that grows gets the largest size at which it fits its box in no more lines than at the full size,
    // and the output draws it at that size (#402).
    void textGrowsToFillItsBox_data()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("styled");
        QTest::addColumn<int>("lines");
        const auto row = [](const char *name, const QString &text, int lines, auto edit, bool styled = false) {
            RegionStyle style = lyricBox();
            style.frame = QRectF(0.1, 0.1, 0.8, 0.8);
            style.maxSize = 0.06;
            edit(style);
            style.growToFit = true;
            QTest::newRow(name) << style << text << styled << lines;
        };
        const auto same = [](RegionStyle &) {};
        row("one word", "Joy", 1, same);
        row("two lines", "Joy to the world\nThe Lord is come", 2, same);
        row("a wrapped line", "Let every heart prepare him room and heaven and nature sing and heaven and nature sing", 2, same);
        row("an empty line in the middle", "Joy\n\nWorld", 3, same);
        row("a long word", QString(20, 'm'), 1, same);
        row("one line high", "Joy to the world", 1, [](RegionStyle &s) { s.frame.setHeight(0.1); });
        row("verse numbers", "<font size=\"1\">16</font> For God so loved<br>the world", 2, same, true);
        row("styled, no size tags", "For <i>God</i> so loved the world", 1, same, true);
        row("line height 0.8", "Joy to the world\nThe Lord\nis come", 3, [](RegionStyle &s) { s.lineHeight = 0.8; });
        row("line height 1.6", "Joy to the world\nThe Lord\nis come", 3, [](RegionStyle &s) { s.lineHeight = 1.6; });
        row("letters apart", "Joy to the world", 1, [](RegionStyle &s) { s.letterSpacing = 0.1; });
        row("padding", "Joy to\nthe world", 2, [](RegionStyle &s) { s.fill.enabled = true; s.fill.padding = 0.05; });
        row("narrow", "Joy to\nthe world", 2, [](RegionStyle &s) { s.frame = QRectF(0.3, 0.1, 0.3, 0.8); });
        row("a fixed size", "Joy to\nthe world", 2, [](RegionStyle &s) { s.minSize = s.maxSize; });
    }

    void textGrowsToFillItsBox()
    {
        QFETCH(RegionStyle, style);
        QFETCH(QString, text);
        QFETCH(bool, styled);
        QFETCH(int, lines);
        const int full = qRound(style.maxSize * 1080);
        const TextDrawn grown = drawn(region(text, style, styled));
        QVERIFY2(grown.pixelSize > full, qPrintable(QString::number(grown.pixelSize)));
        QCOMPARE(grown.pixelSize, fittedPixelSize(region(text, style, styled), kWide));
        QCOMPARE(grown.lines, lines);
        QVERIFY(!grown.cut && grown.spare >= 0);

        RegionStyle larger = style;
        larger.growToFit = false;
        larger.maxSize = larger.minSize = (grown.pixelSize + 1) / 1080.0;
        larger.letterSpacing = style.letterSpacing * full / (grown.pixelSize + 1);   // the spacing doesn't grow
        const TextDrawn next = drawn(region(text, larger, styled));
        // When lines are close together, Text.Fit needs up to a pixel more room than the text takes.
        QVERIFY2(next.lines > lines || next.spare < (style.lineHeight < 1 ? 2 : 0),
                 qPrintable(QStringLiteral("%1 px also fits").arg(grown.pixelSize + 1)));
    }

    // A preview grows the text as the output does, to within about one of the preview's own pixels, for both
    // shapes of output (#402).
    void aPreviewGrowsTheTextAlike_data()
    {
        QTest::addColumn<QSize>("output");
        QTest::addColumn<QString>("text");
        const std::pair<const char *, QString> texts[]{{"one line", "Joy to the world"},
                                                       {"three lines", "Joy to the world\nThe Lord\nis come"}};
        for (const auto &[name, text] : texts) {
            QTest::addRow("16:9, %s", name) << kWide << text;
            QTest::addRow("4:3, %s", name) << QSize(1440, 1080) << text;
        }
    }

    void aPreviewGrowsTheTextAlike()
    {
        QFETCH(QSize, output);
        QFETCH(QString, text);
        RegionStyle style = lyricBox();
        style.frame = QRectF(0.1, 0.1, 0.8, 0.8);
        style.growToFit = true;
        const TextDrawn full = drawn(region(text, style), {}, output);
        const TextDrawn preview = drawn(region(text, style), {}, output / 4);
        QVERIFY2(full.pixelSize > 92, qPrintable(QString::number(full.pixelSize)));
        QCOMPARE(preview.lines, full.lines);
        QVERIFY2(std::abs(full.pixelSize - 4 * preview.pixelSize) <= 6,
                 qPrintable(QStringLiteral("%1 px, %2 in the preview").arg(full.pixelSize).arg(preview.pixelSize)));
    }

    // On a small tile, the text size rounds by several percent, so a line can wrap on the tile and not on the
    // output, or the reverse. The tile must still grow the text as the output does (#402). `share` is how much
    // of the box's width the text takes on the output before it grows.
    void aTileGrowsTextThatOnlyJustFitsAsTheOutputDoes_data()
    {
        QTest::addColumn<QSize>("output");
        QTest::addColumn<QSizeF>("tile");
        QTest::addColumn<double>("maxSize");
        QTest::addColumn<double>("share");
        for (const QSizeF &tile : {QSizeF(220, 124), QSizeF(220, 123.75), QSizeF(160, 90)}) {
            QTest::addRow("%g x %g, rounds up, just fits", tile.width(), tile.height()) << kWide << tile << 0.085 << 0.97;
            QTest::addRow("%g x %g, rounds down, just wraps", tile.width(), tile.height()) << kWide << tile << 0.06 << 1.03;
        }
        // The preview's shape differs from the output's by its rounded height, or because it's always 16:9.
        QTest::addRow("a tile a little narrower than the output") << kWide << QSizeF(220, 124) << 0.085 << 0.999;
        QTest::addRow("a preview a little wider than the output") << kWide << QSizeF(282, 158) << 0.06 << 1.002;
        QTest::addRow("a 16:9 tile of a 4:3 output") << QSize(1440, 1080) << QSizeF(220, 124) << 0.06 << 1.1;
    }

    void aTileGrowsTextThatOnlyJustFitsAsTheOutputDoes()
    {
        QFETCH(QSize, output);
        QFETCH(QSizeF, tile);
        QFETCH(double, maxSize);
        QFETCH(double, share);
        const QString text = QStringLiteral("Let every heart prepare him room");
        RegionStyle style = lyricBox();
        style.maxSize = maxSize;
        style.frame = QRectF(0, 0.1, 1, 0.8);
        const TextDrawn plain = drawn(region(text, style), {}, output);
        QCOMPARE(plain.lines, 1);
        style.frame.setWidth(plain.width / share / output.width());
        style.growToFit = true;
        const TextDrawn full = drawn(region(text, style), {}, output);
        QCOMPARE(full.lines, share < 1 ? 1 : 2);
        const TextDrawn onTile = drawn(region(text, style), {}, tile, double(output.width()) / output.height());
        const double scale = 1080 / tile.height();
        if (output == kWide)   // a 16:9 tile of a 4:3 output has room for more words on a line
            QCOMPARE(onTile.lines, full.lines);
        QVERIFY2(std::abs(onTile.pixelSize * scale - full.pixelSize) <= 1.5 * scale,
                 qPrintable(QStringLiteral("%1 px, like %2 on the output, which has %3")
                                .arg(onTile.pixelSize).arg(onTile.pixelSize * scale).arg(full.pixelSize)));
    }

    // Text of every length, in views of every kind. A view's text can still break its lines in other places,
    // because its padding and letter spacing round too. It must stay in its box at about the output's size,
    // and have a bar for each line it draws (#402).
    void everyViewGrowsTextAlike_data()
    {
        QTest::addColumn<QSizeF>("output");
        QTest::addColumn<QSizeF>("view");
        QTest::addColumn<QRectF>("frame");
        QTest::addColumn<bool>("styled");
        const QRectF whole(0.06, 0.08, 0.88, 0.84), lowerThird(0.06, 0.72, 0.6, 0.2);
        const QSizeF square(1440, 1080);
        for (const bool styled : {false, true}) {
            const char *kind = styled ? "reading" : "lyrics";
            QTest::addRow("tile, %s", kind) << QSizeF(kWide) << QSizeF(220, 123.75) << whole << styled;
            QTest::addRow("tile in whole pixels, %s", kind) << QSizeF(kWide) << QSizeF(220, 124) << whole << styled;
            QTest::addRow("small tile, %s", kind) << QSizeF(kWide) << QSizeF(160, 90) << whole << styled;
            QTest::addRow("canvas, %s", kind) << QSizeF(kWide) << QSizeF(812, 456.75) << whole << styled;
            QTest::addRow("4K, %s", kind) << QSizeF(kWide) << QSizeF(3840, 2160) << whole << styled;
            QTest::addRow("lower third, %s", kind) << QSizeF(kWide) << QSizeF(220, 123.75) << lowerThird << styled;
            QTest::addRow("4:3, %s", kind) << square << QSizeF(160, 120) << whole << styled;
        }
    }

    void everyViewGrowsTextAlike()
    {
        QFETCH(QSizeF, output);
        QFETCH(QSizeF, view);
        QFETCH(QRectF, frame);
        QFETCH(bool, styled);
        RegionStyle style = lyricBox();
        style.frame = frame;
        style.maxSize = 0.05;
        style.growToFit = true;
        style.letterSpacing = 0.02;
        style.fill = {true, QStringLiteral("#101010"), 0.6, 0.0, 0.012, true};
        const QStringList words = styled
            ? QStringList{" <font size=\"1\">17</font> For", " God", " so", " loved", " the", " world"}
            : QStringList{" Let", " every", " heart", " prepare", " him", " room"};
        const double scale = output.height() / view.height();
        QString text = styled ? QStringLiteral("In") : QStringLiteral("Joy");
        QStringList wrong;
        int grown = 0, otherBreaks = 0;
        for (int i = 0; i < 45; ++i, text += words[i % words.size()]) {
            const ContentRegion r = region(text, style, styled);
            const TextDrawn there = drawn(r, {}, output);
            if (there.pixelSize <= 54)   // it doesn't grow
                continue;
            ++grown;
            const TextDrawn here = drawn(r, {}, view);
            otherBreaks += here.lines != there.lines;
            const qsizetype bars = lineBars(r, view, fittedPixelSize(r, view), here.pixelSize).size();
            const double low = there.pixelSize / scale - 2, high = there.pixelSize / scale + 1;
            if (here.cut || here.spare < 0 || here.pixelSize < low || here.pixelSize > high || bars != here.lines)
                wrong << QStringLiteral("%1 words: %2 px in %3 lines, cut %4, spare %5, %6 bars; the output %7 px (%8 here) in %9 lines")
                             .arg(i).arg(here.pixelSize).arg(here.lines).arg(here.cut).arg(here.spare).arg(bars)
                             .arg(there.pixelSize).arg(there.pixelSize / scale).arg(there.lines);
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("%1 of %2 wrong: %3").arg(wrong.size()).arg(grown).arg(wrong.first(qMin(4, wrong.size())).join("; "))));
        QVERIFY2(grown > 8, qPrintable(QString::number(grown)));
        QVERIFY2(otherBreaks <= grown / 4, qPrintable(QStringLiteral("%1 of %2 break elsewhere").arg(otherBreaks).arg(grown)));
    }

    // While Edit drags the box, the text and the bars behind its lines move with the frame on the canvas (#402).
    void aDraggedBoxGrowsItsTextAndMovesItsBars()
    {
        RegionStyle style = lyricBox();
        style.growToFit = true;
        style.fill = {true, QStringLiteral("#ffffff"), 1.0, 0.0, 0.02, true};
        const ContentRegion r = region("Joy", style);
        const int before = drawn(r).pixelSize;
        const QRectF dragged(0.1, 0.2, 0.5, 0.6);
        ContentRegion dropped = r;
        dropped.style.frame = dragged;
        const TextDrawn during = drawn(r, dragged);
        const QList<QRect> bars = rowsOfLetters();
        QVERIFY(during.pixelSize > before);
        QCOMPARE(during, drawn(dropped));
        QCOMPARE(bars.size(), 1);
        QCOMPARE(bars, rowsOfLetters());
    }

    // Text with no room to grow is drawn as it is without growth, whether it shrinks or is cut (#402).
    void textThatDoesntFitShrinksAsBefore()
    {
        RegionStyle style = lyricBox();
        RegionStyle growing = style;
        growing.growToFit = true;
        QString text = QStringLiteral("Joy to the world the Lord is come");
        int shrunk = 0, cut = 0;
        for (int i = 0; i < 30; ++i) {
            text += QStringLiteral(" let earth");
            const TextDrawn plain = drawn(region(text, style));
            if (plain.pixelSize == 92 && !plain.cut)
                continue;
            QCOMPARE(drawn(region(text, growing)), plain);
            ++(plain.cut ? cut : shrunk);
        }
        QVERIFY(shrunk > 2 && cut > 2);
    }

    void textWithNothingToSeeDoesntGrow()
    {
        RegionStyle style = lyricBox();
        style.growToFit = true;
        QCOMPARE(fittedPixelSize(region("", style), kWide), 92);
        QCOMPARE(fittedPixelSize(region(" \n ", style), kWide), 92);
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
    // The styles and texts for which the tests check the place of each line. Each row adds `unit` to `start`.
    static void placedText()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<bool>("styled");
        QTest::addColumn<QString>("start");
        QTest::addColumn<QStringList>("unit");
        const QStringList plain{" amazing", " grace", " how", " sweet", " the", " sound", " that", " saved"};
        const auto row = [&](const char *name, auto edit, const QStringList &unit = {}, bool styled = false,
                             const QString &start = "Oh") {
            RegionStyle style = lyricBox();
            edit(style);
            QTest::newRow(name) << style << styled << start << (unit.isEmpty() ? plain : unit);
        };
        const auto same = [](RegionStyle &) {};
        row("center", same);
        row("left, top", [](RegionStyle &s) { s.hAlign = HAlign::Left; s.vAlign = VAlign::Top; });
        row("right, bottom", [](RegionStyle &s) { s.hAlign = HAlign::Right; s.vAlign = VAlign::Bottom; });
        row("justified", [](RegionStyle &s) { s.hAlign = HAlign::Justify; });
        row("justified, hard breaks", [](RegionStyle &s) { s.hAlign = HAlign::Justify; }, {" amazing", " grace how sweet", " the\nsound"});
        row("hard line breaks", same, {" amazing", " grace\nhow", " sweet", " the\nsound"});
        row("empty lines", same, {" amazing", " grace\n\nhow", " sweet"});
        row("double spaces", same, {"  amazing", "   grace", " how"});
        row("line height 0.8", [](RegionStyle &s) { s.lineHeight = 0.8; });
        row("line height 0.8, bottom", [](RegionStyle &s) { s.lineHeight = 0.8; s.vAlign = VAlign::Bottom; });
        row("line height 1.6", [](RegionStyle &s) { s.lineHeight = 1.6; });
        row("line height 1.6, bottom", [](RegionStyle &s) { s.lineHeight = 1.6; s.vAlign = VAlign::Bottom; });
        row("letters apart", [](RegionStyle &s) { s.letterSpacing = 0.1; });
        row("padding", [](RegionStyle &s) { s.fill.enabled = true; s.fill.padding = 0.04; });
        row("other scripts", same, {" \u00e9l\u00e8ve", " \u4f60\u597d", " \u05e9\u05dc\u05d5\u05dd"});
        row("verse numbers", same, {" God", " so", " loved", " <font size=\"1\">17</font> the", " world"}, true,
            "<font size=\"1\">16</font> For");
        row("styled breaks", [](RegionStyle &s) { s.hAlign = HAlign::Left; }, {" so", " <i>loved</i>", " the", " world<br>and"}, true, "For God");
    }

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

    // `outputAspect` is the shape of the output that a preview stands for, or 0 for an output of its own shape.
    TextDrawn drawn(const ContentRegion &r, const QRectF &dragged = {}, QSizeF size = kWide, double outputAspect = 0)
    {
        QQuickItem *item = drawnItem(r, size, dragged, outputAspect);
        if (!item)
            return {};
        item->ensurePolished();   // as before a frame; a changed smallest size waits for it
        TextDrawn d{item->property("fontInfo").value<QJSValue>().property("pixelSize").toInt(),
                    item->property("contentWidth").toDouble(), item->property("contentHeight").toDouble(),
                    item->property("lineCount").toInt(), item->property("truncated").toBool()};
        d.spare = d.cut || d.width > item->width() ? -1 : item->height() - d.height;
        return d;
    }

    // Returns the bounds of each row of light pixels the output shows, from the top down.
    QList<QRect> rowsOfLetters()
    {
        if (!m_window) {
            m_window = std::make_unique<QQuickWindow>();
            m_window->setColor(Qt::black);
            m_window->resize(kWide);
            m_window->show();
        }
        m_lyrics->setParentItem(m_window->contentItem());
        return pixelRows(m_window->grabWindow(), GroupRows::Touching, 100);
    }

    // Reads from the audience output's text item whether it cuts `r`'s text. Returns nullopt when there is
    // no text item.
    std::optional<bool> outputCuts(const ContentRegion &r, QSize size)
    {
        const QQuickItem *item = drawnItem(r, size);
        return item ? std::optional(item->property("truncated").toBool()) : std::nullopt;
    }

    // Returns the audience output's text item, showing `r`. `dragged` is a frame that Edit previews.
    // `outputAspect` is as for drawn().
    QQuickItem *drawnItem(const ContentRegion &r, QSizeF size, const QRectF &dragged = {}, double outputAspect = 0)
    {
        if (!m_engine)
            m_engine = std::make_unique<QQmlApplicationEngine>();
        if (!m_lyrics || outputAspect != m_outputAspect) {   // a new item, so 0 leaves AudienceLyrics' own default
            m_outputAspect = outputAspect;
            QQmlComponent component(m_engine.get());
            component.setData("import Visualis.Ui\nAudienceLyrics { showsLive: false"
                                  + (outputAspect > 0 ? "; outputAspect: " + QByteArray::number(outputAspect, 'g', 17) : QByteArray())
                                  + " }", {});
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
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQuickItem> m_lyrics;
    double m_outputAspect = 0;
};

QTEST_MAIN(RegionLayoutTest)
#include "tst_regionlayout.moc"
