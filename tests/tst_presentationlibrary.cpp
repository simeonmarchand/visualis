#include "deckharness.h"
#include "fakesoffice.h"
#include "library/library.h"
#include "library/presentationlibrary.h"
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
    QUuid addDeck(const QString &title, const QStringList &names) { return addDeck(m_services->openId(), title, names); }

    // Adds it to service `serviceId`, open or not.
    QUuid addDeck(const QString &serviceId, const QString &title, const QStringList &names)
    {
        Presentation p;
        p.title = title;
        QStringList partials;
        for (const DeckSlide &s : convertedSlides(names)) {
            p.slides << PresentationSlide{s.contentHash, mediaFileFor(s.contentHash, kDeckSlideExtension), s.size};
            partials << s.partial;
        }
        const std::optional<ServiceList::Placement> end = m_services->placementFor(serviceId, -1);
        if (!end || !m_services->addPresentation(serviceId, p, partials, *end).ok)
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

    PresentationLibrary *presentations() const
    {
        return m_engine->singletonInstance<PresentationLibrary *>("Visualis.Ui", "PresentationLibrary");
    }

    QStringList listed(const char *field = "title") const
    {
        QStringList out;
        for (const QVariant &p : presentations()->presentations())
            out << p.toMap().value(field).toString();
        return out;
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

    // The library lists every presentation by title (#491), with its first slide as the
    // thumbnail, and follows decks added to services. The sidebar's filter filters it.
    void theLibraryListsPresentationsAndFollowsNewOnes()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one", "two"});
        QCOMPARE(listed(), QStringList{"Sermon"});
        addDeck("Announcements", {"three"});
        QCOMPARE(listed(), (QStringList{"Announcements", "Sermon"}));
        QCOMPARE(listed("details"), (QStringList{"1 slide, in 1 service", "2 slides, in 1 service"}));
        QCOMPARE(presentations()->presentations()[1].toMap().value("thumbnail").toUrl(),
                 QUrl::fromLocalFile(slidePath(sermon, 0)));

        presentations()->setSearch("serm");
        QCOMPARE(listed(), QStringList{"Sermon"});
        presentations()->setSearch("");
        m_services->removeItem(m_services->openId(), row(0).value("id").toString());
        QCOMPARE(listed("details"), (QStringList{"1 slide, in 1 service", "2 slides, in no service"}));
        QCOMPARE(presentations()->unusedCount(), 1);
    }

    // Deleting a presentation names the services that show it first, deletes its slide files,
    // and its items stay, showing nothing.
    void deletingAPresentationDeletesItsSlidesAndEmptiesItsItems()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one", "two"});
        const QString slide = slidePath(sermon, 0);
        QVERIFY(QFile::exists(slide));
        QCOMPARE(presentations()->usedBy(id(sermon)), QStringList{"Sunday"});

        QVERIFY(presentations()->remove(id(sermon)));
        QCOMPARE(listed(), QStringList());
        QVERIFY(!QFile::exists(slide));
        QCOMPARE(itemTitles(), QStringList{"Sermon"});
        QVERIFY(!row(0).value("hasSlides").toBool());
    }

    // Its slide files are on screen, so a live presentation can't be deleted.
    void aLivePresentationIsntDeleted()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one", "two"});
        QVERIFY(m_services->goLive(0));

        QVERIFY(!presentations()->remove(id(sermon)));
        QCOMPARE(presentations()->report(),
                 QStringLiteral("Couldn't delete \"Sermon\": it's live. Show something else before deleting it."));
        QCOMPARE(listed(), QStringList{"Sermon"});
        QVERIFY(QFile::exists(slidePath(sermon, 0)));
    }

    // Removing an item keeps its presentation, so each week's deck would stay forever. One action
    // deletes every presentation no service shows, except one that's still live.
    void unusedPresentationsAreDeletedTogetherExceptALiveOne()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid kept = addDeck("Kept", {"one"});
        const QUuid old = addDeck("Old", {"two"});
        const QUuid live = addDeck("Live", {"three"});
        QVERIFY(m_services->goLive(2));
        QVERIFY(m_services->removeItem(m_services->openId(), row(2).value("id").toString()));
        QVERIFY(m_services->removeItem(m_services->openId(), row(1).value("id").toString()));
        QCOMPARE(presentations()->unusedCount(), 2);
        const QString oldSlide = slidePath(old, 0);

        QVERIFY(presentations()->removeUnused());
        QCOMPARE(listed(), (QStringList{"Kept", "Live"}));
        QVERIFY(!QFile::exists(oldSlide));
        QVERIFY(QFile::exists(slidePath(live, 0)));
        QVERIFY(QFile::exists(slidePath(kept, 0)));
        QCOMPARE(presentations()->report(),
                 QStringLiteral("Deleted 1 unused presentation. \"Live\" is live, so it wasn't deleted."));

        QVERIFY(m_services->goLive(0));
        QVERIFY(presentations()->removeUnused());
        QCOMPARE(listed(), QStringList{"Kept"});
        QCOMPARE(presentations()->report(), QStringLiteral("Deleted 1 unused presentation."));
        QVERIFY(!presentations()->removeUnused());
        QCOMPARE(presentations()->report(), QStringLiteral("Every presentation is in a service."));
    }

    // A deck converts for seconds, and the operator may open another service meanwhile.
    void aDeckSavedIntoAServiceThatIsntOpenIsListed()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->createService("Midweek"));
        QCOMPARE(listed(), QStringList());
        addDeck(sunday, "Sermon", {"one"});
        QCOMPARE(listed("details"), QStringList{"1 slide, in 1 service"});
    }

    // Two delete dialogs can be open on the same presentation; the second one's delete says why
    // nothing happened.
    void deletingAPresentationThatsGoneIsReported()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one"});
        QVERIFY(presentations()->remove(id(sermon)));
        QVERIFY(!presentations()->remove(id(sermon)));
        QCOMPARE(presentations()->report(),
                 QStringLiteral("Nothing was deleted: that presentation is no longer in the library."));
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
