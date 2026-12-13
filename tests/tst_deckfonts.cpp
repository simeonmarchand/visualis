#include "deck/deckfonts.h"
#include "syntheticdeck.h"

#include <QElapsedTimer>
#include <QStringEncoder>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

using namespace visualis;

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
};

QTEST_GUILESS_MAIN(DeckFontsTest)
#include "tst_deckfonts.moc"
