#include "library/searchtext.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

// Global search (#160): one search over songs (titles and lyrics), media, services and
// service items.
class SearchTest : public QObject
{
    Q_OBJECT

private slots:
    void searchKeyFoldsWhatAnOperatorWouldNotType_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("key");
        QTest::newRow("case") << "Amazing GRACE" << "amazing grace";
        QTest::newRow("beyond ASCII") << "ÉGLISE Straße" << "eglise strasse";
        QTest::newRow("accents") << "Jesús, mi Señor" << "jesus mi senor";
        QTest::newRow("apostrophes") << "I'm Yours, Lord’s" << "im yours lords";
        QTest::newRow("line breaks and punctuation") << "How sweet\nthe sound!  (that saved)" << "how sweet the sound that saved";
        QTest::newRow("ends trimmed") << "  - Holy -  " << "holy";
        QTest::newRow("digits kept") << "Psalm 23" << "psalm 23";
        QTest::newRow("empty") << "" << "";
    }

    void searchKeyFoldsWhatAnOperatorWouldNotType()
    {
        QFETCH(QString, text);
        QFETCH(QString, key);
        QCOMPARE(searchKey(text), key);
    }

    void songTextsListEverySongsSlidesInGroupOrder()
    {
        const auto library = openLibrary();
        SongStore store(*library);
        Song grace = song("Amazing Grace", {{"Amazing grace\nHow sweet", "That saved"}, {"'Twas grace"}});
        Song still = song("Be Still", {{"Be still my soul"}});
        QVERIFY(store.saveAlone(grace, Library::Transaction::Lock::Wait).ok);
        QVERIFY(store.saveAlone(still, Library::Transaction::Lock::Wait).ok);

        QList<SongText> texts = store.texts();
        std::sort(texts.begin(), texts.end(), [](const SongText &a, const SongText &b) { return a.title < b.title; });
        QCOMPARE(texts.size(), 2);
        QCOMPARE(texts[0].id, grace.id);
        QCOMPARE(texts[0].title, QStringLiteral("Amazing Grace"));
        QCOMPARE(texts[0].slides, QStringList({"Amazing grace\nHow sweet", "That saved", "'Twas grace"}));
        QCOMPARE(texts[1].slides, QStringList({"Be still my soul"}));
    }

    // A group whose stored slides another program mangled costs only its own slides.
    void songTextsSkipAGroupWithUnreadableSlides()
    {
        const auto library = openLibrary();
        SongStore store(*library);
        Song s = song("Holy", {{"Holy holy holy"}, {"Early in the morning"}});
        QVERIFY(store.saveAlone(s, Library::Transaction::Lock::Wait).ok);
        QSqlQuery q(library->database());
        QVERIFY(q.exec(QStringLiteral("UPDATE song_group SET slides = 'not json' WHERE position = 0")));

        const QList<SongText> texts = store.texts();
        QCOMPARE(texts.size(), 1);
        QCOMPARE(texts[0].slides, QStringList({"Early in the morning"}));
    }

    void serviceItemsAreFoundByTitleOrTextIgnoringCaseAndAccents()
    {
        const auto library = openLibrary();
        ServiceStore store(*library);
        Service older = service("Christmas Eve", QDate(2026, 12, 24),
                                {item(ServiceItem::Kind::Header, "WELCOME"), item(ServiceItem::Kind::Song, "Silent Night")});
        Service newer = service("Épiphanie", QDate(2027, 1, 6),
                                {item(ServiceItem::Kind::Text, "Announcements", "Café après le culte"),
                                 item(ServiceItem::Kind::Header, "Welcome back")});
        QVERIFY(store.save(older, Library::Transaction::Lock::Wait).ok);
        QVERIFY(store.save(newer, Library::Transaction::Lock::Wait).ok);

        int total = -1;
        const QList<ItemMatch> welcome = store.searchItems("welcome", 50, &total);
        QCOMPARE(total, 2);
        QCOMPARE(welcome.size(), 2);
        QCOMPARE(welcome[0].title, QStringLiteral("Welcome back"));   // the newer service first
        QCOMPARE(welcome[0].service.id, newer.id);
        QCOMPARE(welcome[0].service.title, QStringLiteral("Épiphanie"));
        QCOMPARE(welcome[0].service.date, QDate(2027, 1, 6));
        QCOMPARE(welcome[0].itemId, newer.items[1].id);
        QCOMPARE(welcome[0].kind, ServiceItem::Kind::Header);
        QCOMPARE(welcome[1].title, QStringLiteral("WELCOME"));

        const QList<ItemMatch> cafe = store.searchItems("CAFE apres", 50);
        QCOMPARE(cafe.size(), 1);
        QCOMPARE(cafe[0].title, QStringLiteral("Announcements"));

        QVERIFY(store.searchItems("", 50, &total).isEmpty());
        QCOMPARE(total, 0);
        QVERIFY(store.searchItems("welcome easter", 50).isEmpty());
    }

    void serviceItemSearchStopsAtTheLimitButCountsEveryMatch()
    {
        const auto library = openLibrary();
        ServiceStore store(*library);
        QList<ServiceItem> items;
        for (int i = 0; i < 5; ++i)
            items << item(ServiceItem::Kind::Header, QStringLiteral("Prayer %1").arg(i + 1));
        Service s = service("Prayer night", QDate(2026, 11, 1), items);
        QVERIFY(store.save(s, Library::Transaction::Lock::Wait).ok);

        int total = 0;
        const QList<ItemMatch> found = store.searchItems("prayer", 3, &total);
        QCOMPARE(total, 5);
        QCOMPARE(found.size(), 3);
        QCOMPARE(found[2].title, QStringLiteral("Prayer 3"));
    }

private:
    static ServiceItem item(ServiceItem::Kind kind, const QString &title, const QString &body = {})
    {
        ServiceItem it;
        it.kind = kind;
        it.title = title;
        it.body = body;
        return it;
    }

    static Service service(const QString &title, QDate date, const QList<ServiceItem> &items)
    {
        Service s;
        s.title = title;
        s.date = date;
        s.items = items;
        return s;
    }

    std::unique_ptr<Library> openLibrary()
    {
        auto library = Library::open(m_dir.filePath(QString::number(++m_libraries))).library;
        if (!library)
            qFatal("couldn't open a test library");
        return library;
    }

    // A song with one group per entry, each with these slides.
    static Song song(const QString &title, const QList<QStringList> &groups)
    {
        Song s;
        s.title = title;
        for (int i = 0; i < groups.size(); ++i)
            s.groups << Group{QUuid::createUuid(), QStringLiteral("Verse %1").arg(i + 1), {}, groups[i]};
        return s;
    }

    QTemporaryDir m_dir;
    int m_libraries = 0;
};

QTEST_MAIN(SearchTest)
#include "tst_search.moc"
