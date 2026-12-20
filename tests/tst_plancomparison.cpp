#include "library/servicelist.h"
#include "live/plancomparison.h"
#include "library/songlibrary.h"
#include "pco/pcoclient.h"
#include "pco/planimporter.h"
#include "service/servicestore.h"

#include "fakeplanningcenter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <optional>

using namespace visualis;
using namespace visualis::testing;
using Compared = PlanCheck::Comparison::State;

// #546: the pre-service check compares the open service with its Planning Center plan, against
// a fake Planning Center and a real library. The read runs in the background and never offers or
// saves the re-import.
class PlanComparisonTest : public QObject
{
    Q_OBJECT

    QNetworkAccessManager m_network;
    QTemporaryDir m_dir;
    int m_n = 0;

    // A library with the sample plan imported, and the importer that imported it.
    struct Imported {
        SongLibrary songs;
        FakePlanningCenter server;
        PlanImporter importer;
        QString id;
    };
    bool importSample(Imported &s)
    {
        if (!s.songs.openLibrary(m_dir.filePath(QString::number(++m_n))))
            return false;
        serveFixtures(s.server);
        s.importer.setSongLibrary(&s.songs);
        s.importer.setClient(fakeClient(m_network, s.server.url()));
        QSignalSpy imported(&s.importer, &PlanImporter::imported);
        s.importer.importPlan("1001", "5001");
        if (!idle(s.importer) || imported.size() != 1)
            return false;
        s.id = imported[0][0].toString();
        return true;
    }

    // The plan as imported, for one more read: the fake server's queue of item pages is spent after each.
    static void serveThePlanAgain(FakePlanningCenter &server)
    {
        server.clear(kItems);
        server.on(kItems, {"items_page1.json", "items_page2.json"});
    }

    // The planner's week: Worship retitled, Song Two (9005) taken out.
    static void changeThePlan(FakePlanningCenter &server)
    {
        server.clear(kItems);
        server.onBody(kItems, fixtureWith("items_page1.json", [](QJsonArray &items) {
            retitle(items, "9002", "Worship Set");
        }));
        server.onBody(kItems, fixtureWith("items_page2.json", [](QJsonArray &items) { items.removeAt(0); }));
    }

    // Runs comparePlan and waits for its answer.
    static std::optional<PcoResult<ReimportProposal>> compare(PlanImporter &importer, const QString &id)
    {
        std::optional<PcoResult<ReimportProposal>> answer;
        importer.comparePlan(QUuid::fromString(id), [&answer](PcoResult<ReimportProposal> r) { answer = std::move(r); });
        (void)QTest::qWaitFor([&] { return answer.has_value(); }, 5000);   // the caller checks the answer
        return answer;
    }

    static QStringList kinds(const QList<ReimportChange> &changes)
    {
        QStringList out;
        for (const ReimportChange &c : changes) {
            switch (c.kind) {
            case ReimportChange::Kind::Changed: out << "changed:" + c.field; break;
            case ReimportChange::Kind::Removed: out << "removed"; break;
            default: out << "other"; break;
            }
        }
        return out;
    }

private slots:
    void anUnchangedPlanHasNoChanges()
    {
        Imported s;
        QVERIFY(importSample(s));
        serveThePlanAgain(s.server);
        const QString status = s.importer.status();
        QSignalSpy busy(&s.importer, &PlanImporter::busyChanged);
        const auto answer = compare(s.importer, s.id);
        QVERIFY(answer);
        QVERIFY2(answer->ok(), qPrintable(answer->error.message));
        QCOMPARE(answer->value.changes, QList<ReimportChange>());
        // In the background: the import's busy state and status are the operator's.
        QCOMPARE(busy.size(), 0);
        QCOMPARE(s.importer.status(), status);
    }

    // The diff Update from Planning Center would show, without offering or saving it.
    void aChangedPlanGivesTheReimportDiff()
    {
        Imported s;
        QVERIFY(importSample(s));
        const Service before = *ServiceStore(*s.songs.library()).load(QUuid::fromString(s.id));
        changeThePlan(s.server);
        QSignalSpy offered(&s.importer, &PlanImporter::reimportChanged);
        const auto answer = compare(s.importer, s.id);
        QVERIFY(answer && answer->ok());
        QCOMPARE(kinds(answer->value.changes), (QStringList{"changed:title", "removed"}));
        QCOMPARE(offered.size(), 0);
        QVERIFY(s.importer.reimportServiceId().isEmpty());
        QCOMPARE(*ServiceStore(*s.songs.library()).load(QUuid::fromString(s.id)), before);
    }

    void signedOutSaysSo()
    {
        Imported s;
        QVERIFY(importSample(s));
        s.importer.setClient(std::make_unique<PcoClient>(&m_network, s.server.url(), [] { return nullptr; }));
        const auto answer = compare(s.importer, s.id);
        QVERIFY(answer);
        QCOMPARE(answer->error.kind, PcoError::NotSignedIn);
        QCOMPARE(answer->error.message, QStringLiteral("Not signed in to Planning Center."));
    }

    void aFailedReadSaysWhy()
    {
        Imported s;
        QVERIFY(importSample(s));
        s.importer.setClient(fakeClient(m_network, QUrl("http://127.0.0.1:1/services/v2/")));   // nothing listens there
        const QString status = s.importer.status();
        const auto answer = compare(s.importer, s.id);
        QVERIFY(answer);
        QVERIFY(!answer->ok());
        QVERIFY(!answer->error.message.isEmpty());
        QCOMPARE(s.importer.status(), status);
    }

    // As a re-import, an empty read is far likelier a fault than a plan with nothing in it.
    void anEmptyReadIsNotCompared()
    {
        Imported s;
        QVERIFY(importSample(s));
        s.server.clear(kItems);
        s.server.onBody(kItems, R"({"data": [], "included": [], "links": {}})");
        const auto answer = compare(s.importer, s.id);
        QVERIFY(answer);
        QVERIFY(!answer->ok());
        QCOMPARE(answer->error.message,
                 QStringLiteral("Planning Center sent no items for this plan that could be read, so nothing was changed."));
    }

    void aServiceNotImportedIsNotCompared()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.createService("Local only"));
        const int requests = s.server.requests;
        const auto answer = compare(s.importer, services.openId());
        QVERIFY(answer);
        QVERIFY(!answer->ok());
        QCOMPARE(answer->error.message, QStringLiteral("This service wasn't imported from Planning Center."));
        QCOMPARE(s.server.requests, requests);
    }

    // PlanComparison: the open service's comparison, as the pre-service check shows it.
    void runComparesTheOpenImportedService()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        QCOMPARE(comparison.comparison().state, Compared::NotYet);   // it reads Planning Center only when the check runs

        changeThePlan(s.server);
        QSignalSpy changed(&comparison, &PlanComparison::changed);
        comparison.run();
        QCOMPARE(comparison.comparison().state, Compared::Comparing);
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, 5000);
        QCOMPARE(kinds(comparison.comparison().changes), (QStringList{"changed:title", "removed"}));
        QCOMPARE(changed.size(), 2);
    }

    void aFailedComparisonSaysWhy()
    {
        Imported s;
        QVERIFY(importSample(s));
        s.importer.setClient(std::make_unique<PcoClient>(&m_network, s.server.url(), [] { return nullptr; }));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        comparison.run();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Failed, 5000);
        QCOMPARE(comparison.comparison().why, QStringLiteral("Not signed in to Planning Center."));
    }

    void runSkipsAServiceNotImported()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.createService("Local only"));
        PlanComparison comparison(&services, &s.importer);
        const int requests = s.server.requests;
        comparison.run();
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
        QCOMPARE(s.server.requests, requests);
    }

    // The answer for a service that's no longer open isn't shown for the one that is.
    void openingAnotherServiceDropsTheAnswer()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        s.server.clear(kItems);
        s.server.onHeld(kItems, "items_page1.json");
        s.server.on(kItems, {"items_page2.json"});
        const int requests = s.server.requests;
        comparison.run();
        QVERIFY(QTest::qWaitFor([&] { return s.server.requests >= requests + 2; }, 5000));   // the plan, then its items

        QVERIFY(services.createService("Local only"));
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
        QVERIFY(services.openService(s.id));
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
        s.server.release();
        QTRY_VERIFY(s.server.requests >= requests + 3);   // page 1 answered, so page 2 was asked for
        QTest::qWait(200);   // for page 2's answer, which is dropped
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
    }

    // Only what Planning Center changed counts: not a library song the update would link, nor a
    // record that can't be read, which is unreadable on every read.
    void onlyPlanningCentersChangesCount()
    {
        Imported s;
        QVERIFY(importSample(s));
        QVERIFY(s.songs.createFromPaste("Example Song One", "[Verse 1]\nSynthetic words"));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        comparison.setFreshMs(0);
        const auto line = [&] {
            PlanCheck plan = services.serviceCheck()->plan;
            plan.comparison = comparison.comparison();
            return planCheck(plan).text;
        };

        serveThePlanAgain(s.server);
        comparison.run();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, 5000);
        QCOMPARE(line(), QStringLiteral("Unchanged in Planning Center since import."));

        // The songs' records don't come with the items.
        QFile f(QStringLiteral(FIXTURES_DIR "/pco/items_page1.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QJsonObject page = QJsonDocument::fromJson(f.readAll()).object();
        page["included"] = QJsonArray{};
        s.server.clear(kItems);
        s.server.onBody(kItems, QJsonDocument(page).toJson());
        s.server.on(kItems, {"items_page2.json"});
        comparison.run();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, 5000);
        QCOMPARE(line(), QStringLiteral("Unchanged in Planning Center since import. Part of the plan couldn't be "
                                        "read, so it wasn't all compared."));
    }

    // Each comparison reads the whole plan against the operator's rate limit: Check Again doesn't
    // start another while one is running, nor just after one answered.
    void checkAgainDoesntReadThePlanTwice()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        s.server.clear(kItems);
        s.server.onHeld(kItems, "items_page1.json");
        s.server.on(kItems, {"items_page2.json"});
        const int requests = s.server.requests;
        comparison.run();
        QVERIFY(QTest::qWaitFor([&] { return s.server.requests >= requests + 2; }, 5000));
        comparison.run();
        s.server.release();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, 5000);
        QCOMPARE(s.server.requests, requests + 3);   // the plan and its two pages, once

        serveThePlanAgain(s.server);
        QSignalSpy changed(&comparison, &PlanComparison::changed);
        comparison.run();
        QCOMPARE(changed.size(), 0);
        QCOMPARE(s.server.requests, requests + 3);

        comparison.setFreshMs(0);   // the answer is old now
        comparison.run();
        QCOMPARE(comparison.comparison().state, Compared::Comparing);
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, 5000);
        QCOMPARE(s.server.requests, requests + 6);
    }

    // Once the update is applied, the line says how the service stands now.
    void applyingTheUpdateComparesAgain()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        connect(&s.importer, &PlanImporter::reimported, &services, &ServiceList::serviceReimported);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        changeThePlan(s.server);
        comparison.run();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, 5000);
        QCOMPARE(comparison.comparison().changes.size(), 2);

        changeThePlan(s.server);
        s.importer.reimport(s.id);
        QVERIFY(idle(s.importer));
        changeThePlan(s.server);
        QList<Compared> states;
        connect(&comparison, &PlanComparison::changed, this, [&] { states << comparison.comparison().state; });
        QVERIFY(s.importer.applyReimport());
        QTRY_COMPARE_WITH_TIMEOUT(states, (QList<Compared>{Compared::Comparing, Compared::Done}), 5000);
        QCOMPARE(comparison.comparison().changes, QList<ReimportChange>());
    }
};

QTEST_MAIN(PlanComparisonTest)
#include "tst_plancomparison.moc"
