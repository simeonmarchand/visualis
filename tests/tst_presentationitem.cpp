#include "deck/deckimport.h"
#include "library/library.h"
#include "live/liveitem.h"
#include "media/mediafiles.h"
#include "operatorharness.h"
#include "otherprogram.h"

#include <QDir>
#include <QFile>
#include <QtTest>

using namespace visualis;

// A deck converted to slide images becomes a presentation item in the service (#345): the slides
// are published into media/ and saved with the item in one step, then show and step like a song.
class PresentationItemTest : public OperatorHarness
{
    Q_OBJECT

    QString libraryFolder() const { return m_dir.filePath(QString::number(m_libraries)); }
    QString mediaFolder() const { return m_songs->library()->mediaPath(); }

    // Slide images as DeckImport leaves them: partial copies in media/.partial/.
    QList<DeckSlide> convertedSlides(const QStringList &names)
    {
        QList<DeckSlide> slides;
        for (const QString &name : names) {
            const PartialCopy c = writeToPartial(name.toUtf8(), mediaFolder(), kDeckSlideExtension);
            if (!c.ok())
                qFatal("couldn't write a partial slide");
            slides << DeckSlide{c.hash, c.path, QSize(1920, 1080)};
        }
        return slides;
    }

    QString published(const DeckSlide &s) const
    {
        return QDir(QFileInfo(mediaFolder()).canonicalFilePath()).filePath(mediaFileFor(s.contentHash, kDeckSlideExtension));
    }

    static QString imageOf(const QVariant &slideMap)
    {
        return slideMap.toMap().value("content").value<Content>().image;
    }

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void aConvertedDeckIsPublishedAndAddedAsOneItem()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QList<DeckSlide> slides = convertedSlides({"slide one", "slide two"});

        const ServiceStore::Result r =
            m_services->addPresentation(m_services->openId(), "Sermon", "/decks/Sermon.pptx", slides, -1);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(m_services->items().size(), 1);
        QCOMPARE(m_services->items()[0].toMap().value("kind").toString(), QStringLiteral("presentation"));
        QCOMPARE(m_services->items()[0].toMap().value("title").toString(), QStringLiteral("Sermon"));
        for (const DeckSlide &s : slides) {
            QVERIFY(!QFile::exists(s.partial));
            QVERIFY(QFile::exists(published(s)));
        }

        // Selected, it shows one tile per slide, each with its image.
        QCOMPARE(m_services->selectedIndex(), 0);
        const QVariantList tiles = m_services->selectedSlides();
        QCOMPARE(tiles.size(), 2);
        QCOMPARE(imageOf(tiles[0]), published(slides[0]));
        QCOMPARE(imageOf(tiles[1]), published(slides[1]));

        // It steps like a song, each slide's image on the content layer.
        QVERIFY(m_services->goLive(0));
        QCOMPARE(m_live->content().image, published(slides[0]));
        QVERIFY(m_live->next());
        QCOMPARE(m_live->content().image, published(slides[1]));

        // The next library change sweeps files no row uses; the slides' have rows.
        QVERIFY(m_songs->openLibrary(libraryFolder()));
        QVERIFY(m_services->openService(m_services->services()[0].toMap().value("id").toString()));
        m_services->select(0);
        QCOMPARE(m_services->selectedSlides().size(), 2);
        for (const DeckSlide &s : slides)
            QVERIFY(QFile::exists(published(s)));
    }

    // With another program holding the library, nothing is published or saved, so the caller
    // can try again with the same partial copies.
    void aBusyLibraryPublishesNothing()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QList<DeckSlide> slides = convertedSlides({"slide one"});
        {
            OtherProgram other(libraryFolder());
            QVERIFY(other.holdWriteLock());
            const ServiceStore::Result r = m_services->addPresentation(m_services->openId(), "Sermon", {}, slides, -1);
            QVERIFY(!r.ok);
            QVERIFY(r.busy);
            QVERIFY(QFile::exists(slides[0].partial));
            QVERIFY(!QFile::exists(published(slides[0])));
            QCOMPARE(m_services->items().size(), 0);
        }
        QVERIFY(m_services->addPresentation(m_services->openId(), "Sermon", {}, slides, -1).ok);
        QCOMPARE(m_services->items().size(), 1);
        QVERIFY(QFile::exists(published(slides[0])));
    }

    // A deck finished converting after the operator opened another service still goes into
    // the one it was dropped on, at its end.
    void aDeckGoesIntoItsServiceEvenWhenAnotherIsOpen()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addHeader(sunday, "Welcome"));
        QVERIFY(m_services->createService("Wednesday"));
        const QList<DeckSlide> slides = convertedSlides({"slide one"});
        QVERIFY(m_services->addPresentation(sunday, "Sermon", {}, slides, 0).ok);
        QCOMPARE(m_services->items().size(), 0);   // Wednesday's
        QVERIFY(m_services->openService(sunday));
        QCOMPARE(m_services->items().size(), 2);
        QCOMPARE(m_services->items()[1].toMap().value("kind").toString(), QStringLiteral("presentation"));
    }
};

QTEST_MAIN(PresentationItemTest)
#include "tst_presentationitem.moc"
