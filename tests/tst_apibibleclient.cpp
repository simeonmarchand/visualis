#include "scripture/apibibleclient.h"

#include "fakeapibible.h"

#include <QNetworkAccessManager>
#include <QUrlQuery>
#include <QtTest>

#include <optional>

using namespace visualis;
using Kind = ApiBibleError::Kind;

namespace {

const QByteArray kKey = "synthetic-key-0123456789";
const QString kBible = QStringLiteral("0123456789abcdef-01");
constexpr char kJohn3[] = "/v1/bibles/0123456789abcdef-01/chapters/JHN.3";
constexpr char kJohn4[] = "/v1/bibles/0123456789abcdef-01/chapters/JHN.4";

template <typename T>
struct Answer {
    std::optional<T> value;
    ApiBibleError error;

    ApiBibleClient::Done<T> done()
    {
        return [this](const T &v, const ApiBibleError &e) {
            value = v;
            error = e;
        };
    }
    bool wait() { return QTest::qWaitFor([this] { return value.has_value(); }); }
};

QStringList s_log;
void keepLog(QtMsgType, const QMessageLogContext &, const QString &message) { s_log << message; }

} // namespace

// #208: the client against a fake API.Bible. The verses are made up.
class ApiBibleClientTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<ApiBibleClient> client(const FakeApiBible &server)
    {
        return std::make_unique<ApiBibleClient>(&m_network, server.url(), kKey);
    }

private slots:
    void listsTheEnglishBibles()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, R"({"data":[{"id":"a-01","abbreviation":"WEB","name":"World English Bible"}]})"});
        const auto api = client(server);
        Answer<ApiBibleList> list;
        api->bibles(list.done());
        QVERIFY(!list.value);   // it answers later
        QVERIFY(list.wait());
        QVERIFY2(!list.error, qPrintable(list.error.message));
        QCOMPARE(list.value->bibles, (QList<ApiBible>{{"a-01", "WEB", "World English Bible", {}}}));

        const QUrlQuery query(QString::fromLatin1(server.requests.first().query));
        QCOMPARE(query.queryItemValue("language"), "eng");
        QCOMPARE(query.queryItemValue("include-full-details"), "true");
    }

    void getsAChapterWithTheKeyInAHeaderOnly()
    {
        FakeApiBible server;
        server.on(kJohn3, {200, FakeApiBible::chapter("JHN", 3, {"One.", "Two."})});
        const auto api = client(server);
        Answer<ApiBibleChapter> chapter;
        api->chapter(kBible, "JHN", 3, chapter.done());
        QVERIFY(chapter.wait());
        QVERIFY2(!chapter.error, qPrintable(chapter.error.message));
        QCOMPARE(chapter.value->verses.size(), 2);
        QCOMPARE(chapter.value->verses[1].text, "Two.");

        QCOMPARE(server.requests.size(), 1);
        const FakeApiBible::Request sent = server.requests.first();
        QVERIFY(sent.head.toLower().contains("\r\napi-key: " + kKey));
        QVERIFY(!sent.head.left(sent.head.indexOf("\r\n")).contains(kKey));
        const QUrlQuery query(QString::fromLatin1(sent.query));
        QCOMPARE(query.queryItemValue("content-type"), "json");
        for (const char *left : {"include-notes", "include-titles", "include-chapter-numbers"})
            QCOMPARE(query.queryItemValue(left), "false");
        QCOMPARE(query.queryItemValue("include-verse-numbers"), "true");
    }

    void saysWhatWentWrong_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<bool>("cutOff");
        QTest::addColumn<int>("forTheList");
        QTest::addColumn<int>("forAChapter");
        QTest::newRow("400") << 400 << QByteArray("{}") << false << int(Kind::Unusable) << int(Kind::Unusable);
        QTest::newRow("408") << 408 << QByteArray("{}") << false << int(Kind::Server) << int(Kind::Server);
        QTest::newRow("401") << 401 << QByteArray("{}") << false << int(Kind::BadKey) << int(Kind::BadKey);
        // On 2026-12-31, API.Bible answered a list request that had a made-up key with 403.
        QTest::newRow("403") << 403 << QByteArray("{}") << false << int(Kind::BadKey) << int(Kind::NotAllowed);
        QTest::newRow("403, used up") << 403 << QByteArray(R"({"message":"Monthly Quota exceeded"})") << false
                                      << int(Kind::Busy) << int(Kind::Busy);
        QTest::newRow("404") << 404 << QByteArray("{}") << false << int(Kind::NotFound) << int(Kind::NotFound);
        QTest::newRow("429") << 429 << QByteArray("{}") << false << int(Kind::Busy) << int(Kind::Busy);
        QTest::newRow("500") << 500 << QByteArray("{}") << false << int(Kind::Server) << int(Kind::Server);
        QTest::newRow("not JSON") << 200 << QByteArray("<html>") << false << int(Kind::Unusable) << int(Kind::Unusable);
        QTest::newRow("cut off") << 200 << QByteArray("{") << true << int(Kind::Offline) << int(Kind::Offline);
    }
    void saysWhatWentWrong()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(bool, cutOff);
        QFETCH(int, forTheList);
        QFETCH(int, forAChapter);
        FakeApiBible server;
        server.on("/v1/bibles", {status, body, {}, false, cutOff});
        server.on(kJohn3, {status, body, {}, false, cutOff});
        const auto api = client(server);
        Answer<ApiBibleList> list;
        Answer<ApiBibleChapter> chapter;
        api->bibles(list.done());
        api->chapter(kBible, "JHN", 3, chapter.done());
        QVERIFY(list.wait());
        QVERIFY(chapter.wait());
        QCOMPARE(int(list.error.kind), forTheList);
        QCOMPARE(int(chapter.error.kind), forAChapter);
        QCOMPARE(chapter.error.httpStatus, status);
        QVERIFY(list.value->bibles.isEmpty());
        QVERIFY(chapter.value->verses.isEmpty());
        for (const QString &message : {list.error.message, chapter.error.message}) {
            QVERIFY(!message.isEmpty());
            QVERIFY2(!message.contains(kKey) && !message.contains("://") && !message.contains("127.0.0.1"),
                     qPrintable(message));
        }
    }

    void saysWhenItCantReachTheServer()
    {
        QUrl nobody;
        {
            FakeApiBible gone;
            nobody = gone.url();
        }
        ApiBibleClient api(&m_network, nobody, kKey);
        Answer<ApiBibleList> list;
        api.bibles(list.done());
        QVERIFY(list.wait());
        QCOMPARE(list.error.kind, Kind::Offline);
    }

    void stopsWaitingForAnAnswerThatNeverComes()
    {
        FakeApiBible server;
        server.on(kJohn3, {200, {}, {}, true});
        const auto api = client(server);
        api->setTransferTimeoutMs(50);
        Answer<ApiBibleChapter> chapter;
        api->chapter(kBible, "JHN", 3, chapter.done());
        QVERIFY(chapter.wait());
        QCOMPARE(chapter.error.kind, Kind::Offline);
    }

    void endsQuietlyWhenDestroyed()
    {
        FakeApiBible server;
        server.on(kJohn3, {200, FakeApiBible::chapter("JHN", 3, {"One."}), {}, true});
        auto api = client(server);
        int answers = 0;
        const auto count = [&answers](const ApiBibleChapter &, const ApiBibleError &) { ++answers; };
        api->chapter(kBible, "JHN", 3, count);
        QTRY_COMPARE(server.requests.size(), 1);
        api.reset();
        server.release();
        QTest::qWait(50);
        QCOMPARE(answers, 0);
    }

    void canBeDestroyedByItsOwnAnswer()
    {
        FakeApiBible server;
        server.on(kJohn3, {401, "{}"});
        auto api = client(server);
        bool answered = false;
        api->chapter(kBible, "JHN", 3, [&](const ApiBibleChapter &, const ApiBibleError &) {
            api.reset();   // as a bad key does
            answered = true;
        });
        QTRY_VERIFY(answered);
        QTest::qWait(50);
    }

    // A redirect could send the key to another server.
    void doesntFollowARedirect()
    {
        FakeApiBible elsewhere;
        FakeApiBible server;
        server.on(kJohn3, {302, {}, elsewhere.url().toEncoded() + "/stolen"});
        const auto api = client(server);
        Answer<ApiBibleChapter> chapter;
        api->chapter(kBible, "JHN", 3, chapter.done());
        QVERIFY(chapter.wait());
        QCOMPARE(chapter.error.kind, Kind::Unusable);
        QVERIFY(elsewhere.requests.isEmpty());
    }

    void logsNeitherTheKeyNorTheText()
    {
        FakeApiBible server;
        server.on(kJohn3, {200, FakeApiBible::chapter("JHN", 3, {"Secret words."})});
        server.on(kJohn4, {500, "Secret words."});
        const auto api = client(server);
        s_log.clear();
        const auto before = qInstallMessageHandler(keepLog);
        Answer<ApiBibleChapter> good, bad;
        api->chapter(kBible, "JHN", 3, good.done());
        api->chapter(kBible, "JHN", 4, bad.done());
        const bool answered = bad.wait();
        qInstallMessageHandler(before);
        QVERIFY(answered);
        const QString log = s_log.join('\n');
        QVERIFY2(log.contains("500"), qPrintable(log));   // it does log the failure
        QVERIFY(!log.contains(kKey));
        QVERIFY(!log.contains("Secret"));
    }

    // Nobody has seen a real answer, so the log has to say what to change, and not once for every chapter.
    void describesAFewAnswersPerBible()
    {
        FakeApiBible server;
        const QString bible = "describe-01";
        const auto path = [&bible](int c) { return QStringLiteral("/v1/bibles/%1/chapters/JHN.%2").arg(bible).arg(c).toLatin1(); };
        server.on(path(1), {200, FakeApiBible::chapter("JHN", 1, {"Secret words."})});
        for (int c = 2; c <= 8; ++c)
            server.on(path(c), {200, QStringLiteral(R"({"data":{"id":"JHN.%1","content":"Secret words."}})").arg(c).toLatin1()});
        const auto api = client(server);
        s_log.clear();
        const auto before = qInstallMessageHandler(keepLog);
        bool answered = true;
        for (int c = 1; c <= 8; ++c) {
            Answer<ApiBibleChapter> answer;
            api->chapter(bible, "JHN", c, answer.done());
            answered = answer.wait() && answered;
        }
        qInstallMessageHandler(before);
        QVERIFY(answered);
        const QStringList described = s_log.filter("data: ");
        QCOMPARE(described.size(), 4);   // the first good one, and three bad ones
        QVERIFY2(described[1].contains("content is a string of 13 characters"), qPrintable(described[1]));
        QVERIFY(s_log.size() <= 5);
        QVERIFY(!s_log.join('\n').contains("Secret"));
    }

private:
    QNetworkAccessManager m_network;
};

QTEST_GUILESS_MAIN(ApiBibleClientTest)
#include "tst_apibibleclient.moc"
