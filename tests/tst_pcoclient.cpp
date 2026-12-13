#include "pco/pcoclient.h"

#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QtTest>

#include <algorithm>
#include <vector>

using namespace visualis;

namespace {

struct Reply
{
    int status = 200;
    QByteArray body;
    QList<QPair<QByteArray, QByteArray>> headers;
    bool hang = false;   // accept the request and never answer
    bool cutOff = false; // promise more body than is sent, then close
    bool held = false;   // answer only when the test calls release()
};

// A stand-in for Planning Center on localhost. Answers each path (query ignored) from a
// queue of replies, the last one repeating; 404 for anything else. Records what it was sent.
class FakePlanningCenter : public QObject
{
public:
    struct Request
    {
        QByteArray target;   // path and query
        QByteArray authorization;
        qint64 atMs = 0;
    };
    QList<Request> requests;

    FakePlanningCenter()
    {
        m_clock.start();
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection())
                connect(s, &QTcpSocket::readyRead, s, [this, s] { onRead(s); });
        });
    }

    QUrl url() const { return QUrl(base()); }
    QString base() const { return QStringLiteral("http://127.0.0.1:%1/services/v2/").arg(m_server.serverPort()); }

    void on(const QByteArray &path, QList<Reply> replies) { m_routes[path] = std::move(replies); }
    // Sends the held replies to the requests that have come in.
    void release()
    {
        for (const auto &send : std::exchange(m_held, {}))
            send();
    }
    void onFixture(const QByteArray &path, const QString &fixtureName, QList<QPair<QByteArray, QByteArray>> headers = {})
    {
        on(path, {{200, fixture(fixtureName), std::move(headers)}});
    }
    QByteArray fixture(const QString &name) const
    {
        QFile f(QStringLiteral(FIXTURES_DIR "/pco/") + name);
        if (!f.open(QIODevice::ReadOnly))
            qFatal("missing fixture %s", qPrintable(name));
        return f.readAll().replace("{{BASE}}", base().toUtf8());
    }

private:
    void onRead(QTcpSocket *s)
    {
        QByteArray buffer = s->property("buffer").toByteArray() + s->readAll();
        const qsizetype end = buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            s->setProperty("buffer", buffer);
            return;
        }
        s->setProperty("buffer", buffer.mid(end + 4));
        const QList<QByteArray> lines = buffer.left(end).split('\n');
        Request req;
        req.target = lines.value(0).split(' ').value(1);
        req.atMs = m_clock.elapsed();
        for (const QByteArray &line : lines) {
            if (line.toLower().startsWith("authorization:"))
                req.authorization = line.mid(line.indexOf(':') + 1).trimmed();
        }
        requests << req;

        const QByteArray path = req.target.left(req.target.indexOf('?') < 0 ? req.target.size() : req.target.indexOf('?'));
        Reply reply{404, R"({"errors":[{"status":"404"}]})", {}, false};
        if (auto it = m_routes.find(path); it != m_routes.end() && !it->isEmpty())
            reply = it->size() > 1 ? it->takeFirst() : it->first();
        if (reply.hang)
            return;
        QByteArray head = "HTTP/1.1 " + QByteArray::number(reply.status) + " X\r\nContent-Type: application/json\r\n";
        for (const auto &[k, v] : reply.headers)
            head += k + ": " + v + "\r\n";
        const qsizetype length = reply.body.size() + (reply.cutOff ? 1000 : 0);
        head += "Content-Length: " + QByteArray::number(length) + "\r\nConnection: close\r\n\r\n";
        const QByteArray response = head + reply.body;
        const auto send = [s = QPointer<QTcpSocket>(s), response] {
            if (!s)
                return;
            s->write(response);
            s->disconnectFromHost();
        };
        if (reply.held)
            m_held << send;
        else
            QTimer::singleShot(0, s, send);
    }

    QTcpServer m_server;
    QHash<QByteArray, QList<Reply>> m_routes;
    QList<std::function<void()>> m_held;
    QElapsedTimer m_clock;
};

class FixedToken : public PcoAuthorizer
{
public:
    QByteArray authorization() const override { return "Basic dGVzdDp0ZXN0"; }
};

constexpr char kItems[] = "/services/v2/service_types/1001/plans/5001/items";

// #486: the test steps the clock that times the rate-limit waits, so the waits don't depend
// on how fast a loaded machine runs timers. A wait that is already due runs through the
// event loop, as a 0 ms timer would.
class SteppedClock : public PcoClient::Clock
{
public:
    qint64 nowMs() const override { return m_now; }
    void after(qint64 ms, QObject *context, std::function<void()> fire) override
    {
        if (ms <= 0)
            QTimer::singleShot(0, context, std::move(fire));
        else
            m_pending.push_back({m_now + ms, context, std::move(fire)});
    }
    // Moves the clock to `ms` and runs each wait that falls due, soonest first. This includes
    // waits that the fired waits arm along the way.
    void advanceTo(qint64 ms)
    {
        Q_ASSERT(ms >= m_now);
        for (auto due = soonest(); due != m_pending.end() && due->at <= ms; due = soonest()) {
            const Wait wait = std::move(*due);
            m_pending.erase(due);
            m_now = wait.at;
            if (wait.context)
                wait.fire();
        }
        m_now = ms;
    }
    // Returns the time the soonest wait falls due, or -1 when no wait is armed.
    qint64 nextDueMs() const
    {
        const auto due = soonest();
        return due == m_pending.end() ? -1 : due->at;
    }

private:
    struct Wait
    {
        qint64 at;
        QPointer<QObject> context;
        std::function<void()> fire;
    };
    std::vector<Wait>::iterator soonest() { return std::ranges::min_element(m_pending, {}, &Wait::at); }
    std::vector<Wait>::const_iterator soonest() const { return std::ranges::min_element(m_pending, {}, &Wait::at); }

    std::vector<Wait> m_pending;
    qint64 m_now = 0;
};

// Waits for a callback's result without blocking the event loop (the client never does).
template <typename T>
struct Waiter
{
    std::optional<PcoResult<T>> result;
    PcoClient::Done<T> done()
    {
        return [this](PcoResult<T> r) { result = std::move(r); };
    }
    bool wait(int ms = 5000)
    {
        return QTest::qWaitFor([this] { return result.has_value(); }, ms);
    }
};

} // namespace

// #53: the client against a fake Planning Center: paging, rate limits, and every failure.
class PcoClientTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<PcoClient> client(const FakePlanningCenter &server)
    {
        return std::make_unique<PcoClient>(&m_network, server.url(), [] { return std::make_unique<FixedToken>(); });
    }

    // #486: puts the client's rate-limit waits on a clock the test steps.
    static SteppedClock *useSteppedClock(PcoClient &pco)
    {
        auto clock = std::make_unique<SteppedClock>();
        SteppedClock *stepped = clock.get();
        pco.setClock(std::move(clock));
        return stepped;
    }

private slots:
    void readsServiceTypesWithTheToken()
    {
        FakePlanningCenter server;
        server.onFixture("/services/v2/service_types", "service_types.json");
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(!w.result);   // asynchronous: nothing has happened yet
        QVERIFY(w.wait());
        QVERIFY(w.result->ok());
        QCOMPARE(w.result->value.size(), 2);
        QCOMPARE(w.result->value[0].name, QStringLiteral("Sunday Morning"));
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests[0].authorization, QByteArray("Basic dGVzdDp0ZXN0"));
        QVERIFY(server.requests[0].target.contains("per_page=100"));
    }

    void readsFuturePlansSoonestFirst()
    {
        FakePlanningCenter server;
        server.onFixture("/services/v2/service_types/1001/plans", "plans.json");
        auto pco = client(server);
        Waiter<QList<PcoPlan>> w;
        pco->futurePlans("1001", w.done());
        QVERIFY(w.wait());
        QVERIFY(w.result->ok());
        QCOMPARE(w.result->value.size(), 2);
        QCOMPARE(w.result->value[0].serviceTypeId, QStringLiteral("1001"));
        const QByteArray target = server.requests[0].target;
        QVERIFY2(target.contains("filter=future") && target.contains("order=sort_date"), target.constData());
    }

    void readsOnePlanWithItsLink()
    {
        FakePlanningCenter server;
        server.onFixture("/services/v2/service_types/1001/plans/5001", "plan.json");
        auto pco = client(server);
        Waiter<PcoPlan> w;
        pco->plan("1001", "5001", w.done());
        QVERIFY(w.wait());
        QVERIFY(w.result->ok());
        QCOMPARE(w.result->value.planningCenterUrl, QUrl("https://services.planningcenteronline.com/plans/5001"));
    }

    void followsPagesForPlanItems()
    {
        FakePlanningCenter server;
        server.on(kItems, {{200, server.fixture("items_page1.json"), {}}, {200, server.fixture("items_page2.json"), {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QVERIFY(w.result->ok());
        QCOMPARE(server.requests.size(), 2);
        QVERIFY(server.requests[0].target.contains("include=song%2Carrangement%2Ckey")
                || server.requests[0].target.contains("include=song,arrangement,key"));
        QVERIFY(server.requests[1].target.contains("offset=3"));
        const QList<PcoItem> &items = w.result->value.items;
        QCOMPARE(items.size(), 5);
        QCOMPARE(items[4].song->title, QStringLiteral("Example Song Two"));   // from page two's included
        QCOMPARE(items[2].song->ccliNumber, QStringLiteral("1234567"));
    }

    void waitsOutA429ThenSucceeds()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types",
                  {{429, R"({"errors":[{"status":"429"}]})", {{"Retry-After", "1"}}},
                   {200, server.fixture("service_types.json"), {}}});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait(10000));
        QVERIFY2(w.result->ok(), qPrintable(w.result->error.message));
        QCOMPARE(server.requests.size(), 2);
        QVERIFY(server.requests[1].atMs - server.requests[0].atMs >= 900);   // Retry-After was honored
    }

    void givesUpAfterRepeated429s()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types", {{429, "{}", {{"Retry-After", "0"}}}});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::RateLimited);
        QCOMPARE(server.requests.size(), PcoClient::kMaxRateLimitRetries + 1);
    }

    void doesntGuessA429WaitWithoutHeaders()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types", {{429, "{}", {}}});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::RateLimited);
        QCOMPARE(server.requests.size(), 1);
    }

    void doesntWaitLongerThanItAccepts()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types", {{429, "{}", {{"Retry-After", "3600"}}}});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::RateLimited);
        QCOMPARE(server.requests.size(), 1);
    }

    void pacesItselfWhenTheLimitIsUsedUp()
    {
        FakePlanningCenter server;
        const QList<QPair<QByteArray, QByteArray>> usedUp{{"X-PCO-API-Request-Rate-Count", "100"},
                                                          {"X-PCO-API-Request-Rate-Limit", "100"},
                                                          {"X-PCO-API-Request-Rate-Period", "1"}};
        server.on(kItems, {{200, server.fixture("items_page1.json"), usedUp},
                           {200, server.fixture("items_page2.json"), {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait(10000));
        QVERIFY(w.result->ok());
        QCOMPARE(server.requests.size(), 2);
        QVERIFY(server.requests[1].atMs - server.requests[0].atMs >= 900);
    }

    void httpFailures_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<int>("kind");
        QTest::newRow("401") << 401 << int(PcoError::Unauthorized);
        QTest::newRow("403") << 403 << int(PcoError::Forbidden);
        QTest::newRow("404") << 404 << int(PcoError::NotFound);
        QTest::newRow("500") << 500 << int(PcoError::Server);
        QTest::newRow("502") << 502 << int(PcoError::Server);
    }
    void httpFailures()
    {
        QFETCH(int, status);
        QFETCH(int, kind);
        FakePlanningCenter server;
        server.on(kItems, {{status, R"({"errors":[]})", {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(int(w.result->error.kind), kind);
        QCOMPARE(w.result->error.httpStatus, status);
        QVERIFY(!w.result->error.message.isEmpty());
        QVERIFY(w.result->value.items.isEmpty());
    }

    void aFailureOnALaterPageFailsTheWhole()
    {
        FakePlanningCenter server;
        server.on(kItems, {{200, server.fixture("items_page1.json"), {}}, {500, "oops", {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Server);
        QVERIFY(w.result->value.items.isEmpty());   // never half a plan
    }

    void malformedJson()
    {
        FakePlanningCenter server;
        server.on(kItems, {{200, "<html>maintenance</html>", {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Malformed);
    }

    void neverSendsTheTokenToAnotherHost()
    {
        FakePlanningCenter server;
        QByteArray page = server.fixture("items_page1.json");
        page.replace(server.base().toUtf8() + "service_types/1001/plans/5001/items?include",
                     "https://elsewhere.example/steal?include");
        server.on(kItems, {{200, page, {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Malformed);
        QCOMPARE(server.requests.size(), 1);
    }

    void stopsANextLinkThatLoops()
    {
        FakePlanningCenter server;
        QByteArray page = server.fixture("items_page1.json");
        page.replace("offset=3&per_page=3", "per_page=3");   // next == self
        server.on(kItems, {{200, page, {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Malformed);
    }

    void offline()
    {
        auto pco = std::make_unique<PcoClient>(&m_network, QUrl("http://127.0.0.1:1/services/v2/"),
                                               [] { return std::make_unique<FixedToken>(); });
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait(20000));
        QCOMPARE(w.result->error.kind, PcoError::Offline);
        QVERIFY(w.result->error.message.contains("internet"));
    }

    void aServerThatNeverAnswersTimesOut()
    {
        FakePlanningCenter server;
        Reply hang;
        hang.hang = true;
        server.on("/services/v2/service_types", {hang});
        auto pco = client(server);
        pco->setTransferTimeoutMs(300);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Offline);
    }

    void signedOutSendsNothing()
    {
        FakePlanningCenter server;
        PcoClient pco(&m_network, server.url(), [] { return std::unique_ptr<PcoAuthorizer>(); });
        Waiter<QList<PcoServiceType>> w;
        pco.serviceTypes(w.done());
        QVERIFY(!w.result);
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::NotSignedIn);
        QCOMPARE(server.requests.size(), 0);
    }

    void noCallbackAfterTheClientIsGone()
    {
        FakePlanningCenter server;
        Reply hang;
        hang.hang = true;
        server.on("/services/v2/service_types", {hang});
        bool called = false;
        {
            auto pco = client(server);
            pco->serviceTypes([&called](auto) { called = true; });
            QTRY_COMPARE(server.requests.size(), 1);
        }
        QTest::qWait(200);
        QVERIFY(!called);
    }

    void aConnectionThatDropsMidBodyIsNotASuccess()
    {
        FakePlanningCenter server;
        Reply cut{200, server.fixture("service_types.json"), {}};
        cut.cutOff = true;
        server.on("/services/v2/service_types", {cut});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> w;
        pco->serviceTypes(w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Offline);
        QVERIFY(w.result->error.message.contains("dropped"));
        QVERIFY(w.result->value.isEmpty());
    }

    void stopsNextLinksThatLoopBack()
    {
        // Page 1 → B → C → B again. B and C are reached by next links, so their exact
        // addresses are known here.
        FakePlanningCenter server;
        const QByteArray items = server.base().toUtf8() + "service_types/1001/plans/5001/items?";
        const QByteArray b = items + "include=song,arrangement,key&offset=3&per_page=3";   // page 1's next
        const QByteArray c = items + "include=song,arrangement,key&offset=6&per_page=3";
        const auto pageWithNext = [](const QByteArray &next) {
            return QByteArray("{\"data\": [], \"links\": {\"next\": \"") + next + "\"}}";
        };
        server.on(kItems, {{200, server.fixture("items_page1.json"), {}},
                           {200, pageWithNext(c), {}},
                           {200, pageWithNext(b), {}},
                           {200, server.fixture("items_page2.json"), {}}});
        auto pco = client(server);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::Malformed);
        QCOMPARE(server.requests.size(), 3);
    }

    // #79: a used-up quota with a long period keeps its real deadline; requests that would
    // wait past the cap fail at once as busy instead of going out inside the cooldown.
    void aCooldownPastTheCapFailsAsBusyWithoutSending()
    {
        FakePlanningCenter server;
        const QList<QPair<QByteArray, QByteArray>> usedUp{{"X-PCO-API-Request-Rate-Count", "100"},
                                                          {"X-PCO-API-Request-Rate-Limit", "100"},
                                                          {"X-PCO-API-Request-Rate-Period", "3600"}};
        server.on(kItems, {{200, server.fixture("items_page1.json"), usedUp},
                           {200, server.fixture("items_page2.json"), {}}});
        server.onFixture("/services/v2/service_types", "service_types.json");
        auto pco = client(server);
        // The clock never moves, so a read that waited for the cooldown would never finish.
        useSteppedClock(*pco);
        Waiter<PcoPlanItems> w;
        pco->planItems("1001", "5001", w.done());
        QVERIFY(w.wait());
        QCOMPARE(w.result->error.kind, PcoError::RateLimited);
        QVERIFY(w.result->error.message.contains("busy"));
        QCOMPARE(server.requests.size(), 1);   // page two was never sent

        // Still inside the cooldown: the next read fails too, at once.
        Waiter<QList<PcoServiceType>> next;
        pco->serviceTypes(next.done());
        QVERIFY(!next.result);   // still asynchronous
        QVERIFY(next.wait());
        QCOMPARE(next.result->error.kind, PcoError::RateLimited);
        QCOMPARE(server.requests.size(), 1);
    }

    // #79: a request already waiting honours a deadline that a later response pushed back.
    // #486: uses a stepped clock, so a loaded machine can't delay the retry past the time the
    // test waits.
    void aWaitingRequestHonoursALaterDeadline()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types",
                  {{429, "{}", {{"Retry-After", "1"}}}, {200, server.fixture("service_types.json"), {}}});
        // Read A gets a 429 that asks for 1 s, so its retry is armed for 1 s. Read B is sent at
        // the same time but answered only after A starts waiting. That answer uses up the
        // quota for 2 s.
        Reply usedUp{200, server.fixture("plans.json"),
                     {{"X-PCO-API-Request-Rate-Count", "100"}, {"X-PCO-API-Request-Rate-Limit", "100"},
                      {"X-PCO-API-Request-Rate-Period", "2"}}};
        usedUp.held = true;
        server.on("/services/v2/service_types/1001/plans", {usedUp});
        auto pco = client(server);
        SteppedClock *clock = useSteppedClock(*pco);
        Waiter<QList<PcoServiceType>> a;
        Waiter<QList<PcoPlan>> b;
        pco->serviceTypes(a.done());
        pco->futurePlans("1001", b.done());
        QTRY_COMPARE(server.requests.size(), 2);
        QTRY_COMPARE(clock->nextDueMs(), 1000);   // A's retry
        server.release();
        QVERIFY(b.wait());
        QCOMPARE(pco->requestCount(), 2);

        clock->advanceTo(1000);   // when A's retry was armed for
        QCOMPARE(pco->requestCount(), 2);
        clock->advanceTo(1999);
        QCOMPARE(pco->requestCount(), 2);
        clock->advanceTo(2000);   // B's deadline
        QCOMPARE(pco->requestCount(), 3);
        QVERIFY(a.wait());
        QVERIFY2(a.result->ok(), qPrintable(a.result->error.message));
        QCOMPARE(server.requests.size(), 3);
    }

    void aLaterDeadlinePastTheCapFailsTheWaitingRequest()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types",
                  {{429, "{}", {{"Retry-After", "1"}}}, {200, server.fixture("service_types.json"), {}}});
        Reply usedUp{200, server.fixture("plans.json"),
                     {{"X-PCO-API-Request-Rate-Count", "100"}, {"X-PCO-API-Request-Rate-Limit", "100"},
                      {"X-PCO-API-Request-Rate-Period", "20"}}};
        usedUp.held = true;   // answered once A's 1 s retry is armed
        server.on("/services/v2/service_types/1001/plans", {usedUp});
        auto pco = client(server);
        SteppedClock *clock = useSteppedClock(*pco);
        pco->setMaxWaitMs(5000);
        Waiter<QList<PcoServiceType>> a;
        Waiter<QList<PcoPlan>> b;
        pco->serviceTypes(a.done());
        pco->futurePlans("1001", b.done());
        QTRY_COMPARE(server.requests.size(), 2);
        QTRY_COMPARE(clock->nextDueMs(), 1000);   // A's retry
        server.release();
        QVERIFY(b.wait());
        QVERIFY(!a.result);

        // By 1 s, A's wait has grown to 20 s, past the 5 s cap, so A has failed as busy.
        clock->advanceTo(1000);
        QVERIFY(a.wait());
        QCOMPARE(a.result->error.kind, PcoError::RateLimited);
        QCOMPARE(server.requests.size(), 2);   // the retry never went out
    }

    void anUnreadableRetryAfterGivesUpWithoutBlockingLaterReads()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types",
                  {{429, "{}", {{"Retry-After", "soon"}, {"X-PCO-API-Request-Rate-Period", "1"}}},
                   {200, server.fixture("service_types.json"), {}}});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> first;
        pco->serviceTypes(first.done());
        QVERIFY(first.wait());
        QCOMPARE(first.result->error.kind, PcoError::RateLimited);
        QCOMPARE(server.requests.size(), 1);   // not retried after the short period
        Waiter<QList<PcoServiceType>> second;
        pco->serviceTypes(second.done());
        QVERIFY(second.wait());
        QVERIFY(second.result->ok());
    }

    // #79: records left out reach the caller with the result.
    void skippedRecordsComeWithTheResult()
    {
        FakePlanningCenter server;
        server.on("/services/v2/service_types",
                  {{200, R"({"data":[{"type":"ServiceType","id":"1","attributes":{"name":"Sunday"}},
                                     {"type":"ServiceType","id":"2"}, null]})", {}}});
        server.on("/services/v2/service_types/1/plans",
                  {{200, R"({"data":[{"type":"Plan","id":"5","attributes":{"sort_date":null}}]})", {}}});
        server.on("/services/v2/service_types/1/plans/5/items",
                  {{200, R"({"data":[{"type":"Item","id":"9","attributes":{"title":"Welcome"}}]})", {}}});
        auto pco = client(server);
        Waiter<QList<PcoServiceType>> types;
        pco->serviceTypes(types.done());
        QVERIFY(types.wait());
        QVERIFY(types.result->ok());
        QCOMPARE(types.result->value.size(), 1);
        QCOMPARE(types.result->skipped.size(), 2);

        Waiter<QList<PcoPlan>> plans;
        pco->futurePlans("1", plans.done());
        QVERIFY(plans.wait());
        QVERIFY(plans.result->value.isEmpty());
        QCOMPARE(plans.result->skipped, QStringList{"Plan 5: has no valid date"});

        Waiter<PcoPlanItems> items;
        pco->planItems("1", "5", items.done());
        QVERIFY(items.wait());
        QVERIFY(items.result->value.items.isEmpty());
        QCOMPARE(items.result->skipped.size(), 1);
        QCOMPARE(items.result->skipped, items.result->value.skipped);
    }

private:
    QNetworkAccessManager m_network;
};

QTEST_GUILESS_MAIN(PcoClientTest)
#include "tst_pcoclient.moc"
