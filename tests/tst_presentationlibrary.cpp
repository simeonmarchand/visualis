#include "deckharness.h"
#include "fakesoffice.h"
#include "library/library.h"
#include "library/presentationlibrary.h"
#include "media/mediafiles.h"
#include "otherprogram.h"
#include "presentation/presentationstore.h"

#include <QDir>
#include <QFile>
#include <QtTest>

using namespace visualis;

// Tests the library's presentations (#491). The library lists them, adds them to any service,
// and deletes them.
class PresentationLibraryTest : public DeckHarness
{
    Q_OBJECT

    // Adds a presentation with slides `names` to the end of the open service and returns its id.
    QUuid addDeck(const QString &title, const QStringList &names) { return addDeck(m_services->openId(), title, names); }

    // Adds the presentation to service `serviceId`, whether or not that service is open.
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
    // #540 thermo. Without a song library there is nothing to follow, and nothing warns.
    void withoutASongLibraryItConnectsToNothing()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral("connect")));
        PresentationLibrary presentations(nullptr, nullptr, nullptr);
        QVERIFY(presentations.presentations().isEmpty());
    }

    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // The operator can add a presentation imported for one service to another service (#491).
    // The new item takes the presentation's title and shows its slides.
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

    // The library lists every presentation by title, with its first slide as the thumbnail
    // (#491). It updates when a deck is added to any service. The sidebar's filter filters the
    // list.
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

    // Before deleting a presentation, the library names the services that show it. The delete
    // removes its slide files. Its items stay, and the preflight says they show nothing (#528).
    // Once the service loads again, they're placeholders with their titles.
    void deletingAPresentationDeletesItsSlidesAndLeavesPlaceholders()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one", "two"});
        const QString slide = slidePath(sermon, 0);
        QVERIFY(QFile::exists(slide));
        QCOMPARE(presentations()->usedBy(id(sermon)).toStringList(), QStringList{"Sunday"});

        QVERIFY(presentations()->remove(id(sermon)));
        QCOMPARE(listed(), QStringList());
        QVERIFY(!QFile::exists(slide));
        QCOMPARE(itemTitles(), QStringList{"Sermon"});
        QVERIFY(!row(0).value("hasSlides").toBool());
        const QString missing = row(0).value("missing").toString();
        QVERIFY2(missing.contains("isn't in the library"), qPrintable(missing));
        QCOMPARE(row(0).value("mediaWarnings").toString(), QString());   // it has no media to check
        QCOMPARE(m_services->preflightSummary(),
                 QStringLiteral("1 item shows nothing: its song or presentation isn't in the library."));

        QVERIFY(m_services->openService(m_services->openId()));
        QCOMPARE(row(0).value("kind").toString(), QStringLiteral("placeholder"));
        QCOMPARE(row(0).value("missing").toString(), missing);
    }

    // The service list's red marker and Show mode's service grid mark only the item that a
    // deleted presentation left (#528).
    void theItemOfADeletedPresentationIsMarked()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one"});
        addDeck("Announcements", {"two"});
        QVERIFY(presentations()->remove(id(sermon)));

        QQuickWindow *window = loadOperatorWindow();
        QTRY_VERIFY(shown(window, "itemWarning0"));
        QQuickItem *marker = item(window, "itemWarning0");
        const QString toolTip = marker->property("toolTipText").toString();
        QVERIFY2(toolTip.contains("isn't in the library"), qPrintable(toolTip));
        const auto *theme = m_engine->singletonInstance<QObject *>("Visualis.Ui", "Theme");
        QCOMPARE(marker->property("color").value<QColor>(), theme->property("danger").value<QColor>());
        QVERIFY(!item(window, "itemWarning1")->isVisible());

        QTRY_VERIFY(item(window, "gridHeaderMissing0")->isVisible());
        QVERIFY(!item(window, "gridHeaderMissing1")->isVisible());
    }

    // A live presentation can't be deleted, because its slide files are on screen.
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

    // Removing an item keeps its presentation, so each week's deck would stay in the library
    // forever. One action deletes every presentation that no service shows, except a live one.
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

    // A deck takes seconds to convert, and the operator may open another service meanwhile.
    void aDeckSavedIntoAServiceThatIsntOpenIsListed()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->createService("Midweek"));
        QCOMPARE(listed(), QStringList());
        addDeck(sunday, "Sermon", {"one"});
        QCOMPARE(listed("details"), QStringList{"1 slide, in 1 service"});
    }

    // Two delete dialogs can be open on the same presentation. When the second dialog deletes,
    // it reports why nothing happened.
    void deletingAPresentationThatsGoneIsReported()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one"});
        QVERIFY(presentations()->remove(id(sermon)));
        QVERIFY(!presentations()->remove(id(sermon)));
        QCOMPARE(presentations()->report(),
                 QStringLiteral("Nothing was deleted: that presentation is no longer in the library."));
    }

    // A delete that failed because the library was busy leaves its report. A retry that works
    // clears it, so the old error doesn't stay under a list that no longer has the deck.
    void aDeleteThatWorksClearsAnEarlierError()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one"});
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!presentations()->remove(id(sermon)));
            QCOMPARE(presentations()->report(),
                     QStringLiteral("Couldn't delete \"Sermon\": another program is using the library. Try again."));
        }
        QVERIFY(presentations()->remove(id(sermon)));
        QCOMPARE(presentations()->report(), QString());
    }

    // Smoke test. The × closes the list's message (#619).
    void theMessageCloses()
    {
        QVERIFY(m_services->createService("Sunday"));
        addDeck("Sermon", {"one"});
        // The log keeps the message once it's closed.
        QTest::ignoreMessage(QtInfoMsg, "Every presentation is in a service.");
        QVERIFY(!presentations()->removeUnused());
        QCOMPARE(presentations()->report(), QStringLiteral("Every presentation is in a service."));
        QQuickWindow *window = loadOperatorWindow();
        click(window, "mediaTab");
        click(window, "mediaKindPresentations");
        QTRY_VERIFY(shown(window, "presentationReport"));
        QVERIFY(waitForReportLine(window, "presentationReport"));
        click(window, "presentationReportClose");
        QCOMPARE(presentations()->report(), QString());
        QTRY_VERIFY(!shown(window, "presentationReport"));
    }

    // Another program deleted the row, and nothing told the list.
    void aPresentationDeletedElsewhereIsReportedGone()
    {
        QVERIFY(m_services->createService("Sunday"));
        const QUuid sermon = addDeck("Sermon", {"one"});
        QCOMPARE(listed(), QStringList{"Sermon"});
        writeOutside("DELETE FROM presentation WHERE id = ?", {id(sermon)});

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
