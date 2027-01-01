#include "fakeapibible.h"
#include "otherprogram.h"
#include "testbibles.h"

#include "library/libraryfiles.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "scripture/apibiblechoice.h"
#include "scripture/apibibles.h"
#include "scripture/biblelibrary.h"
#include "service/servicestore.h"

#include <QRegularExpression>
#include <QSettings>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>

using namespace visualis;

namespace {

const QString kBible = QStringLiteral("0123456789abcdef-01");

QByteArray path(const QString &chapter, const QString &bible = kBible)
{
    return QStringLiteral("/v1/bibles/%1/chapters/%2").arg(bible, chapter).toLatin1();
}

// This never reads a real Keychain.
class FakeKey : public CredentialStore
{
public:
    FakeKey() : CredentialStore(QStringLiteral("fake")) {}
    std::optional<QByteArray> loadSecret(QString *) const override
    {
        ++reads;
        return present ? std::optional<QByteArray>("synthetic-key") : std::nullopt;
    }
    std::atomic_bool present = true;
    mutable std::atomic_int reads = 0;
};

UsfxImport bundled()
{
    UsfxImport out;
    for (const QString &book : {"ACT", "JHN"})
        for (int c : {3, 4, 5})
            out.verses << UsfxVerse{book, c, 1, 1, true, QStringLiteral("Bundled %1 %2.").arg(book).arg(c), {}};
    return out;
}

} // namespace

// #208: when chapters are fetched, and what arrives. All the text is made up, and the server is on localhost.
class ApiBiblesTest : public QObject
{
    Q_OBJECT

    // An open library with the API.Bible translation NXT, and its objects connected as in the app.
    struct App {
        explicit App(const QString &folder, FakeApiBible &server, bool withTranslation = true)
            : bibles(&songs, folder + "-bibles.sqlite")
        {
            if (!songs.openLibrary(folder))
                qFatal("no library");
            if (withTranslation)
                addTranslation();
            services.followBibles(&bibles);
            api.setBaseUrl(server.url());
            api.setFirstWaitMs(40);
        }
        void addTranslation(const QString &abbrev = "NXT", const QString &bible = kBible)
        {
            BibleTranslation t{{}, abbrev, abbrev + " Test Bible", "api_bible", QStringLiteral(R"({"bibleId":"%1"})").arg(bible),
                               "api_terms", abbrev, "Copyright of " + abbrev, true};
            if (!TranslationStore(*songs.library()).save(t).ok)
                qFatal("not registered");
            bibles.registryChanged();
        }
        // Saves a service with a reading for each of `references`, in `translation`.
        QUuid addService(const QDate &date, const QStringList &references, const QString &translation = "NXT")
        {
            Service s;
            s.title = date.toString(Qt::ISODate);
            s.date = date;
            for (const QString &reference : references) {
                ServiceItem item;
                item.kind = ServiceItem::Kind::Scripture;
                item.title = item.body = reference;
                if (!translation.isEmpty())
                    itempassage::setTranslations(item.passage, {translation});
                s.items << item;
            }
            if (!ServiceStore(*songs.library()).save(s).ok)
                qFatal("not saved");
            return s.id;
        }
        // What a reading of `reference` shows now, or why it can't be shown.
        QString text(const QString &reference, const QString &translation = "NXT") const
        {
            BibleSource source(bibles.texts());
            const PassageResult r = source.verses(translation, parseReference(reference).ranges);
            return r.ok() ? r.passage.verses.first().text : r.error;
        }

        SongLibrary songs;
        BibleLibrary bibles;
        LiveState live;
        ServiceList services{&songs, &live};
        std::shared_ptr<FakeKey> key = std::make_shared<FakeKey>();
        ApiBibles api{&songs, &bibles, &services, [this](const QString &) { return key; }};
    };

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_folder;
    const QDate m_today = QDate::currentDate();

    static void serve(FakeApiBible &server, const QString &book, int chapter, const QString &text, bool held = false)
    {
        server.on(path(QStringLiteral("%1.%2").arg(book).arg(chapter)),
                  {200, FakeApiBible::chapter(book, chapter, {text, "Second."}), {}, held});
    }
    // Writes chapters to the library's file before the library opens.
    void store(const FetchedChapters &chapters)
    {
        QVERIFY(QDir().mkpath(m_folder));
        QCOMPARE(writeApiBibles(apiBiblesPath(m_folder), chapters, QDateTime::currentDateTimeUtc()), "");
    }
    static FetchedChapter stored(const QString &book, int chapter, const QString &text, int daysAgo)
    {
        return {QDateTime::currentDateTimeUtc().addDays(-daysAgo), false, {Verse{book, chapter, 1, 1, true, text, text}}};
    }
    static constexpr int kQuietMs = 400;   // longer than the wait that gathers changes

private slots:
    void init()
    {
        QSettings().remove("scripture/lookupHistory");
        m_dir = std::make_unique<QTemporaryDir>();
        m_folder = m_dir->filePath("library");
        QCOMPARE(writeTestBibles(m_folder + "-bibles.sqlite", {{"KJV", bundled()}, {"BSB", bundled()}}), "");
    }

    void getsTheServicesOfTheNextTwoWeeks()
    {
        FakeApiBible server;
        serve(server, "JHN", 3, "Three.");
        serve(server, "JHN", 4, "Four.");
        serve(server, "ACT", 3, "Acts.");
        serve(server, "ACT", 4, "Too late.");
        App app(m_folder, server);
        QCOMPARE(app.text("John 3:1"), "John 3 in NXT hasn't been fetched from API.Bible yet.");
        app.addService(m_today, {"John 3:1-2", "John 3:2; 4:1"});
        app.addService(m_today.addDays(14), {"Acts 3"});
        app.addService(m_today.addDays(15), {"Acts 4"});
        app.addService(m_today.addDays(-1), {"Acts 4"});
        app.services.createService("Another");   // as an import does, it says that the services changed
        QTRY_COMPARE(app.text("Acts 3:1"), "Acts.");
        QTRY_VERIFY(!app.api.fetching());
        QCOMPARE(app.text("John 3:1"), "Three.");
        QCOMPARE(app.text("John 4:1"), "Four.");
        QList<QByteArray> asked = server.paths();
        std::sort(asked.begin(), asked.end());
        QCOMPARE(asked, (QList<QByteArray>{path("ACT.3"), path("JHN.3"), path("JHN.4")}));   // each once
        QCOMPARE(app.key->reads, 1);
        QCOMPARE(app.api.problem(), "");
        // The chapter is in the file for the next start.
        QTRY_COMPARE(readApiBibles(apiBiblesPath(m_folder)).chapters.size(), 3);
    }

    // An unsigned build can show a Keychain dialog, so the app reads the key only when it needs it.
    void readsNoKeyWithNothingToGet_data()
    {
        QTest::addColumn<bool>("registered");
        QTest::addColumn<QString>("translation");
        QTest::newRow("no API translation") << false << "KJV";
        QTest::newRow("no reading uses it") << true << "KJV";
        QTest::newRow("its text is here") << true << "NXT";
    }
    void readsNoKeyWithNothingToGet()
    {
        QFETCH(bool, registered);
        QFETCH(QString, translation);
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Stored.", 3)}});
        FakeApiBible server;
        App app(m_folder, server, registered);
        app.addService(m_today, {"John 3:1"}, translation);
        app.services.createService("Another");
        QTest::qWait(kQuietMs);
        QCOMPARE(app.key->reads, 0);
        QVERIFY(server.requests.isEmpty());
        if (registered)
            QCOMPARE(app.text("John 3:1"), "Stored.");
    }

    void getsDueTextAgainAndKeepsShowingItMeanwhile()
    {
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Old.", 20)}, {{kBible, "JHN", 4}, stored("JHN", 4, "Unused.", 20)}});
        FakeApiBible server;
        serve(server, "JHN", 3, "New.", true);
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_COMPARE(server.paths(), QList<QByteArray>{path("JHN.3")});
        QCOMPARE(app.text("John 3:1"), "Old.");
        server.release();
        QTRY_COMPARE(app.text("John 3:1"), "New.");
        QTest::qWait(kQuietMs);
        QCOMPARE(server.requests.size(), 1);   // no reading uses John 4
    }

    void neverShowsExpiredText()
    {
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Old.", 31)}});
        FakeApiBible server;
        server.on(path("JHN.3"), {500, {}});
        App app(m_folder, server);
        QTRY_COMPARE(app.text("John 3:1"), "John 3 in NXT is over 30 days old, so it has to be fetched again.");
        // The text is deleted even though no service needs it and no new text arrived.
        QTRY_VERIFY(readApiBibles(apiBiblesPath(m_folder)).chapters.value({kBible, "JHN", 3}).verses.isEmpty());
    }

    void followsAReadingsChanges()
    {
        FakeApiBible server;
        serve(server, "JHN", 3, "Three.");
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        QVERIFY(app.services.createService("Sunday"));
        QVERIFY(app.services.addScripture(app.services.openId(), "John 3:1"));
        QTest::qWait(kQuietMs);
        QVERIFY(server.requests.isEmpty());   // it shows in the KJV
        QVERIFY(app.bibles.setDefaultTranslation("NXT"));
        QTRY_COMPARE(app.text("John 3:1"), "Three.");
        QVERIFY(app.services.addScripture(app.services.openId(), "John 4:1"));
        QTRY_COMPARE(app.text("John 4:1"), "Four.");
    }

    // The check runs on the GUI thread, even while a service is live (#208 review).
    void lookingForChaptersNeverWaitsForALockedLibrary()
    {
        FakeApiBible server;
        serve(server, "JHN", 3, "Three.", true);
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        QVERIFY(app.services.createService("Sunday"));
        QVERIFY(app.services.addScripture(app.services.openId(), "John 3:1", -1, "NXT"));
        app.addService(m_today.addDays(7), {"John 4:1"});
        QVERIFY(useRollbackJournal(*app.songs.library()));
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QElapsedTimer timer;
        timer.start();
        QTRY_COMPARE(server.paths(), QList<QByteArray>{path("JHN.3")});   // the open service is in memory
        QVERIFY_DIDNT_WAIT_ON_LOCK(timer.elapsed());
        QVERIFY(other.releaseLock());
        server.release();
        QTRY_COMPARE(app.text("John 4:1"), "Four.");
    }

    void pastedTextNeedsNoChapter()
    {
        FakeApiBible server;
        App app(m_folder, server);
        QVERIFY(app.services.createService("Sunday"));
        QVERIFY(app.services.addScripture(app.services.openId(), "John 3:1"));
        const QString item = app.services.items().first().toMap().value("id").toString();
        QVERIFY(app.services.setReadingPastedText(app.services.openId(), item, "NXT", "1 Pasted."));
        QVERIFY(app.bibles.setDefaultTranslation("NXT"));
        QTest::qWait(kQuietMs);
        QVERIFY(server.requests.isEmpty());
        // When its pasted text is for other verses, the reading still shows no other NXT text.
        QVERIFY(app.services.setReadingReference(app.services.openId(), item, "John 4:1"));
        QTest::qWait(kQuietMs);
        QVERIFY(server.requests.isEmpty());
        QVERIFY(!app.services.expandReading(app.services.openService()->items.first()).expansion.fromApiBible);
    }

    void aLiveReadingKeepsItsWords()
    {
        FakeApiBible server;
        serve(server, "JHN", 3, "Fetched.", true);
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        QVERIFY(app.bibles.setDefaultTranslation("NXT"));
        QVERIFY(app.services.createService("Sunday"));
        QVERIFY(app.services.addScripture(app.services.openId(), "John 3:1"));
        QVERIFY(app.services.addScripture(app.services.openId(), "John 4:1"));
        QVERIFY(app.services.goLive(0));
        const auto shown = [&app] { return app.live.content().regions.value("main").text; };
        QVERIFY2(shown().contains("Bundled JHN 3."), qPrintable(shown()));
        QTRY_COMPARE(server.requests.size(), 1);
        server.release();
        QTRY_COMPARE(app.text("John 3:1"), "Fetched.");
        QVERIFY2(shown().contains("Bundled JHN 3."), qPrintable(shown()));
        QVERIFY(app.services.goLive(1));
        QVERIFY(app.services.goLive(0));
        QVERIFY2(shown().contains("Fetched."), qPrintable(shown()));
        QVERIFY(app.services.expandReading(app.services.openService()->items.first()).expansion.fromApiBible);
        // Slides show the abbreviation as the credit. Settings shows the full notice.
        QCOMPARE(app.live.content().regions.value("attribution").text, "NXT");
    }

    void stopsAfterABadKeyUntilItChanges()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {401, "{}"});
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1", "John 4:1"});
        app.services.createService("Another");
        QTRY_COMPARE(app.api.problem(), "API.Bible rejected the key. Check it in Settings > Bibles.");
        app.services.createService("And another");
        QTest::qWait(kQuietMs);
        QCOMPARE(server.requests.size(), 1);
        QVERIFY(!app.api.fetching());

        serve(server, "JHN", 3, "Three.");
        app.api.keyChanged(false);
        QTRY_COMPARE(app.text("John 4:1"), "Four.");
        QCOMPARE(app.text("John 3:1"), "Three.");
        QCOMPARE(app.api.problem(), "");
        QCOMPARE(app.key->reads, 2);
    }

    void saysWhenThereIsNoKey()
    {
        FakeApiBible server;
        App app(m_folder, server);
        app.key->present = false;
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_COMPARE(app.api.problem(), "No API.Bible key is saved on this Mac. Add it in Settings > Bibles.");
        app.services.createService("And another");
        QTest::qWait(kQuietMs);
        QCOMPARE(app.key->reads, 1);
        QVERIFY(server.requests.isEmpty());
    }

    void oneForbiddenBibleDoesntStopTheOthers()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {403, "{}"});
        server.on(path("JHN.4"), {403, "{}"});
        server.on(path("JHN.3", "other-01"), {200, FakeApiBible::chapter("JHN", 3, {"Other."})});
        App app(m_folder, server);
        app.addTranslation("OTH", "other-01");
        app.addService(m_today, {"John 3:1", "John 4:1"});
        app.addService(m_today, {"John 3:1"}, "OTH");
        app.services.createService("Another");
        QTRY_COMPARE(app.text("John 3:1", "OTH"), "Other.");
        QTRY_VERIFY(!app.api.fetching());
        QVERIFY2(app.api.problem().contains("NXT"), qPrintable(app.api.problem()));
        QCOMPARE(server.requests.size(), 2);   // it doesn't ask for a second chapter of the forbidden one
    }

    void triesAgainAfterAnError()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {503, "{}"});
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_VERIFY(server.requests.size() >= 2);
        QVERIFY(!app.api.problem().isEmpty());
        serve(server, "JHN", 3, "Three.");
        QTRY_COMPARE(app.text("John 3:1"), "Three.");
        QCOMPARE(app.api.problem(), "");
    }

    void oneChaptersErrorDoesntHoldUpTheNext()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {500, "{}"});
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1", "John 4:1"});
        app.services.createService("Another");
        QTRY_COMPARE(app.text("John 4:1"), "Four.");
    }

    // An import on Sunday morning can't wait for what failed on Friday, when the waits have grown to hours.
    void anOldErrorDoesntHoldUpANewReading_data()
    {
        QTest::addColumn<int>("status");
        QTest::newRow("one chapter fails") << 500;
        QTest::newRow("the key's requests were used up") << 429;
    }
    void anOldErrorDoesntHoldUpANewReading()
    {
        QFETCH(const int, status);
        FakeApiBible server;
        server.on(path("JHN.3"), {status, "{}"});
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        app.api.setFirstWaitMs(60'000);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_VERIFY(!app.api.problem().isEmpty());
        app.services.createService("No new reading");
        QTest::qWait(kQuietMs);
        QCOMPARE(server.requests.size(), 1);
        app.addService(m_today, {"John 4:1"});
        app.services.createService("And another");
        QTRY_COMPARE(app.text("John 4:1"), "Four.");
        QCOMPARE(server.paths().value(1), path("JHN.4"));
    }

    void aReadingAddedDuringAFailingRequestIsTriedToo()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {429, "{}", {}, true});
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        app.api.setFirstWaitMs(60'000);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_COMPARE(server.requests.size(), 1);
        app.addService(m_today, {"John 4:1"});
        app.services.createService("And another");
        QTRY_COMPARE(app.api.outlook("NXT", parseReference("John 4:1").ranges).kind, ApiBibles::Outlook::OnTheWay);
        server.release();
        QTRY_COMPARE(app.text("John 4:1"), "Four.");
        QCOMPARE(server.paths().value(1), path("JHN.4"));
    }

    // Another program has the file at launch, without a connection. Then the file turns out to have the chapter.
    void aConnectionErrorEndsWhenTheTextIsInTheFile()
    {
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Three.", 1)}});
        FakeApiBible server;
        server.on(path("JHN.3"), {200, "{", {}, false, true});
        QSqlDatabase other = QSqlDatabase::addDatabase("QSQLITE", "other");
        other.setDatabaseName(apiBiblesPath(m_folder));
        QVERIFY(other.open() && QSqlQuery(other).exec("BEGIN EXCLUSIVE"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read"));
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_VERIFY_WITH_TIMEOUT(!app.api.problem().isEmpty(), 20'000);
        other.close();
        other = {};
        QSqlDatabase::removeDatabase("other");
        QTRY_COMPARE(app.text("John 3:1"), "Three.");
        QTRY_COMPARE(app.api.problem(), "");
        QVERIFY(!app.api.fetching());
    }

    // A Mac left running would use up the key's requests for the month.
    void doesntTryAgainWhatCantWork_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<int>("requests");
        QTest::newRow("400") << 400 << 1;
        QTest::newRow("429") << 429 << 4;   // a few times soon, in case it only was too many at once
    }
    void doesntTryAgainWhatCantWork()
    {
        QFETCH(const int, status);
        QFETCH(const int, requests);
        FakeApiBible server;
        server.on(path("JHN.3"), {status, "{}"});
        App app(m_folder, server);
        const QUuid id = app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_COMPARE(server.requests.size(), requests);
        QTRY_VERIFY(!app.api.problem().isEmpty());
        QTest::qWait(kQuietMs);
        QCOMPARE(server.requests.size(), requests);
        serve(server, "JHN", 3, "Three.");
        app.api.refreshService(id.toString(QUuid::WithoutBraces));
        QTRY_COMPARE(app.text("John 3:1"), "Three.");
        QCOMPARE(app.api.problem(), "");
    }

    void aRemovedTranslationsErrorGoesWithIt_data()
    {
        QTest::addColumn<int>("status");
        for (const int status : {403, 429, 500})
            QTest::addRow("%d", status) << status;
    }
    void aRemovedTranslationsErrorGoesWithIt()
    {
        QFETCH(const int, status);
        FakeApiBible server;
        server.on(path("JHN.3"), {status, "{}"});
        App app(m_folder, server);
        app.api.setFirstWaitMs(60'000);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_VERIFY(!app.api.problem().isEmpty());
        serve(server, "JHN", 3, "Three.");
        app.api.removeBible(kBible);
        QCOMPARE(app.api.problem(), "");
        app.bibles.registryChanged();   // as when it's ticked again
        QTRY_COMPARE(app.text("John 3:1"), "Three.");
    }

    void aMissingKeyIsNoProblemWithoutATranslation()
    {
        FakeApiBible server;
        App app(m_folder, server);
        app.key->present = false;
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_VERIFY(!app.api.problem().isEmpty());
        QVERIFY(saveApiBibles(*app.songs.library(), {}, {kBible}).ok);
        app.api.removeBible(kBible);
        app.bibles.registryChanged();
        QVERIFY(!app.api.available());
        QCOMPARE(app.api.problem(), "");
    }

    // The pre-service check is about the open service only.
    void theOutlookIsOfTheGivenReadings()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {400, "{}"});
        serve(server, "JHN", 4, "Four.", true);
        App app(m_folder, server);
        const auto reading = [](const QString &reference, const QString &pasted = {}) {
            ServiceItem item;
            item.kind = ServiceItem::Kind::Scripture;
            item.body = reference;
            itempassage::setTranslations(item.passage, {"NXT"});
            if (!pasted.isEmpty() && !itempassage::setPastedText(item.passage, "NXT", pasted, reference).isEmpty())
                qFatal("not pasted");
            return item;
        };
        using Outlook = ApiBibles::Outlook;
        app.addService(m_today, {"John 3:1", "John 4:1"});
        app.services.createService("Another");
        QTRY_COMPARE(app.api.outlook({reading("John 3:1")}).kind, Outlook::Never);
        QVERIFY(!app.api.outlook({reading("John 4:1"), reading("John 3:1")}).why.isEmpty());
        QCOMPARE(app.api.outlook({reading("John 4:1")}).kind, Outlook::OnTheWay);
        QCOMPARE(app.api.outlook({reading("John 3:1", "1 Pasted.")}).kind, Outlook::NotMissing);
        QTRY_COMPARE(server.requests.size(), 2);   // release() only answers what has arrived
        server.release();
        QTRY_COMPARE(app.api.outlook({reading("John 4:1")}).kind, Outlook::NotMissing);
    }

    void remembersAChapterThatTheBibleLacks()
    {
        FakeApiBible server;   // answers 404
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_COMPARE(app.text("John 3:1"), "NXT doesn't have John 3.");
        app.services.createService("And another");
        QTest::qWait(kQuietMs);
        QCOMPARE(server.requests.size(), 1);
    }

    void doesntAskAgainForAnAnswerItCantRead()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {200, "<html>"});
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_VERIFY(!app.api.problem().isEmpty());
        app.services.createService("And another");
        QTest::qWait(kQuietMs);
        QCOMPARE(server.requests.size(), 1);
    }

    void refreshGetsAServicesTextAgain()
    {
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Stored.", 1)}});
        FakeApiBible server;
        serve(server, "JHN", 3, "New.");
        App app(m_folder, server);
        const QUuid id = app.addService(m_today.addDays(40), {"John 3:1"});
        QTRY_COMPARE(app.text("John 3:1"), "Stored.");
        app.api.refreshService(id.toString(QUuid::WithoutBraces));
        QTRY_COMPARE(app.text("John 3:1"), "New.");
        QCOMPARE(server.requests.size(), 1);
        QTRY_COMPARE(app.services.report(), "Refreshed 1 chapter from API.Bible.");

        server.on(path("JHN.3"), {401, {}});
        app.api.refreshService(id.toString(QUuid::WithoutBraces));
        QTRY_COMPARE(app.services.report(),
                     "The scripture wasn't refreshed. API.Bible rejected the key. Check it in Settings > Bibles.");
        QCOMPARE(app.text("John 3:1"), "New.");

        app.api.refreshService(app.addService(m_today, {"John 3:1"}, "KJV").toString(QUuid::WithoutBraces));
        QCOMPARE(app.services.report(), "No reading in this service gets its text from API.Bible.");
    }

    void aRefreshDoesntReportAnotherServicesError()
    {
        FakeApiBible server;
        server.on(path("JHN.3"), {200, "<html>", {}, true});
        serve(server, "JHN", 4, "Four.");
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        const QUuid later = app.addService(m_today.addDays(40), {"John 4:1"});
        app.services.createService("Another");
        QTRY_COMPARE(server.requests.size(), 1);
        app.api.refreshService(later.toString(QUuid::WithoutBraces));
        server.release();
        QTRY_COMPARE(app.services.report(), "Refreshed 1 chapter from API.Bible.");
        QVERIFY(!app.api.problem().isEmpty());   // Settings still says what is wrong with the other
    }

    // The operator can still open recent passages from search with one click.
    void keepsThePassagesOfTheLookupHistory()
    {
        QSettings().setValue("scripture/lookupHistory", QVariantList{
            QVariantMap{{"reference", "John 3:1"}, {"query", "Jn 3:1"}, {"translation", "NXT"}},
            QVariantMap{{"reference", "John 4:1"}, {"query", "Jn 4:1"}, {"translation", "KJV"}}});
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Old.", 20)}});
        FakeApiBible server;
        serve(server, "JHN", 3, "New.");
        App app(m_folder, server);
        QTRY_COMPARE(app.text("John 3:1"), "New.");
        QTest::qWait(kQuietMs);
        QCOMPARE(server.paths(), QList<QByteArray>{path("JHN.3")});
    }

    void getsAWantedPassageFirst()
    {
        FakeApiBible server;
        serve(server, "JHN", 3, "Three.", true);
        serve(server, "JHN", 4, "Four.");
        serve(server, "ACT", 3, "Acts.");
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1", "John 4:1"});
        app.services.createService("Another");
        QTRY_COMPARE(server.requests.size(), 1);
        app.api.want("nxt", parseReference("Acts 3:1").ranges);
        app.api.want("KJV", parseReference("Acts 5:1").ranges);
        server.release();
        QTRY_VERIFY(!app.api.fetching());
        QCOMPARE(server.paths(), (QList<QByteArray>{path("JHN.3"), path("ACT.3"), path("JHN.4")}));
        QCOMPARE(app.text("Acts 3:1"), "Acts.");
    }

    void removingTheKeyOrATranslationDeletesItsText()
    {
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Mine.", 1)}, {{"other-01", "JHN", 3}, stored("JHN", 3, "Other.", 1)}});
        FakeApiBible server;
        App app(m_folder, server);
        app.addTranslation("OTH", "other-01");
        QTRY_COMPARE(app.text("John 3:1"), "Mine.");
        app.api.removeBible(kBible);
        QCOMPARE(app.text("John 3:1"), "John 3 in NXT hasn't been fetched from API.Bible yet.");
        QCOMPARE(app.text("John 3:1", "OTH"), "Other.");
        QTRY_COMPARE(readApiBibles(apiBiblesPath(m_folder)).chapters.size(), 1);
        app.key->present = false;
        app.api.keyChanged(true);
        QVERIFY(app.text("John 3:1", "OTH") != "Other.");
        QTRY_VERIFY(readApiBibles(apiBiblesPath(m_folder)).chapters.isEmpty());
    }

    void triesAFailedSaveAgain()
    {
        store({{{kBible, "JHN", 3}, stored("JHN", 3, "Mine.", 1)}});
        FakeApiBible server;
        App app(m_folder, server);
        QTRY_COMPARE(app.text("John 3:1"), "Mine.");
        QCOMPARE(withConnection(apiBiblesPath(m_folder), {}, [&app](QSqlDatabase &db) {
            if (!QSqlQuery(db).exec("BEGIN EXCLUSIVE"))
                return QStringLiteral("couldn't lock it");
            app.api.removeBible(kBible);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be saved"));
            QTest::qWait(1500);   // longer than it waits for a lock
            return QString();
        }), "");
        QTRY_VERIFY(readApiBibles(apiBiblesPath(m_folder)).chapters.isEmpty());
    }

    void anotherLibraryGetsNoneOfThisOnesText()
    {
        FakeApiBible server;
        serve(server, "JHN", 3, "Three.", true);
        App app(m_folder, server);
        app.addService(m_today, {"John 3:1"});
        app.services.createService("Another");
        QTRY_COMPARE(server.requests.size(), 1);
        const QString other = m_dir->filePath("other");
        QVERIFY(app.songs.openLibrary(other));
        app.addTranslation();
        server.release();
        QTest::qWait(kQuietMs);
        QCOMPARE(app.text("John 3:1"), "John 3 in NXT hasn't been fetched from API.Bible yet.");
        QVERIFY(!QFileInfo::exists(apiBiblesPath(other)));
        QVERIFY(!app.api.fetching());
    }
};

QTEST_MAIN(ApiBiblesTest)
#include "tst_apibibles.moc"
