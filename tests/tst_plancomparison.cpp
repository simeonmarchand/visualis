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

// Tests #546, where the pre-service check compares the open service with its Planning Center plan.
// The tests use a fake Planning Center and a real library. The read runs in the background and
// never offers or saves the re-import.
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

    // Serves the plan as imported for one more read. Each read empties the fake server's queue of
    // item pages.
    static void serveThePlanAgain(FakePlanningCenter &server)
    {
        server.clear(kItems);
        server.on(kItems, {"items_page1.json", "items_page2.json"});
    }

    // The planner's changes during the week: Worship retitled and Song Two (9005) removed.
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
        (void)QTest::qWaitFor([&] { return answer.has_value(); }, kLoadedWaitMs);   // the caller checks the answer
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
        // The comparison runs in the background, so the import's busy state and status stay with
        // the operator's imports.
        QCOMPARE(busy.size(), 0);
        QCOMPARE(s.importer.status(), status);
    }

    // The comparison returns the diff that Update from Planning Center would show, and doesn't offer
    // or save it.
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

    // A re-import treats an empty read as an error, because a failed read is far more likely than a
    // plan with no items.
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
                 QStringLiteral("Planning Center sent no items for this plan that could be read."));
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

    // Tests PlanComparison, which holds the open service's comparison as the pre-service check shows it.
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
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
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
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Failed, kLoadedWaitMs);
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

    // The check doesn't show a closed service's answer for the service that's open now.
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
        QVERIFY(QTest::qWaitFor([&] { return s.server.requests >= requests + 2; }, kLoadedWaitMs));   // the plan, then its items

        QVERIFY(services.createService("Local only"));
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
        QVERIFY(services.openService(s.id));
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
        s.server.release();
        QTRY_VERIFY_WITH_TIMEOUT(s.server.requests >= requests + 3, kLoadedWaitMs);   // page 1 answered, so page 2 was asked for
        QTest::qWait(200);   // for page 2's answer, which is dropped
        QCOMPARE(comparison.comparison().state, Compared::NotYet);
    }

    // Only changes made in Planning Center count. A library song that the update would link doesn't
    // count, and neither does a record that can't be read, since it fails on every read.
    void onlyPlanningCentersChangesCount()
    {
        Imported s;
        QVERIFY(importSample(s));
        QVERIFY(s.songs.createFromPaste("Example Song One", "[Verse 1]\nSynthetic words"));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        const auto line = [&] {
            PlanCheck plan = services.serviceCheck()->plan;
            plan.comparison = comparison.comparison();
            const QString text = planCheck(plan).text;
            const QString at = QStringLiteral(" Compared at %1.")
                                   .arg(QLocale().toString(plan.comparison.comparedAt.toLocalTime().time(),
                                                           QLocale::ShortFormat));
            return text.endsWith(at) ? text.chopped(at.size()) : text;
        };

        // The update would link the library's song, but the merge has nothing from Planning Center.
        serveThePlanAgain(s.server);
        const auto answer = compare(s.importer, s.id);
        QVERIFY(answer && answer->ok());
        QVERIFY(std::any_of(answer->value.changes.cbegin(), answer->value.changes.cend(),
                            [](const ReimportChange &c) { return c.kind == ReimportChange::Kind::Linked; }));
        QCOMPARE(answer->value.merge.changes, QList<ReimportChange>());

        serveThePlanAgain(s.server);
        comparison.run();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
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
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
        QCOMPARE(line(), QStringLiteral("Unchanged in Planning Center since import. Part of the plan couldn't be "
                                        "read, so it wasn't all compared."));
    }

    // Check Again reads the plan again, so a fix just made in Planning Center shows, but never
    // while a read is running: each read counts against the operator's rate limit.
    void checkAgainReadsThePlanAgain()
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
        QVERIFY(QTest::qWaitFor([&] { return s.server.requests >= requests + 2; }, kLoadedWaitMs));
        comparison.run();
        s.server.release();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
        QCOMPARE(s.server.requests, requests + 3);   // the plan and its two pages, once

        changeThePlan(s.server);   // the planner's fix
        comparison.run();
        QCOMPARE(comparison.comparison().state, Compared::Comparing);
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
        QCOMPARE(comparison.comparison().changes.size(), 2);
    }

    // Opening the check again reuses an answer that's still fresh, unless the service changed.
    void openingTheCheckReusesAFreshAnswer()
    {
        Imported s;
        QVERIFY(importSample(s));
        ServiceList services(&s.songs, nullptr);
        QVERIFY(services.openService(s.id));
        PlanComparison comparison(&services, &s.importer);
        serveThePlanAgain(s.server);
        comparison.runUnlessFresh();
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
        const int requests = s.server.requests;

        QSignalSpy changed(&comparison, &PlanComparison::changed);
        comparison.runUnlessFresh();
        QCOMPARE(changed.size(), 0);
        QCOMPARE(s.server.requests, requests);

        QVERIFY(services.renameService(s.id, "Sunday, renamed"));   // the same service, changed
        serveThePlanAgain(s.server);
        comparison.runUnlessFresh();
        QCOMPARE(comparison.comparison().state, Compared::Comparing);
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);

        comparison.setFreshMs(0);   // and an answer goes stale on its own
        serveThePlanAgain(s.server);
        comparison.runUnlessFresh();
        QCOMPARE(comparison.comparison().state, Compared::Comparing);
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
    }

    // After the operator applies the update, the line shows the comparison for the updated service.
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
        QTRY_COMPARE_WITH_TIMEOUT(comparison.comparison().state, Compared::Done, kLoadedWaitMs);
        QCOMPARE(comparison.comparison().changes.size(), 2);

        changeThePlan(s.server);
        s.importer.reimport(s.id);
        QVERIFY(idle(s.importer));
        changeThePlan(s.server);
        QList<Compared> states;
        connect(&comparison, &PlanComparison::changed, this, [&] { states << comparison.comparison().state; });
        QVERIFY(s.importer.applyReimport());
        QTRY_COMPARE_WITH_TIMEOUT(states, (QList<Compared>{Compared::Comparing, Compared::Done}), kLoadedWaitMs);
        QCOMPARE(comparison.comparison().changes, QList<ReimportChange>());
    }
};

QTEST_MAIN(PlanComparisonTest)
#include "tst_plancomparison.moc"
