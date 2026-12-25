#include "live/liveitem.h"
#include "output/regionlayout.h"
#include "output/textlist.h"

#include "audiencetext.h"

#include <QFontMetricsF>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <functional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;
using namespace audiencetext;

namespace {

RegionStyle listBox(TextList list)
{
    RegionStyle style = lyricBox();
    style.list = list;
    return style;
}

QStringList texts(const QList<ListMarker> &markers)
{
    QStringList out;
    for (const ListMarker &marker : markers)
        out << marker.text;
    return out;
}

QString numbered(int lines, const QString &line = QStringLiteral("Point"))
{
    return QStringList(lines, line).join(QLatin1Char('\n'));
}

} // namespace

// Bulleted and numbered lists in a text box (#600).
class TextListTest : public QObject, private AudienceText
{
    Q_OBJECT

private slots:
    void eachTypedLineWithSomethingToSeeGetsAMarker_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("numbers");
        QTest::addColumn<QList<int>>("at");
        QTest::newRow("no text") << "" << QStringList{} << QList<int>{};
        QTest::newRow("one line") << "Pray" << QStringList{"1."} << QList<int>{0};
        QTest::newRow("two lines") << "Pray\nGive" << QStringList{"1.", "2."} << QList<int>{0, 5};
        QTest::newRow("an empty line uses no number") << "Pray\n\nGive" << QStringList{"1.", "2."} << QList<int>{0, 6};
        QTest::newRow("a line of spaces") << "Pray\n \t \nGive" << QStringList{"1.", "2."} << QList<int>{0, 9};
        QTest::newRow("a line that starts with spaces") << "  Pray\n Give" << QStringList{"1.", "2."} << QList<int>{2, 8};
        QTest::newRow("breaks at both ends") << "\nPray\n" << QStringList{"1."} << QList<int>{1};
        QTest::newRow("only breaks") << "\n\n" << QStringList{} << QList<int>{};
        QTest::newRow("QML's line break") << "Pray\u2028Give" << QStringList{"1.", "2."} << QList<int>{0, 5};
    }

    void eachTypedLineWithSomethingToSeeGetsAMarker()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, numbers);
        QFETCH(QList<int>, at);
        const QList<ListMarker> markers = listMarkers(TextList::Number, text);
        QCOMPARE(texts(markers), numbers);
        QCOMPARE(texts(listMarkers(TextList::Bullet, text)), QStringList(numbers.size(), QStringLiteral("\u2022")));
        QCOMPARE(listMarkers(TextList::None, text).size(), 0);
        for (int i = 0; i < at.size(); ++i)
            QCOMPARE(markers[i].at, at[i]);
    }

    void theIndentFitsTheWidestMarkerAndAGap()
    {
        QFont font(QStringLiteral("Helvetica Neue"));
        font.setPixelSize(100);
        const auto indent = [&](int lines, double width = 1000) {
            return listIndent(listMarkers(TextList::Number, numbered(lines)), font, width);
        };
        // In Helvetica Neue, a digit is 0.556 of the font size wide and a period is 0.278. The gap is 0.35.
        QCOMPARE(indent(1), 119);
        QCOMPARE(indent(9), 119);
        QCOMPARE(indent(10), 174);
        QCOMPARE(indent(12), 174);
        QCOMPARE(indent(12, 201), 100);   // at most half of the width
        QCOMPARE(listIndent({}, font, 1000), 0);
    }

    // The typed text's markers and indent use the editor's own font, so the widest marker starts at the left edge.
    void typedMarkersFitTheirIndent()
    {
        QFont font(QStringLiteral("Georgia"));
        font.setPixelSize(100);
        const TypedList typed = typedList(TextList::Number, numbered(10), font, 1000);
        QCOMPARE(typed.markers.size(), 10);
        QCOMPARE(typed.markers[1].at(), 6);
        const PlacedMarker widest = typed.markers[9].placedBefore(QPointF(typed.indent, 80));
        QCOMPARE(widest.text, QStringLiteral("10."));
        QCOMPARE(widest.baseline, 80.0);
        QVERIFY2(widest.x >= 0 && widest.x < 1, qPrintable(QString::number(widest.x)));

        const TypedList empty = typedList(TextList::Number, QStringLiteral(" \n"), font, 1000);
        QCOMPARE(empty.markers.size(), 0);
        QCOMPARE(empty.indent, typedList(TextList::Number, QStringLiteral("a"), font, 1000).indent);
        QCOMPARE(typedList(TextList::None, QStringLiteral("a"), font, 1000).indent, 0);
    }

    // Makes the same check as agreesWithTheAudienceOutput in tst_regionlayout, but for lists. Each row adds `unit`
    // to `start` until after the output elides the text.
    void agreesWithTheAudienceOutput_data()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<QString>("start");
        QTest::addColumn<QStringList>("unit");
        QTest::addColumn<QSizeF>("size");
        const QStringList points{" amazing", " grace\nhow", " sweet", " the\nsound", " that saved a wretch like me"};
        const auto row = [&](const char *name, TextList list, auto edit, const QStringList &unit = {},
                             const QString &start = "Oh", QSizeF size = kWide) {
            RegionStyle style = listBox(list);
            edit(style);
            QTest::newRow(name) << style << start << (unit.isEmpty() ? points : unit) << size;
        };
        const auto same = [](RegionStyle &) {};
        const auto tall = [](RegionStyle &s) { s.frame = QRectF(0.1, 0.1, 0.5, 0.8); };
        row("bullets", TextList::Bullet, same);
        row("numbers", TextList::Number, same);
        row("1 to 12 and more", TextList::Number, tall, {"\nPoint", " two", "\nthree"});
        row("wrapped lines", TextList::Number, tall, {" amazing", " grace", " how", " sweet"});
        row("empty lines", TextList::Number, same, {" amazing", "\n\nhow", " sweet"}, "Oh\n\n");
        row("a long word", TextList::Bullet, same, {"mmmm", "mm", "\nOh"}, "Oh\nm");
        row("one long word", TextList::Bullet, same, {"mmm"}, "m");
        row("leading spaces", TextList::Number, same, {"\n   amazing", " grace"});
        row("line height 0.8", TextList::Number, [](RegionStyle &s) { s.lineHeight = 0.8; });
        row("line height 1.6", TextList::Number, [](RegionStyle &s) { s.lineHeight = 1.6; });
        row("letters apart", TextList::Number, [](RegionStyle &s) { s.letterSpacing = 0.1; });
        row("all caps", TextList::Number, [](RegionStyle &s) { s.capitalization = Capitalization::AllCaps; });
        row("bold Georgia", TextList::Number, [](RegionStyle &s) { s.fontFamily = "Georgia"; s.weight = 700; });
        row("padding", TextList::Number, [](RegionStyle &s) { s.fill.enabled = true; s.fill.padding = 0.04; });
        row("fixed size", TextList::Number, [](RegionStyle &s) { s.minSize = s.maxSize = 0.05; });
        row("a narrow box", TextList::Number, [](RegionStyle &s) { s.frame = QRectF(0.3, 0.2, 0.07, 0.6); }, {"\nmy", " oh"});
        row("4:3", TextList::Number, same, {}, "Oh", QSizeF(1440, 1080));
        row("a small preview", TextList::Number, same, {}, "Oh", QSizeF(220, 123.75));
        row("Fill the Box", TextList::Number, [](RegionStyle &s) { s.growToFit = true; s.maxSize = 0.05; });
        row("Fill the Box on a preview", TextList::Bullet, [](RegionStyle &s) { s.growToFit = true; s.maxSize = 0.05; },
            {}, "Oh", QSizeF(480, 270));
    }

    void agreesWithTheAudienceOutput()
    {
        QFETCH(RegionStyle, style);
        QFETCH(QString, start);
        QFETCH(QStringList, unit);
        QFETCH(QSizeF, size);
        QString text = start;
        int elided = 0, whole = 0;
        QStringList wrong;
        for (int i = 0; i < 300 && elided < 4; ++i, text += unit[(i - 1) % unit.size()]) {
            const ContentRegion r = region(text, style);
            const TextDrawn output = drawn(r, {}, size);
            QVERIFY(output.pixelSize > 0);
            (output.cut ? elided : whole)++;
            const int startSize = fittedPixelSize(r, size);
            const QList<QRectF> lines = drawnLines(r, size, startSize, output.pixelSize);
            const bool cut = textIsCut(r, size.toSize());
            // When lines are close together, Text.Fit needs up to a pixel more room than the text takes.
            const int shrunk = startSize - output.pixelSize;
            if (lines.size() != output.lines || shrunk < 0 || shrunk > (style.lineHeight < 1 ? 1 : 0)
                || (size == size.toSize() && cut != output.cut))
                wrong << QStringLiteral("step %1: output %2 px, %3 lines, cut %4; C++ %5 px, %6 lines, cut %7")
                             .arg(i).arg(output.pixelSize).arg(output.lines).arg(output.cut).arg(startSize).arg(lines.size()).arg(cut);
        }
        QVERIFY(whole > 0);
        QCOMPARE(elided, 4);
        QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("%1 wrong: %2").arg(wrong.size()).arg(wrong.first(qMin(8, wrong.size())).join("; "))));
    }

    // The list gets the largest size at which its text fits beside that size's own indent.
    // The tenth line makes the widest number one digit wider.
    void aListGetsTheLargestSizeThatFits()
    {
        RegionStyle style = listBox(TextList::Number);
        style.frame = QRectF(0.2, 0.05, 0.42, 0.9);
        style.minSize = 0.02;
        int shrunk = 0;
        for (int lines = 5; lines <= 14; ++lines) {
            const QString text = numbered(lines, QStringLiteral("Give thanks in every season"));
            const TextDrawn listed = drawn(region(text, style));
            QVERIFY(!listed.cut);
            shrunk += listed.pixelSize < 92;
            RegionStyle larger = style;
            larger.maxSize = larger.minSize = (listed.pixelSize + 1) / 1080.0;
            const TextDrawn next = drawn(region(text, larger));
            QVERIFY2(listed.pixelSize == 92 || next.spare < 0,
                     qPrintable(QStringLiteral("%1 lines: %2 px also fits").arg(lines).arg(listed.pixelSize + 1)));
        }
        QVERIFY(shrunk > 5);
    }

    // The marker's own pixels are on the baseline of its line's words, one gap before the first word. An H has no
    // slant and sits on the baseline. The numbers do too.
    void markersStandBeforeTheirLines_data()
    {
        QTest::addColumn<RegionStyle>("style");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("markers");   // of the first and the last drawn line; empty means one for each line
        const std::pair<const char *, HAlign> across[]{{"left", HAlign::Left}, {"center", HAlign::Center},
                                                       {"right", HAlign::Right}, {"justified", HAlign::Justify}};
        const std::pair<const char *, VAlign> down[]{{"top", VAlign::Top}, {"middle", VAlign::Center}, {"bottom", VAlign::Bottom}};
        const std::tuple<const char *, QString, QStringList> texts[]{
            {"full size", "HH H\nH", {"1.", "2."}},
            {"wrapped", "HHH HHHH HHHH HHHH\n\nHHH", {"1.", "2."}},
            {"after spaces", "HHH\n  HH", {"1.", "2."}},
            {"elided", QStringLiteral("HHH HH HHHH\n").repeated(12), {}}};
        for (const auto &[acrossName, hAlign] : across) {
            for (const auto &[downName, vAlign] : down) {
                for (double lineHeight : {0.8, 1.0, 1.6}) {
                    for (const auto &[textName, text, markers] : texts) {
                        RegionStyle style = listBox(TextList::Number);
                        style.frame = QRectF(0.3, 0.2, 0.36, 0.5);
                        style.hAlign = hAlign;
                        style.vAlign = vAlign;
                        style.lineHeight = lineHeight;
                        style.fill.enabled = true;
                        style.fill.padding = 0.02;
                        style.fill.opacity = 0;   // only the letters are light
                        QTest::addRow("%s, %s, %.1f, %s", acrossName, downName, lineHeight, textName) << style << text << markers;
                    }
                }
            }
        }
        RegionStyle style = listBox(TextList::Number);
        style.frame = QRectF(0.2, 0.05, 0.6, 0.9);
        style.minSize = 0.02;
        QTest::newRow("1 to 12") << style << numbered(12, "HH HHH") << QStringList();
        style.maxSize = 0.03;
        style.growToFit = true;
        QTest::newRow("grown") << style << "HHH\nHH" << QStringList();
        style.shadow.enabled = false;
        style.underline = style.strikeout = false;
        style.letterSpacing = 0.05;
        QTest::newRow("letters apart") << style << "HHH\nHH" << QStringList();
    }

    void markersStandBeforeTheirLines()
    {
        QFETCH(RegionStyle, style);
        QFETCH(QString, text);
        QFETCH(QStringList, markers);
        const ContentRegion r = region(text, style);
        const TextDrawn output = drawn(r);
        const int startSize = fittedPixelSize(r, kWide);
        const double padding = qRound(1080 * style.boxPadding());
        const QPointF area(style.frame.x() * 1920 + padding, style.frame.y() * 1080 + padding);
        const QImage picture = shot();

        QList<QRectF> lines = drawnLines(r, kWide, startSize, output.pixelSize);
        lines.removeIf([](const QRectF &line) { return line.width() == 0; });
        if (markers.isEmpty()) {
            for (int i = 0; i < lines.size(); ++i)
                markers << QStringLiteral("%1.").arg(i + 1);
        }
        while (markers.size() < lines.size())   // the lines that continue a wrapped line
            markers.insert(1, QString());
        QCOMPARE(lines.size(), markers.size());
        QStringList numbers = markers;
        numbers.removeAll(QString());
        const QList<PlacedMarker> placed = drawnMarkers(r, kWide, startSize, output.pixelSize);
        QStringList placedTexts;
        for (const PlacedMarker &marker : placed)
            placedTexts << marker.text;
        QCOMPARE(placedTexts, numbers);
        QCOMPARE(shownMarkers(), numbers);

        QFont font(style.fontFamily);
        font.setPixelSize(output.pixelSize);
        const QFontMetricsF metrics(font);
        int next = 0;
        for (int i = 0; i < lines.size(); ++i) {
            // Only the rows of the capital letters, so that close lines don't overlap.
            const QRectF line = lines[i].translated(area);
            const int baseline = qRound(line.top() + std::ceil(metrics.ascent()));
            const QRect rows(0, baseline - int(metrics.capHeight()), 1920, int(metrics.capHeight()) + 3);
            const QList<QRect> parts = apart(picture, rows, int(0.42 * output.pixelSize));
            QVERIFY(!parts.isEmpty());
            if (markers[i].isEmpty()) {
                QVERIFY2(std::abs(parts[0].left() - line.left() - metrics.leftBearing('H')) < 2, "a wrapped line has a marker");
                continue;
            }
            const PlacedMarker marker = placed[next++];
            QVERIFY2(parts.size() >= 2, qPrintable(QStringLiteral("line %1 has no marker").arg(i)));
            const QRect drawnMarker = parts[0], word = parts[1];
            const double right = area.x() + marker.x + metrics.horizontalAdvance(marker.text) - metrics.rightBearing('.');
            QVERIFY2(std::abs(drawnMarker.right() + 1 - right) < 2, qPrintable(QStringLiteral("line %1: ends at %2, not %3").arg(i).arg(drawnMarker.right() + 1).arg(right)));
            const double gap = word.left() - metrics.leftBearing('H') - right - metrics.rightBearing('.');
            QVERIFY2(std::abs(gap - 0.35 * output.pixelSize) < 3, qPrintable(QStringLiteral("line %1: a gap of %2").arg(i).arg(gap)));
            QVERIFY2(std::abs(drawnMarker.bottom() - word.bottom()) <= 1,
                     qPrintable(QStringLiteral("line %1: stands at %2, its words at %3").arg(i).arg(drawnMarker.bottom()).arg(word.bottom())));
        }
    }

    // The indent is only on the left, so a line that runs from right to left has its marker at its left edge.
    void aRightToLeftLinesMarkerStandsAtItsLeft()
    {
        RegionStyle style = listBox(TextList::Bullet);
        style.frame = QRectF(0.1, 0.1, 0.8, 0.8);
        for (const QString &text : {QStringLiteral("\u05e9\u05dc\u05d5\u05dd"), QStringLiteral("  \u05e9\u05dc\u05d5\u05dd")}) {
            const ContentRegion r = region(text, style);
            const QList<PlacedMarker> markers = drawnMarkers(r, kWide, 92, 92);
            const QList<QRectF> lines = drawnLines(r, kWide, 92, 92);
            QCOMPARE(markers.size(), 1);
            QVERIFY(markers[0].x >= 0 && markers[0].x < lines[0].left());
        }
    }

    // A bar behind a line also covers its marker, with the padding on every side.
    void aBarCoversItsLinesMarker()
    {
        for (const HAlign align : {HAlign::Left, HAlign::Center, HAlign::Right}) {
            RegionStyle style = listBox(TextList::Number);
            style.frame = QRectF(0.2, 0.2, 0.36, 0.6);
            style.hAlign = align;
            style.fill = {true, QStringLiteral("#ffffff"), 1.0, 0.0, 0.02, true};
            const ContentRegion r = region("HHH HHH HHH\nHH", style);
            const int size = drawn(r).pixelSize;
            const int startSize = fittedPixelSize(r, kWide);
            const QList<QRectF> lines = drawnLines(r, kWide, startSize, size);
            const QList<PlacedMarker> markers = drawnMarkers(r, kWide, startSize, size);
            const QList<QRectF> bars = lineBars(r, kWide, startSize, size);
            QCOMPARE(lines.size(), 3);
            QCOMPARE(markers.size(), 2);
            QCOMPARE(bars.size(), 3);
            // Bars are measured from the box. Lines are measured from inside its padding.
            const double lefts[]{markers[0].x, lines[1].left(), markers[1].x};
            for (int i = 0; i < 3; ++i) {
                QVERIFY(std::abs(bars[i].left() - lefts[i]) <= 1);
                QVERIFY(std::abs(bars[i].right() - lines[i].right() - 2 * 22) <= 1);
            }
        }
    }

    void aCutLeavesNoMarkerBehind()
    {
        const ContentRegion plain = region("HH\nHHH");
        drawn(plain);
        const QImage before = shot();
        drawn(region("HHH\nH\nHH", listBox(TextList::Number)));
        QCOMPARE(shownMarkers(), (QStringList{"1.", "2.", "3."}));
        QVERIFY(shot() != before);
        drawn(plain);
        QCOMPARE(shot(), before);

        // Turning the live slide into a list and back keeps its text, so the slide is restyled in place.
        drawn(region("HH\nHHH", listBox(TextList::Bullet)));
        QCOMPARE(shownMarkers(), QStringList(2, QStringLiteral("\u2022")));
        drawn(plain);
        QCOMPARE(shownMarkers(), QStringList());
        QCOMPARE(shot(), before);

        drawn(region("HH\nHHH", listBox(TextList::Bullet)));
        lyrics()->setProperty("cleared", true);
        const QList<QRect> rows = rowsOfLetters();
        lyrics()->setProperty("cleared", false);
        QCOMPARE(rows, QList<QRect>());
    }

    void aListWithNothingToSeeHasNoMarkers()
    {
        drawn(region(" \n ", listBox(TextList::Number)));
        QCOMPARE(shownMarkers(), QStringList());
    }

    void markersFadeWithTheWords()
    {
        RegionStyle style = listBox(TextList::Number);
        style.hAlign = HAlign::Left;
        style.frame = QRectF(0.2, 0.2, 0.5, 0.5);
        style.opacity = 0.8;
        drawn(region("HHH", style));
        const QString shown = lyrics()->property("showingA").toBool() ? "lyricsALayer" : "lyricsBLayer";
        auto *layer = lyrics()->findChild<QQuickItem *>(shown);
        QVERIFY(layer);
        layer->setProperty("lyricOpacity", 0.5);
        const QImage picture = shot();
        layer->setProperty("lyricOpacity", 1.0);
        const QList<QRect> parts = apart(picture, picture.rect(), 28, 50);
        QCOMPARE(parts.size(), 2);
        for (const QRect &part : parts) {
            int lightest = 0;
            for (int y = part.top(); y <= part.bottom(); ++y) {
                for (int x = part.left(); x <= part.right(); ++x)
                    lightest = qMax(lightest, qRed(picture.pixel(x, y)));
            }
            QVERIFY2(std::abs(lightest - 102) <= 2, qPrintable(QString::number(lightest)));   // 255 x 0.8 x 0.5
        }
    }

    // Mirroring a box mirrors its markers, and turning a box turns them.
    void markersTurnAndFlipWithTheBox()
    {
        RegionStyle style = listBox(TextList::Number);
        style.frame = QRectF(0.2, 0.2, 0.4, 0.5);
        style.hAlign = HAlign::Left;
        const QString text = QStringLiteral("HHH\nHH");
        const auto bounds = [&] {
            QRect all;
            for (const QRect &row : rowsOfLetters())
                all |= row;
            return all;
        };
        drawn(region(text, style));
        const QRect upright = bounds();
        const QPoint center(int(0.4 * 1920), int(0.45 * 1080));
        const auto near = [](const QRect &a, const QRect &b) {
            return (a.topLeft() - b.topLeft()).manhattanLength() <= 3 && (a.bottomRight() - b.bottomRight()).manhattanLength() <= 3;
        };
        style.flipH = true;
        drawn(region(text, style));
        QVERIFY(near(bounds(), QRect(QPoint(2 * center.x() - upright.right(), upright.top()),
                                     QPoint(2 * center.x() - upright.left(), upright.bottom()))));
        style.flipH = false;
        style.rotation = 180;
        drawn(region(text, style));
        QVERIFY(near(bounds(), QRect(2 * center - upright.bottomRight(), 2 * center - upright.topLeft())));
    }

    // While Edit drags the box, the markers move with its frame.
    void aDraggedBoxMovesItsMarkers()
    {
        const ContentRegion r = region("HHH HHH HHH HHH\nHH", listBox(TextList::Number));
        const QRectF dragged(0.1, 0.2, 0.5, 0.6);
        ContentRegion dropped = r;
        dropped.style.frame = dragged;
        drawn(r, dragged);
        const QImage during = shot();
        drawn(dropped);
        QCOMPARE(during, shot());
    }

    // Styled text, such as a reading, draws the same whether or not its template has the key.
    void styledTextHasNoMarkers()
    {
        for (const QString &text : {QStringLiteral("<font size=\"1\">16</font> For God so loved<br>the world"),
                                    QStringLiteral("For God so loved<br>the world")}) {
            drawn(region(text, lyricBox(), true));
            const QImage plain = shot();
            const ContentRegion listed = region(text, listBox(TextList::Number), true);
            drawn(listed);
            QCOMPARE(shownMarkers(), QStringList());
            QCOMPARE(shot(), plain);
            QCOMPARE(fittedPixelSize(listed, kWide), fittedPixelSize(region(text, lyricBox(), true), kWide));
        }
    }

private:
    // Returns the markers in the shown layer, from the top down.
    QStringList shownMarkers()
    {
        QStringList out;
        const QString name = lyrics()->property("showingA").toBool() ? "lyricsA" : "lyricsB";
        const QQuickItem *words = lyrics()->findChild<QQuickItem *>(name);
        const std::function<void(const QQuickItem *)> collect = [&](const QQuickItem *item) {
            if (item->objectName() == QLatin1String("listMarker"))
                out << item->property("text").toString();
            for (const QQuickItem *child : item->childItems())
                collect(child);
        };
        collect(words->parentItem());
        return out;
    }

    // Returns the bounds of the parts of `picture` in `within` that are at least `gap` columns apart, from the left.
    static QList<QRect> apart(const QImage &picture, const QRect &within, int gap, int threshold = 100)
    {
        QList<QRect> parts;
        const QRect in = within & picture.rect();
        for (int x = in.left(); x <= in.right(); ++x) {
            int top = -1, bottom = -1;
            for (int y = in.top(); y <= in.bottom(); ++y) {
                if (qRed(picture.pixel(x, y)) > threshold) {
                    top = top < 0 ? y : top;
                    bottom = y;
                }
            }
            if (top < 0)
                continue;
            const QRect column(QPoint(x, top), QPoint(x, bottom));
            if (parts.isEmpty() || x - parts.last().right() - 1 >= gap)
                parts << column;
            else
                parts.last() |= column;
        }
        return parts;
    }
};

QTEST_MAIN(TextListTest)
#include "tst_textlist.moc"
