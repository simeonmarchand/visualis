#include "deckharness.h"
#include "fakesoffice.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "presentation/presentationstore.h"

#include <QDir>
#include <QFile>
#include <QtTest>

using namespace visualis;

// The library's presentations (#491): listed, added to any service, and deleted.
class PresentationLibraryTest : public DeckHarness
{
    Q_OBJECT

    // Adds a presentation of slides `names` to the open service, at the end, and returns its id.
    QUuid addDeck(const QString &title, const QStringList &names)
    {
        Presentation p;
        p.title = title;
        QStringList partials;
        for (const DeckSlide &s : convertedSlides(names)) {
            p.slides << PresentationSlide{s.contentHash, mediaFileFor(s.contentHash, kDeckSlideExtension), s.size};
            partials << s.partial;
        }
        const std::optional<ServiceList::Placement> end = m_services->placementFor(m_services->openId(), -1);
        if (!end || !m_services->addPresentation(m_services->openId(), p, partials, *end).ok)
            qFatal("couldn't add the test presentation");
        for (const PresentationStore::Summary &s : PresentationStore(*m_songs->library()).list()) {
            if (s.title == title)
                return s.id;
        }
        qFatal("the test presentation isn't listed");
    }

    static QString id(const QUuid &uuid) { return uuid.toString(QUuid::WithoutBraces); }

    QString slidePath(const QUuid &presentation, int slide) const
    {
        const std::optional<Presentation> p = PresentationStore(*m_songs->library()).load(presentation);
        return p ? QDir(mediaFolder()).filePath(p->slides.value(slide).file) : QString();
    }

    QStringList itemTitles() const
    {
        QStringList out;
        for (const QVariant &item : m_services->items())
            out << item.toMap().value("title").toString();
        return out;
    }

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // A presentation imported for one service can be added to another (#491). The item is titled
    // as the presentation and shows its slides.
    void aStoredPresentationIsAddedToAnotherService()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one", "two"});
        QVERIFY(m_services->createService("Midweek"));
        QVERIFY(m_services->addText(m_services->openId(), "Welcome", ""));
        QVERIFY(m_services->addText(m_services->openId(), "Close", ""));

        QVERIFY(m_services->addStoredPresentation(m_services->openId(), id(sermon), 1));
        QCOMPARE(itemTitles(), (QStringList{"Welcome", "Sermon", "Close"}));
        QCOMPARE(m_services->selectedIndex(), 1);
        QVERIFY(row(1).value("hasSlides").toBool());
    }

    void aDeletedPresentationIsntAdded()
    {
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(!m_services->addStoredPresentation(m_services->openId(), id(QUuid::createUuid()), -1));
        QVERIFY(m_services->items().isEmpty());
        QCOMPARE(m_services->report(), QStringLiteral("Nothing was added: that presentation is no longer in the library."));
    }
};

FAKESOFFICE_TEST_MAIN(PresentationLibraryTest, QTEST_MAIN_SETUP())
#include "tst_presentationlibrary.moc"
