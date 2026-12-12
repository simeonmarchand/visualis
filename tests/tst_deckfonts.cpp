#include "deck/deckfonts.h"
#include "syntheticdeck.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

// Tests reading the fonts a deck asks for (#484).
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

private slots:
    void theFontsOfASlideAndItsLayoutAndMasterAreRead()
    {
        const DeckFontsRead read = readDeckFonts(deck(syntheticdeck::oneSlide({"League Gothic Regular", "cs:Arial"},
                                                                              {"Open Sans Semibold"}, {"ea:MS Gothic"})));
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        QCOMPARE(read.fonts, (QStringList{"Arial", "League Gothic Regular", "MS Gothic", "Open Sans Semibold"}));
    }

    // A master's text styles usually name "+mj-lt" (the theme's heading font) and "+mn-lt" (its
    // body font). A deck pasted together from two decks has two masters, each with its theme.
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
        // A theme no slide uses, as a notes master's is.
        parts.insert("ppt/theme/theme3.xml", theme("Unused Heading", "Unused Body"));

        const DeckFontsRead read = readDeckFonts(deck(parts));
        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        // The themes' empty East Asian fonts and per-script fallbacks ("Yu Gothic") aren't fonts the deck asks for.
        QCOMPARE(read.fonts, (QStringList{"Bebas Neue", "Montserrat", "Playfair Display"}));
    }

    // A template carries a dozen layouts; only the ones slides use are drawn.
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
};

QTEST_GUILESS_MAIN(DeckFontsTest)
#include "tst_deckfonts.moc"
