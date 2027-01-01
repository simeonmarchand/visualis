#include "fakeapibible.h"
#include "testbibles.h"
#include "unreadabletable.h"

#include "library/songlibrary.h"
#include "scripture/apibiblechooser.h"
#include "scripture/apibibles.h"
#include "scripture/biblelibrary.h"
#include "scripture/itempassage.h"
#include "service/servicestore.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

constexpr char kList[] = R"({"data":[
    {"id":"web-01","abbreviation":"WEB","name":"World English Bible","copyright":"PUBLIC DOMAIN"},
    {"id":"kjv-01","abbreviation":"KJV","name":"King James Version","copyright":"PUBLIC DOMAIN"},
    {"id":"nxt-01","abbreviation":"NXT","name":"Next Test Bible","copyright":"Copyright 2020 Test Press"},
    {"id":"nxt-02","abbreviation":"NXT","name":"Next Test Bible, Study","copyright":"Copyright 2021 Test Press"},
    {"id":"abc-01","abbreviation":"ABC","name":"A Better Copy","copyright":"Copyright 2019 Test Press"}]})";

class FakeKey : public CredentialStore
{
public:
    explicit FakeKey(bool present) : CredentialStore(QStringLiteral("fake")), m_present(present) {}
    std::optional<QByteArray> loadSecret(QString *) const override
    {
        return m_present ? std::optional<QByteArray>("synthetic-key") : std::nullopt;
    }

private:
    bool m_present;
};

} // namespace

// #208: choosing translations in Settings > Bibles. The Bibles are made up.
class ApiBibleChooserTest : public QObject
{
    Q_OBJECT

    struct App {
        App(const QString &folder, FakeApiBible &server, bool withKey = true)
            : bibles(&songs, folder + "-bibles.sqlite")
            , api(&songs, &bibles, nullptr, [withKey](const QString &) { return std::make_shared<FakeKey>(withKey); })
        {
            if (!songs.openLibrary(folder))
                qFatal("no library");
            api.setBaseUrl(server.url());
        }
        QVariantMap row(const QString &id) const
        {
            for (const QVariant &b : chooser.bibles())
                if (b.toMap().value("id") == id)
                    return b.toMap();
            return {};
        }
        bool loaded()
        {
            chooser.load();
            return QTest::qWaitFor([this] { return !chooser.loading(); }) && chooser.problem().isEmpty();
        }
        QStringList registered() const
        {
            QStringList out;
            for (const BibleTranslation &t : bibles.registered())
                out << t.abbrev;
            return out;
        }

        SongLibrary songs;
        BibleLibrary bibles;
        ApiBibles api;
        ApiBibleChooser chooser{&songs, &bibles, &api};
    };

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_folder;

    static QStringList ids(const ApiBibleChooser &chooser)
    {
        QStringList out;
        for (const QVariant &b : chooser.bibles())
            out << b.toMap().value("id").toString();
        return out;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_folder = m_dir->filePath("library");
        UsfxImport text;
        text.verses << UsfxVerse{"JHN", 3, 1, 1, true, "Bundled.", "Bundled."};
        QCOMPARE(writeTestBibles(m_folder + "-bibles.sqlite", {{"KJV", text}, {"BSB", text}}), "");
    }

    void listsTheLicensedOnesFirst()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, kList});
        App app(m_folder, server);
        QVERIFY(app.loaded());
        QCOMPARE(ids(app.chooser), (QStringList{"abc-01", "nxt-01", "nxt-02", "kjv-01", "web-01"}));
        QCOMPARE(app.row("kjv-01").value("problem"), "KJV comes with Visualis.");
        QCOMPARE(app.row("nxt-01").value("notice"), "Copyright 2020 Test Press");
        app.chooser.setSearch("next test");
        QCOMPARE(ids(app.chooser), (QStringList{"nxt-01", "nxt-02"}));
        app.chooser.setSearch("abc");
        QCOMPARE(ids(app.chooser), QStringList{"abc-01"});
    }

    void registersTheTickedOnes()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, kList});
        App app(m_folder, server);
        QVERIFY(app.loaded());
        QVERIFY(!app.chooser.edited());
        app.chooser.setChosen("nxt-01", true);
        app.chooser.setChosen("kjv-01", true);   // refused
        QVERIFY(app.chooser.edited());
        QCOMPARE(app.row("nxt-02").value("problem"), "Another NXT is chosen.");
        QCOMPARE(app.row("kjv-01").value("chosen"), false);
        QVERIFY(!app.registered().contains("NXT"));   // not yet
        QVERIFY(app.chooser.apply());
        QVERIFY(app.registered().contains("NXT"));
        QCOMPARE(app.bibles.texts().api, (QList<ApiText>{{"NXT", "nxt-01"}}));

        QVERIFY(app.loaded());
        QCOMPARE(app.row("nxt-01").value("chosen"), true);
    }

    void untickingRemovesItAndItsText()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, kList});
        server.on("/v1/bibles/nxt-01/chapters/JHN.3", {200, FakeApiBible::chapter("JHN", 3, {"Fetched."})});
        App app(m_folder, server);
        QVERIFY(app.loaded());
        app.chooser.setChosen("nxt-01", true);
        QVERIFY(app.chooser.apply());
        QVERIFY(app.bibles.setDefaultTranslation("NXT"));
        app.api.want("NXT", parseReference("John 3:1").ranges);
        QTRY_VERIFY(app.bibles.texts().fetched);
        Service sunday;
        sunday.title = "Sunday";
        ServiceItem reading;
        reading.kind = ServiceItem::Kind::Scripture;
        reading.body = "John 3:1";
        itempassage::setTranslations(reading.passage, {"NXT"});
        sunday.items << reading;
        QVERIFY(ServiceStore(*app.songs.library()).save(sunday).ok);

        QVERIFY(app.loaded());
        QVERIFY(app.chooser.removal().isEmpty());
        app.chooser.setChosen("nxt-01", false);
        QCOMPARE(app.chooser.removal(), (QVariantMap{{"names", QStringList{"NXT"}}, {"users", QStringList{"Sunday"}},
                                                     {"unchecked", false}, {"isDefault", true}}));
        {
            UnreadableTable services(app.songs.library()->database(), "service_item");
            QVERIFY(services.hide());
            app.chooser.setChosen("nxt-01", false);
            QCOMPARE(app.chooser.removal().value("unchecked"), true);   // not "no service uses it"
            QVERIFY(services.restore());
        }
        QVERIFY(app.chooser.apply());
        QVERIFY(!app.registered().contains("NXT"));
        QCOMPARE(app.bibles.defaultTranslation(), "KJV");
        QVERIFY(!app.bibles.texts().fetched);
    }

    void stillListsOneThatTheKeyLost()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, kList});
        App app(m_folder, server);
        QVERIFY(app.loaded());
        app.chooser.setChosen("abc-01", true);
        QVERIFY(app.chooser.apply());
        server.on("/v1/bibles", {200, R"({"data":[]})"});
        QVERIFY(app.loaded());
        QCOMPARE(ids(app.chooser), QStringList{"abc-01"});
        QCOMPARE(app.row("abc-01").value("chosen"), true);
    }

    // The church's plan ended, or it has no internet.
    void removesATranslationWithoutAList()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, kList});
        App app(m_folder, server);
        QVERIFY(app.loaded());
        app.chooser.setChosen("nxt-01", true);
        app.chooser.setChosen("abc-01", true);
        QVERIFY(app.chooser.apply());
        server.on("/v1/bibles", {403, "{}"});
        QVERIFY(!app.loaded());
        QCOMPARE(app.chooser.problem(), "API.Bible rejected the key.");
        QCOMPARE(ids(app.chooser), (QStringList{"abc-01", "nxt-01"}));
        app.chooser.setChosen("nxt-01", false);
        QCOMPARE(app.chooser.problem(), "API.Bible rejected the key.");
        QVERIFY(app.chooser.apply());
        QVERIFY(!app.registered().contains("NXT"));
        QCOMPARE(app.bibles.texts().api, (QList<ApiText>{{"ABC", "abc-01"}}));
        QCOMPARE(findTranslation(app.bibles.registered(), "ABC")->attributionFull, "Copyright 2019 Test Press");
    }

    void saysWhyThereIsNoList()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {403, "{}"});
        App app(m_folder, server);
        QVERIFY(!app.loaded());
        QCOMPARE(app.chooser.problem(), "API.Bible rejected the key.");
        QVERIFY(app.chooser.bibles().isEmpty());

        App keyless(m_dir->filePath("other"), server, false);
        QVERIFY(!keyless.loaded());
        QCOMPARE(keyless.chooser.problem(), "No API.Bible key is saved on this Mac. Add it in Settings > Bibles.");
    }

    void cancelStopsAsking()
    {
        FakeApiBible server;
        server.on("/v1/bibles", {200, kList, {}, true});
        App app(m_folder, server);
        app.chooser.load();
        QTRY_COMPARE(server.requests.size(), 1);
        app.chooser.cancel();
        QVERIFY(!app.chooser.loading());
        server.release();
        QTest::qWait(50);
        QVERIFY(app.chooser.bibles().isEmpty());
    }
};

QTEST_MAIN(ApiBibleChooserTest)
#include "tst_apibiblechooser.moc"
