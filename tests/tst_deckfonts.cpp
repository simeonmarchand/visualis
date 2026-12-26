#include "deck/deckfonts.h"
#include "syntheticdeck.h"

#include <QElapsedTimer>
#include <QStringEncoder>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

using namespace visualis;

using Parts = QMap<QString, QByteArray>;   // a deck's parts, for QFETCH

// Tests reading the fonts a deck uses (#484).
class DeckFontsTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    QString deck(const QMap<QString, QByteArray> &parts)
    {
        const QString path = m_dir.filePath(QString("deck%1.pptx").arg(++m_decks));
        if (!syntheticdeck::write(path, parts))
            qFatal("couldn't write the synthetic deck");
        return path;
    }
    int m_decks = 0;

    // Rewrites the uncompressed size that the zip at `path` states for `part`, in both its local
    // and its central header, as a damaged or crafted deck would.
    static void stateSize(const QString &path, const QByteArray &part, quint32 size)
    {
        namespace zf = zipformat;
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QByteArray zip = file.readAll();
        const qsizetype local = syntheticdeck::headerOf(zip, part, true);
        const qsizetype central = syntheticdeck::headerOf(zip, part, false);
        QVERIFY(local >= 0 && central >= 0);
        qToLittleEndian(size, zip.data() + local + zf::local::kUncompressedSize);
        qToLittleEndian(size, zip.data() + central + zf::central::kUncompressedSize);
        QVERIFY(file.seek(0));
        QCOMPARE(file.write(zip), zip.size());
    }

    // Faces a Mac might have installed.
    const QList<FontFace> m_installed{
        {"Open Sans", "Regular", 400, false},
        {"Open Sans", "SemiBold", 600, false},
        {"Open Sans", "Bold Italic", 700, true},
        {"Helvetica Neue", "Light", 300, false},
        {"Helvetica Neue", "Regular", 400, false},
        {"Helvetica Neue", "Italic", 400, true},
        {"Arial", "Regular", 400, false},
        {"Arial", "Bold", 700, false},
        {"Arial Black", "Regular", 900, false},
        {"League Gothic", "Regular", 400, false},
        {"Montserrat", "Light", 300, false},
        {"Montserrat", "Medium", 500, false},
        {"Montserrat", "Regular", 400, false},
    };

private slots:
    void theFontsOfASlideAndItsLayoutAndMasterAreRead()
    {
        const DeckFontsRead read = readDeckFonts(deck(syntheticdeck::oneSlide({"League Gothic Regular", "cs:Arial"},
                                                                              {"Open Sans Semibold"}, {"ea:MS Gothic"})));
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        QCOMPARE(read.fonts, (QStringList{"Arial", "League Gothic Regular", "MS Gothic", "Open Sans Semibold"}));
    }

    // A master's text styles usually name "+mj-lt", the theme's heading font, and "+mn-lt", its
    // body font. A deck combined from two decks has two masters, each with its own theme.
    void themeFontsAreReadFromTheThemeOfEachSlidesMaster()
    {
        using namespace syntheticdeck;
        QMap<QString, QByteArray> parts = oneSlide({"+mn-lt"}, {}, {"+mj-lt", "+mn-ea"}, "Bebas Neue", "Montserrat");
        parts.insert("ppt/slides/slide2.xml", slide({"+mj-lt"}));
        parts.insert("ppt/slides/_rels/slide2.xml.rels", rels({{"slideLayout", "../slideLayouts/slideLayout2.xml"}}));
        parts.insert("ppt/slideLayouts/slideLayout2.xml", layout({}));
        parts.insert("ppt/slideLayouts/_rels/slideLayout2.xml.rels", rels({{"slideMaster", "/ppt/slideMasters/slideMaster2.xml"}}));
        parts.insert("ppt/slideMasters/slideMaster2.xml", master({}));
        parts.insert("ppt/slideMasters/_rels/slideMaster2.xml.rels", rels({{"theme", "../theme/theme2.xml"}}));
        parts.insert("ppt/theme/theme2.xml", theme("Playfair Display", "Lato"));
        // A theme that no slide uses, like a notes master's theme.
        parts.insert("ppt/theme/theme3.xml", theme("Unused Heading", "Unused Body"));

        const DeckFontsRead read = readDeckFonts(deck(parts));
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        // The themes' empty East Asian fonts and per-script fallbacks such as "Yu Gothic" aren't fonts the deck uses.
        QCOMPARE(read.fonts, (QStringList{"Bebas Neue", "Montserrat", "Playfair Display"}));
    }

    // A template has a dozen layouts, but only the layouts that slides use are drawn.
    void aLayoutNoSlideUsesIsntRead()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::oneSlide({"Arial"});
        parts.insert("ppt/slideLayouts/slideLayout9.xml", syntheticdeck::layout({"Unused Layout Font"}));
        QCOMPARE(readDeckFonts(deck(parts)).fonts, QStringList{"Arial"});
    }

    void aFontNamedInTwoCasesIsListedOnce()
    {
        const QStringList fonts = readDeckFonts(deck(syntheticdeck::oneSlide({"Open Sans", " open sans "}))).fonts;
        QCOMPARE(fonts.size(), 1);
        QCOMPARE(fonts.first().toLower(), QString("open sans"));
    }

    // Decks saved as "Strict Open XML" use other namespace names for the same elements.
    void aStrictOpenXmlDecksFontsAreRead()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::oneSlide({"+mn-lt", "League Gothic"}, {}, {}, "Major", "Montserrat");
        for (QByteArray &part : parts)
            part.replace(syntheticdeck::kA, "http://purl.oclc.org/ooxml/drawingml/main");
        QCOMPARE(readDeckFonts(deck(parts)).fonts, (QStringList{"League Gothic", "Montserrat"}));
    }

    // A slide with no layout still has its own fonts read.
    void aSlideWithNoRelationshipsIsReadAlone()
    {
        const DeckFontsRead read = readDeckFonts(deck({{"ppt/slides/slide1.xml", syntheticdeck::slide({"Arial", "+mj-lt"})}}));
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        QCOMPARE(read.fonts, QStringList{"Arial"});
    }

    // The reader skips a part that says it's bigger than any slide's XML.
    void aPartOverTheSizeCapIsSkipped()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::oneSlide({"Arial"});
        QByteArray big = syntheticdeck::slide({"Too Big Font"});
        big.append(QByteArray(17 * 1024 * 1024, ' '));
        parts.insert("ppt/slides/slide2.xml", big);
        parts.insert("ppt/slides/_rels/slide2.xml.rels", parts.value("ppt/slides/_rels/slide1.xml.rels"));
        QCOMPARE(readDeckFonts(deck(parts)).fonts, QStringList{"Arial"});
    }

    // A part whose headers say it's small is still skipped once it inflates past the cap (#488).
    void aPartThatUnderstatesItsSizeIsSkipped()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::oneSlide({"Arial"});
        QByteArray big = syntheticdeck::slide({"Too Big Font"});
        big.append(QByteArray(17 * 1024 * 1024, ' '));
        parts.insert("ppt/slides/slide2.xml", big);
        parts.insert("ppt/slides/_rels/slide2.xml.rels", parts.value("ppt/slides/_rels/slide1.xml.rels"));
        const QString path = deck(parts);
        stateSize(path, "ppt/slides/slide2.xml", 100);
        QCOMPARE(readDeckFonts(path).fonts, QStringList{"Arial"});
    }

    void aCancelledReadReturnsNoFonts()
    {
        const std::atomic_bool cancel = true;
        const DeckFontsRead read = readDeckFonts(deck(syntheticdeck::oneSlide({"Arial"})), &cancel);
        QVERIFY(read.fonts.isEmpty());
        QCOMPARE(read.error, QString("Cancelled."));
    }

    // A part that declares a DTD is refused before its entities expand (#346 review), here in a
    // typeface attribute: package parts can't have one (Open Packaging Conventions).
    void aPartWithADtdIsntRead()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::oneSlide({"Arial", "FONT"});
        QByteArray &slide = parts["ppt/slides/slide1.xml"];
        slide.insert(slide.indexOf("<p:sld"), "<!DOCTYPE p:sld [<!ENTITY f \"Declared Font\">]>");
        slide.replace("typeface=\"FONT\"", "typeface=\"&f;\"");
        QCOMPARE(readDeckFonts(deck(parts)).fonts, QStringList{});
    }

    // The same in UTF-32, which Qt detects from the bytes. Open Packaging Conventions allow only
    // UTF-8 and UTF-16, so the part is refused, here with 1M references to a 4000-character entity.
    void aUtf32PartWithADtdIsntRead()
    {
        QMap<QString, QByteArray> parts = syntheticdeck::oneSlide({"Arial", "FONT"});
        QString slide = QString::fromUtf8(parts["ppt/slides/slide1.xml"]);
        slide.insert(slide.indexOf("<p:sld"), "<!DOCTYPE p:sld [<!ENTITY f \"" + QString(4000, 'f') + "\">]>");
        slide.replace("typeface=\"FONT\"", "typeface=\"" + QString("&f;").repeated(1000000) + "\"");
        slide.replace("encoding=\"UTF-8\"", "encoding=\"UTF-32\"");
        QStringEncoder encoder(QStringConverter::Utf32LE, QStringConverter::Flag::WriteBom);
        parts["ppt/slides/slide1.xml"] = encoder(slide);
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(readDeckFonts(deck(parts)).fonts, QStringList{});
        QVERIFY2(timer.elapsed() < 5000, QByteArray::number(timer.elapsed()));
    }

    // A deck whose parts add up to more than the budget is reported, not read for an hour (#488
    // review): many entries can point at one part that inflates to the 16 MB cap.
    void aDeckOverTheReadBudgetIsReported()
    {
        const QString path = deck(syntheticdeck::oneSlide({"Arial"}));
        QCOMPARE(readDeckFonts(path, nullptr, 100000).fonts, QStringList{"Arial"});
        const DeckFontsRead read = readDeckFonts(path, nullptr, 1);
        QVERIFY(read.fonts.isEmpty());
        QCOMPARE(read.error, QString("The deck is too large to read."));
    }

    void aFileThatIsntAZipIsReported()
    {
        const QString path = m_dir.filePath("not-a-deck.pptx");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("PK but not really a zip");
        file.close();
        const DeckFontsRead read = readDeckFonts(path);
        QVERIFY(read.fonts.isEmpty());
        QVERIFY(!read.error.isEmpty());
        QVERIFY(!readDeckFonts(m_dir.filePath("missing.pptx")).error.isEmpty());
    }


    // A bare family name means the regular face, as it does in LibreOffice.
    void aFamilyNameResolvesToItsRegularFace()
    {
        QCOMPARE(resolveFont("Montserrat", m_installed), (FontFace{"Montserrat", "Regular", 400, false}));
        QCOMPARE(resolveFont("helveticaneue", m_installed), (FontFace{"Helvetica Neue", "Regular", 400, false}));
    }

    // Spike P4, Finding 5: decks name fonts as "Family Style", but font files store the family
    // and the style separately.
    void aFamilyAndStyleNameResolvesToThatFace()
    {
        QCOMPARE(resolveFont("Open Sans Semibold", m_installed), (FontFace{"Open Sans", "SemiBold", 600, false}));
        QCOMPARE(resolveFont("League Gothic Regular", m_installed), (FontFace{"League Gothic", "Regular", 400, false}));
        QCOMPARE(resolveFont("Open Sans Bold Italic", m_installed), (FontFace{"Open Sans", "Bold Italic", 700, true}));
        QCOMPARE(resolveFont("Helvetica Neue Light", m_installed), (FontFace{"Helvetica Neue", "Light", 300, false}));
    }

    // Font makers and PowerPoint don't agree on style names, but they agree on weights.
    void aStyleNamedOtherwiseResolvesByWeightAndSlant()
    {
        QCOMPARE(resolveFont("Helvetica Neue Normal", m_installed), (FontFace{"Helvetica Neue", "Regular", 400, false}));
        QCOMPARE(resolveFont("Open Sans Demibold", m_installed), (FontFace{"Open Sans", "SemiBold", 600, false}));
        QCOMPARE(resolveFont("Open Sans Bold Oblique", m_installed), (FontFace{"Open Sans", "Bold Italic", 700, true}));
        QCOMPARE(resolveFont("Helvetica Neue Oblique", m_installed), (FontFace{"Helvetica Neue", "Italic", 400, true}));
        // Fontconfig never sees the style part, so its punctuation doesn't matter.
        QCOMPARE(resolveFont("Open Sans Semi-Bold", m_installed), (FontFace{"Open Sans", "SemiBold", 600, false}));
    }

    void aFontThatIsntInstalledIsMissing_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("unknown family") << "Segoe UI";
        QTest::newRow("family installed, weight not") << "Open Sans Light";
        QTest::newRow("family installed, slant not") << "Montserrat Italic";
        QTest::newRow("a style that isn't a weight") << "Montserrat Shadow";
        // "Arial Black" is a family of its own, so its italic isn't Arial's.
        QTest::newRow("longest family wins") << "Arial Black Italic";
        QTest::newRow("a family name's start alone") << "Open";
        QTest::newRow("empty") << "";
        // Fontconfig ignores only case and spaces, so it wouldn't find "Open-Sans" either.
        QTest::newRow("punctuation fontconfig keeps") << "Open-Sans";
        QTest::newRow("a space fontconfig keeps") << QString("Open") + QChar(0x00A0) + "Sans";
    }

    void aFontThatIsntInstalledIsMissing()
    {
        QFETCH(QString, name);
        QCOMPARE(resolveFont(name, m_installed), std::nullopt);
    }

    void aFamilyThatEndsInAWeightWordIsThatFamily()
    {
        QCOMPARE(resolveFont("Arial Black", m_installed), (FontFace{"Arial Black", "Regular", 900, false}));
    }

    // LibreOffice finds a family by its name, but needs a rule for "Open Sans Semibold" (Finding 5).
    // A rule for "Arial" would force every Arial run to the regular face, so bold runs would draw as regular.
    void checkingADecksFontsListsTheMissingAndRulesForFamilyAndStyleNames()
    {
        const FontCheck check = checkFonts({"Arial", "Open Sans Semibold", "Segoe UI", "Helvetica Neue Light", "Aptos"}, m_installed);
        QCOMPARE(check.missing, (QStringList{"Segoe UI", "Aptos"}));
        QCOMPARE(check.rules.size(), 2);
        QCOMPARE(check.rules.at(0).name, QString("Open Sans Semibold"));
        QCOMPARE(check.rules.at(0).face, (FontFace{"Open Sans", "SemiBold", 600, false}));
        QCOMPARE(check.rules.at(1).name, QString("Helvetica Neue Light"));
    }

    // #518: LibreOffice 26.8 draws a font the deck embeds as EOT, so a font the Mac lacks isn't
    // missing when the deck embeds it.
    void anEmbeddedFontIsntMissing_data()
    {
        using syntheticdeck::eot;
        using Fonts = QList<syntheticdeck::EmbeddedFont>;
        QTest::addColumn<Fonts>("embedded");
        QTest::addColumn<QString>("presentationAttributes");
        QTest::addColumn<QString>("slideFont");
        const QString flag = "embedTrueTypeFonts=\"1\"";
        QTest::newRow("EOT 2.2") << Fonts{{"Lobster", {{"regular", eot("Lobster", "Lobster Regular")}}}} << flag << "Lobster";
        QTest::newRow("EOT 2.1") << Fonts{{"Lobster", {{"regular", eot("Lobster", "Lobster", 0, syntheticdeck::kEot21)}}}}
                                 << flag << "Lobster";
        QTest::newRow("EOT 1.0") << Fonts{{"Lobster", {{"regular", eot("Lobster", "Lobster", 0, syntheticdeck::kEot10)}}}}
                                 << flag << "Lobster";
        QTest::newRow("XOR-encrypted") << Fonts{{"Lobster", {{"regular", eot("Lobster", "Lobster", syntheticdeck::kEotXor)}}}}
                                       << flag << "Lobster";
        QTest::newRow("regular and bold")
            << Fonts{{"Lobster", {{"regular", eot("Lobster", "Lobster")}, {"bold", eot("Lobster", "Lobster Bold", 0, syntheticdeck::kEot22, "Bold")}}}}
            << flag << "Lobster";
        QTest::newRow("the full name") << Fonts{{"Lobster Two", {{"bold", eot("Lobster Two", "Lobster Two Bold")}}}} << flag
                                       << "Lobster Two Bold";
        QTest::newRow("another case and spacing") << Fonts{{"Lobster", {{"regular", eot("Lobster Two", "Lobster Two")}}}}
                                                  << flag << "lobstertwo";
        // LibreOffice finds the font under the header's name and under the list's typeface (#618).
        QTest::newRow("the list names it otherwise") << Fonts{{"Lobster Std", {{"regular", eot("Lobster", "Lobster")}}}}
                                                     << flag << "Lobster";
        QTest::newRow("the slide uses the list's name") << Fonts{{"Open Sauce Heavy", {{"regular", eot("Open Sauce", "Open Sauce Black")}}}}
                                                        << flag << "Open Sauce Heavy";
        QTest::newRow("the flag as true") << Fonts{{"Lobster", {{"regular", eot("Lobster", "Lobster")}}}}
                                          << "embedTrueTypeFonts=\"true\"" << "Lobster";
    }

    void anEmbeddedFontIsntMissing()
    {
        QFETCH(QList<syntheticdeck::EmbeddedFont>, embedded);
        QFETCH(QString, presentationAttributes);
        QFETCH(QString, slideFont);
        const auto deckParts = syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({slideFont, "Arial", "No Such Font"}),
                                                                embedded, presentationAttributes);
        PptxPackage package(deck(deckParts), nullptr);
        const QStringList fonts = fontsIn(package);
        const EmbeddedFonts read = embeddedFontsIn(package);
        QVERIFY2(package.error().isEmpty(), qPrintable(package.error()));
        QVERIFY(read.listed);
        QCOMPARE(checkFonts(fonts, m_installed, read.names).missing, QStringList{"No Such Font"});
    }

    // #518: after LibreOffice crashes on a deck's embedded fonts, the work copy loses
    // embedTrueTypeFonts, so LibreOffice ignores the list. Nothing else in the copy changes.
    void droppingTheEmbeddedFontsRemovesOnlyTheFlag_data()
    {
        QTest::addColumn<QByteArray>("presentation");
        QTest::addColumn<QByteArray>("expected");   // empty: left as it was
        const QByteArray list = "<p:embeddedFontLst><p:embeddedFont><p:font typeface=\"Lobster\"/></p:embeddedFont></p:embeddedFontLst>";
        const QByteArray ns = "xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"";
        QTest::newRow("prefixed") << "<?xml version=\"1.0\"?><p:presentation " + ns + " saveSubsetFonts=\"1\" embedTrueTypeFonts=\"1\">" + list + "</p:presentation>"
                                  << "<?xml version=\"1.0\"?><p:presentation " + ns + " saveSubsetFonts=\"1\">" + list + "</p:presentation>";
        QTest::newRow("unprefixed")
            << QByteArray("<presentation xmlns=\"http://schemas.openxmlformats.org/presentationml/2006/main\" embedTrueTypeFonts=\"true\"/>")
            << QByteArray("<presentation xmlns=\"http://schemas.openxmlformats.org/presentationml/2006/main\"/>");
        QTest::newRow("single quotes and spaces") << "<p:presentation " + ns + "\n  embedTrueTypeFonts = '1'>" + list + "</p:presentation>"
                                                  << "<p:presentation " + ns + ">" + list + "</p:presentation>";
        QTest::newRow("a > in an earlier attribute") << "<p:presentation " + ns + " x=\"a>b\" embedTrueTypeFonts=\"1\"/>"
                                                     << "<p:presentation " + ns + " x=\"a>b\"/>";
        QTest::newRow("no flag") << "<p:presentation " + ns + ">" + list + "</p:presentation>" << QByteArray();
        QTest::newRow("only on another element") << "<p:presentation " + ns + "><p:x embedTrueTypeFonts=\"1\"/></p:presentation>"
                                                 << QByteArray();
        QStringEncoder utf16(QStringConverter::Utf16LE, QStringConverter::Flag::WriteBom);
        QTest::newRow("UTF-16") << QByteArray(utf16(QString("<p:presentation " + ns + " embedTrueTypeFonts=\"1\"/>")))
                                << QByteArray();
    }

    void droppingTheEmbeddedFontsRemovesOnlyTheFlag()
    {
        QFETCH(QByteArray, presentation);
        QFETCH(QByteArray, expected);
        const QByteArray slide = syntheticdeck::slide({"Lobster"});
        const QString path = deck({{"_rels/.rels", syntheticdeck::rels({{"officeDocument", "ppt/presentation.xml"}})},
                                   {"ppt/presentation.xml", presentation},
                                   {"ppt/slides/slide1.xml", slide}});
        QCOMPARE(dropEmbeddedFonts(path), !expected.isEmpty());
        ZipReader zip(path);
        QCOMPARE(zip.read("ppt/presentation.xml", 100000), expected.isEmpty() ? presentation : expected);
        QCOMPARE(zip.read("ppt/slides/slide1.xml", 100000), slide);
    }

    void aDeckWithNoPresentationPartHasNoFlagToDrop()
    {
        QVERIFY(!dropEmbeddedFonts(deck(syntheticdeck::oneSlide({"Lobster"}))));
        QVERIFY(!dropEmbeddedFonts(m_dir.filePath("missing.pptx")));
    }

    // A font part past the read budget leaves that font missing, but the fonts and notes read
    // before it still count (#518).
    void aFontPartPastTheReadBudgetIsntAPackageError()
    {
        const QString path = deck({{"ppt/fonts/font1.fntdata", syntheticdeck::eot("Lobster", "Lobster")}});
        PptxPackage package(path, nullptr, 1);
        QVERIFY(!package.readStart("ppt/fonts/font1.fntdata", kMaxEmbeddedFontHeaderBytes).isEmpty());
        QVERIFY(package.readStart("ppt/fonts/font1.fntdata", kMaxEmbeddedFontHeaderBytes).isEmpty());
        QCOMPARE(package.error(), QString());
    }

    // A false warning is better than a silent substitution. A font stays missing unless
    // LibreOffice 26.8 is known to draw it (spike #516).
    void anEmbeddedFontLibreOfficeWontDrawIsMissing_data()
    {
        using syntheticdeck::eot;
        using Fonts = QList<syntheticdeck::EmbeddedFont>;
        QTest::addColumn<Parts>("parts");
        QTest::addColumn<bool>("listed");
        const auto deckWith = [](const Fonts &fonts, const QString &attributes = "embedTrueTypeFonts=\"1\"") {
            return syntheticdeck::withEmbeddedFonts(syntheticdeck::oneSlide({"Lobster"}), fonts, attributes);
        };
        const QByteArray lobster = eot("Lobster", "Lobster");
        QTest::newRow("no list") << syntheticdeck::oneSlide({"Lobster"}) << false;
        QTest::newRow("no embedTrueTypeFonts") << deckWith({{"Lobster", {{"regular", lobster}}}}, "") << false;
        QTest::newRow("embedTrueTypeFonts off") << deckWith({{"Lobster", {{"regular", lobster}}}}, "embedTrueTypeFonts=\"0\"")
                                                << false;
        QTest::newRow("an empty list") << deckWith({}) << false;
        QTest::newRow("an entry with no parts") << deckWith({{"Lobster", {}}}) << true;
        QTest::newRow("a bare TrueType part") << deckWith({{"Lobster", {{"regular", QByteArray("\0\1\0\0", 4) + "glyf"}}}})
                                              << true;
        QTest::newRow("MicroType Express") << deckWith({{"Lobster", {{"regular", eot("Lobster", "Lobster", syntheticdeck::kEotMtx)}}}})
                                           << true;
        QTest::newRow("EOT regular, bare TrueType bold")
            << deckWith({{"Lobster", {{"regular", lobster}, {"bold", QByteArray("\0\1\0\0", 4) + "glyf"}}}}) << true;
        QTest::newRow("a part that doesn't exist") << deckWith({{"Lobster", {{"regular", lobster}, {"bold", {}}}}}) << true;
        QTest::newRow("an unknown EOT version")
            << deckWith({{"Lobster", {{"regular", eot("Lobster", "Lobster", 0, 0x00030000)}}}}) << true;
        QTest::newRow("a header cut short") << deckWith({{"Lobster", {{"regular", lobster.first(90)}}}}) << true;
        // The full name starts past the first 64 KB of the part, which is all the check reads.
        QTest::newRow("a header over the cap")
            << deckWith({{"Lobster", {{"regular", eot(QString(32000, 'f'), "Lobster", 0, syntheticdeck::kEot22, QString(32000, 's'))}}}})
            << true;

        auto dangling = deckWith({{"Lobster", {{"regular", lobster}}}});
        dangling["ppt/presentation.xml"].replace("r:id=\"rId2\"", "r:id=\"rId9\"");
        QTest::newRow("a dangling relationship") << dangling << true;
        // A relationship with no Id must not stand in for a part with no r:id.
        auto noIds = deckWith({{"Lobster", {{"regular", lobster}}}});
        noIds["ppt/presentation.xml"].replace(" r:id=\"rId2\"", "");
        noIds["ppt/_rels/presentation.xml.rels"].replace("Id=\"rId2\" ", "");
        QTest::newRow("no r:id, and a relationship with no Id") << noIds << true;
        auto malformed = deckWith({{"Lobster", {{"regular", lobster}}}});
        malformed["ppt/presentation.xml"].replace("</p:embeddedFont>", "</p:embedded>");
        QTest::newRow("a malformed list") << malformed << false;
    }

    void anEmbeddedFontLibreOfficeWontDrawIsMissing()
    {
        QFETCH(Parts, parts);
        QFETCH(bool, listed);
        PptxPackage package(deck(parts), nullptr);
        const QStringList fonts = fontsIn(package);
        const EmbeddedFonts read = embeddedFontsIn(package);
        QVERIFY2(package.error().isEmpty(), qPrintable(package.error()));
        QCOMPARE(read.listed, listed);
        QCOMPARE(checkFonts(fonts, m_installed, read.names).missing, QStringList{"Lobster"});
    }
};

QTEST_GUILESS_MAIN(DeckFontsTest)
#include "tst_deckfonts.moc"
