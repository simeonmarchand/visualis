#include "library/globalsearch.h"
#include "library/medialibrary.h"
#include "library/searchtext.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "service/servicestore.h"
#include "song/songstore.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QRandomGenerator>
#include <QTimer>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <memory>

#include "otherprogram.h"
#include "testkeychain.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Global search (#160): one search over songs (titles and lyrics), media, services and
// service items.
class SearchTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }

    void init()
    {
        QVERIFY(m_dir.isValid());
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        m_services = m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
        m_media = m_engine->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        m_search = m_engine->singletonInstance<GlobalSearch *>("Visualis.Ui", "GlobalSearch");
        QVERIFY(m_songs && m_services && m_media && m_search);
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
    }

    void cleanup() { m_engine.reset(); }

    void searchKeyFoldsWhatAnOperatorWouldNotType_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("key");
        QTest::newRow("case") << "Amazing GRACE" << "amazing grace";
        QTest::newRow("beyond ASCII") << "ÉGLISE Straße" << "eglise strasse";
        QTest::newRow("accents") << "Jesús, mi Señor" << "jesus mi senor";
        QTest::newRow("apostrophes") << "I'm Yours, Lord’s" << "im yours lords";
        QTest::newRow("other apostrophes") << QString::fromUtf8("Rock‘n Lordʼs") << "rockn lords";
        QTest::newRow("dotted capital I") << QString::fromUtf8("İzmir") << "izmir";
        QTest::newRow("I with a combining dot") << QString::fromUtf8("I\u0307zmir") << "izmir";
        QTest::newRow("dotless i stays") << QString::fromUtf8("ılık") << QString::fromUtf8("ılık");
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

    // What an operator half-remembers or mistypes still matches the title they meant (#183).
    void fuzzyScoreMatchesAbbreviationsReorderingAndATypo_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("query");
        QTest::addColumn<bool>("matches");
        QTest::newRow("the title") << "Amazing Grace" << "amazing grace" << true;
        QTest::newRow("a word's start") << "Amazing Grace" << "gra" << true;
        QTest::newRow("letters in order") << "Amazing Grace" << "amzgr" << true;
        QTest::newRow("initials") << "How Great Is Our God" << "hgiog" << true;
        QTest::newRow("words out of order") << "Amazing Grace" << "grace amazing" << true;
        QTest::newRow("a wrong letter") << "Amazing Grace" << "amazimg grace" << true;
        QTest::newRow("swapped letters") << "Amazing Grace" << "amaizng" << true;
        QTest::newRow("an extra letter") << "Amazing Grace" << "amazzing" << true;
        QTest::newRow("a typo while still typing") << "Amazing Grace" << "amazimg gr" << true;
        QTest::newRow("accents folded") << "Jesús, mi Señor" << "jesus senor" << true;
        QTest::newRow("unrelated") << "Amazing Grace" << "xyz" << false;
        QTest::newRow("one word missing") << "Amazing Grace" << "amazing love" << false;
        QTest::newRow("two typos in a word") << "Amazing Grace" << "amaxinq" << false;
        QTest::newRow("no typo in a short word") << "Be Still" << "bw" << false;
        QTest::newRow("nothing typed") << "Amazing Grace" << "" << false;
    }

    void fuzzyScoreMatchesAbbreviationsReorderingAndATypo()
    {
        QFETCH(QString, title);
        QFETCH(QString, query);
        QFETCH(bool, matches);
        QCOMPARE(fuzzyScore(searchKey(title), searchKey(query)) > 0, matches);
    }

    // The title the operator meant scores above another that also matches.
    void fuzzyScoreRanksTheCloserTitleHigher_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("better");
        QTest::addColumn<QString>("worse");
        QTest::newRow("letters together") << "holy" << "Holy Forever" << "How Lovely Is Your Dwelling";
        QTest::newRow("at the start") << "grace" << "Grace Alone" << "Amazing Grace";
        QTest::newRow("whole words") << "great god" << "How Great Is Our God" << "Great Are You Lord";
        QTest::newRow("in the typed order") << "great god" << "Great God of Wonders" << "God Is Great";
        QTest::newRow("word starts") << "amzgr" << "Amazing Grace" << "Amazing Love (Grandeur)";
        QTest::newRow("no typo") << "lord" << "Lord I Need You" << "Lore of the Kingdom";
    }

    void fuzzyScoreRanksTheCloserTitleHigher()
    {
        QFETCH(QString, query);
        QFETCH(QString, better);
        QFETCH(QString, worse);
        const int worseScore = fuzzyScore(searchKey(worse), searchKey(query));
        QVERIFY(worseScore > 0);
        QVERIFY2(fuzzyScore(searchKey(better), searchKey(query)) > worseScore, qPrintable(QString::number(worseScore)));
    }

    // A song found by a line of its lyrics ranks below a title with the query's words, and
    // above a title the query's letters are only scattered through.
    void aLyricLineRanksBetweenCleanAndScatteredTitles_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("cleanTitle");
        QTest::addColumn<QString>("scatteredTitle");
        QTest::newRow("one word") << "holy" << "Holy Forever" << "How Lovely Is Your Dwelling";
        QTest::newRow("words apart") << "great god" << "How Great Is Our God" << "Great Are You Lord";
        QTest::newRow("a word's middle") << "ace" << "Amazing Grace" << "All Creatures";
    }

    void aLyricLineRanksBetweenCleanAndScatteredTitles()
    {
        QFETCH(QString, query);
        QFETCH(QString, cleanTitle);
        QFETCH(QString, scatteredTitle);
        const QString queryKey = searchKey(query);
        const int lyric = lyricScore(queryKey);
        QVERIFY(fuzzyScore(searchKey(cleanTitle), queryKey) > lyric);
        const int scattered = fuzzyScore(searchKey(scatteredTitle), queryKey);
        QVERIFY(scattered > 0);
        QVERIFY2(lyric > scattered, qPrintable(QStringLiteral("%1 vs %2").arg(lyric).arg(scattered)));
    }

    void songTextsListEverySongsSlidesInGroupOrder()
    {
        const auto library = openLibrary();
        SongStore store(*library);
        Song grace = song("Amazing Grace", {{"Amazing grace\nHow sweet", "That saved"}, {"'Twas grace"}});
        Song still = song("Be Still", {{"Be still my soul"}});
        QVERIFY(store.saveAlone(grace, Library::Transaction::Lock::Wait).ok);
        QVERIFY(store.saveAlone(still, Library::Transaction::Lock::Wait).ok);

        QList<SongText> texts = store.texts({}, 10).value();
        std::sort(texts.begin(), texts.end(), [](const SongText &a, const SongText &b) { return a.title < b.title; });
        QCOMPARE(texts.size(), 2);
        QCOMPARE(texts[0].id, grace.id);
        QCOMPARE(texts[0].title, QStringLiteral("Amazing Grace"));
        QCOMPARE(texts[0].slides, QStringList({"Amazing grace\nHow sweet", "That saved", "'Twas grace"}));
        QCOMPARE(texts[1].slides, QStringList({"Be still my soul"}));
    }

    // Read a few songs at a time, in id order, each after the last one read.
    void songTextsComeInPages()
    {
        const auto library = openLibrary();
        SongStore store(*library);
        QList<QUuid> ids;
        for (const QString &title : {"One", "Two", "Three"}) {
            Song s = song(title, {{title + " verse"}, {title + " chorus"}});
            QVERIFY(store.saveAlone(s, Library::Transaction::Lock::Wait).ok);
            ids << s.id;
        }
        std::sort(ids.begin(), ids.end(), [](const QUuid &a, const QUuid &b) {
            return a.toString(QUuid::WithoutBraces) < b.toString(QUuid::WithoutBraces);
        });

        const QList<SongText> first = store.texts({}, 2).value();
        QCOMPARE(first.size(), 2);
        QCOMPARE(first[0].id, ids[0]);
        QCOMPARE(first[1].id, ids[1]);
        QCOMPARE(first[1].slides.size(), 2);
        const QList<SongText> rest = store.texts(first.last().id, 2).value();
        QCOMPARE(rest.size(), 1);
        QCOMPARE(rest[0].id, ids[2]);
        QVERIFY(store.texts(rest.last().id, 2).value().isEmpty());
    }

    // A read that fails says so, rather than looking like an empty library.
    void failedReadsSaySo()
    {
        const auto library = openLibrary();
        Song s = song("Holy", {{"Holy holy holy"}});
        QVERIFY(SongStore(*library).saveAlone(s, Library::Transaction::Lock::Wait).ok);
        QSqlQuery q(library->database());
        QVERIFY(q.exec("ALTER TABLE song_group RENAME TO song_group_away"));
        QVERIFY(q.exec("ALTER TABLE service_item RENAME TO service_item_away"));

        QVERIFY(!SongStore(*library).texts({}, 10));
        const ServiceStore::ItemSearch items = ServiceStore(*library).searchItems("holy", 10);
        QVERIFY(!items.ok);
        QVERIFY(items.matches.isEmpty());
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

        const QList<SongText> texts = store.texts({}, 10).value();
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

        const ServiceStore::ItemSearch found = store.searchItems("welcome", 50);
        const QList<ItemMatch> &welcome = found.matches;
        QCOMPARE(found.total, 2);
        QCOMPARE(welcome.size(), 2);
        QCOMPARE(welcome[0].title, QStringLiteral("Welcome back"));   // the newer service first
        QCOMPARE(welcome[0].service.id, newer.id);
        QCOMPARE(welcome[0].service.title, QStringLiteral("Épiphanie"));
        QCOMPARE(welcome[0].service.date, QDate(2027, 1, 6));
        QCOMPARE(welcome[0].itemId, newer.items[1].id);
        QCOMPARE(welcome[0].kind, ServiceItem::Kind::Header);
        QCOMPARE(welcome[1].title, QStringLiteral("WELCOME"));

        const QList<ItemMatch> cafe = store.searchItems("CAFE apres", 50).matches;
        QCOMPARE(cafe.size(), 1);
        QCOMPARE(cafe[0].title, QStringLiteral("Announcements"));

        QVERIFY(store.searchItems("", 50).matches.isEmpty());
        QVERIFY(store.searchItems("", 50).ok);
        QCOMPARE(store.searchItems("", 50).total, 0);
        QVERIFY(store.searchItems("welcome easter", 50).matches.isEmpty());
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

        const ServiceStore::ItemSearch found = store.searchItems("prayer", 3);
        QCOMPARE(found.total, 5);
        QCOMPARE(found.matches.size(), 3);
        QCOMPARE(found.matches[2].title, QStringLiteral("Prayer 3"));
    }

    // A remembered lyric line finds its song whatever the case, accents, punctuation, or
    // line breaks, and says where; songs with the words in their title come first.
    void aLyricLineFindsItsSongWithASnippet()
    {
        addSong("Amazing Grace", {{"Amazing grace, how sweet\nThe sound that saved", "A wretch like me"}});
        addSong("Graceful", {{"Nothing here"}});
        addSong("Cornerstone", {{"My hope is built", "Christ alone; CORNERSTONE"}, {"Weak made strong\nIn the Saviour's love"}});

        m_search->setQuery("saviours LOVE");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Cornerstone"}));
        QCOMPARE(m_search->songs()[0].toMap().value("snippet").toString(), QStringLiteral("Weak made strong / In the Saviour's love"));

        m_search->setQuery("Sweet the SOUND");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Amazing Grace"}));
        QCOMPARE(m_search->songs()[0].toMap().value("snippet").toString(),
                 QStringLiteral("Amazing grace, how sweet / The sound that saved"));

        m_search->setQuery("grace");   // a title that starts with it first
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Graceful", "Amazing Grace"}));
        m_search->setQuery("cornerstone");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Cornerstone"}));
        QCOMPARE(m_search->songs()[0].toMap().value("id").toString(), m_songs->songs()[1].toMap().value("id").toString());
    }

    // Abbreviated, reordered and mistyped titles find the song meant, first, among others
    // that also match.
    void fuzzyAndMistypedQueriesFindTheSongMeantFirst_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("first");
        QTest::newRow("letters in order") << "amzgr" << "Amazing Grace";
        QTest::newRow("initials") << "hgiog" << "How Great Is Our God";
        QTest::newRow("a wrong letter") << "amazimg grace" << "Amazing Grace";
        QTest::newRow("swapped letters") << "how graet thou" << "How Great Thou Art";
        QTest::newRow("words left out") << "mighty save" << "Mighty to Save";
        QTest::newRow("out of order") << "lord great" << "Great Are You Lord";
    }

    void fuzzyAndMistypedQueriesFindTheSongMeantFirst()
    {
        QFETCH(QString, query);
        QFETCH(QString, first);
        for (const char *title : {"Amazing Love", "Grace Alone", "A Mighty Fortress", "Amazing Grace", "How Great Is Our God",
                                  "How Great Thou Art", "Great Are You Lord", "Mighty to Save", "God of Wonders"})
            addSong(title, {{"Sing to the Lord"}});
        m_search->setQuery(query);
        QTRY_VERIFY(!m_search->songs().isEmpty());
        QCOMPARE(titles(m_search->songs()).first(), first);
    }

    // A song found by its lyrics comes after a title with the word, before a title the
    // letters are only scattered through.
    void lyricMatchesRankAmongTitleMatches()
    {
        addSong("How Lovely Is Your Dwelling", {{"Sing"}});
        addSong("We Fall Down", {{"And cry holy, holy, holy"}});
        addSong("Holy Forever", {{"Sing"}});
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever", "We Fall Down", "How Lovely Is Your Dwelling"}));
    }

    // The cached lyrics follow the library: what the results show changes with an edit, a
    // new song, a deleted one, or another library, without typing again.
    void resultsFollowSongEditsWhileShowing()
    {
        const QString holy = addSong("Holy", {{"Early in the morning"}});
        m_search->setQuery("the morning");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy"}));

        Song edited = *m_songs->loadSong(QUuid::fromString(holy));
        edited.groups[0].slides = {"Late at night"};
        QVERIFY(m_songs->saveSong(edited, Library::Transaction::Lock::Wait).ok);
        QTRY_COMPARE(titles(m_search->songs()), QStringList());

        const QString broken = addSong("Morning Has Broken", {{"Praise for the morning"}});
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Morning Has Broken"}));
        QVERIFY(m_songs->removeSong(broken));
        QTRY_COMPARE(titles(m_search->songs()), QStringList());

        addSong("Morning Has Broken", {{"Praise for the morning"}});
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Morning Has Broken"}));
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QTRY_COMPARE(titles(m_search->songs()), QStringList());
    }

    // Typing in the sidebar's song filter changes no song, so the results don't change, even
    // with a service open (whose list refreshes on every keystroke).
    void theSidebarFilterDoesNotSearchAgain()
    {
        addSong("Holy Forever", {{"Holy forever"}});
        QVERIFY(m_services->createService("Holy Week"));
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
        // Saved behind the search's back: any search that runs now would find it.
        Service unseen = service("Holy Saturday", QDate(2026, 4, 4), {});
        QVERIFY(ServiceStore(*m_songs->library()).save(unseen, Library::Transaction::Lock::Wait).ok);
        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        m_songs->setSearch("h");
        m_songs->setSearch("ho");
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(titles(m_search->services()), QStringList({"Holy Week"}));

        addSong("Holy Spirit", {{"Holy Spirit you are welcome here"}});   // still follows real changes
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever", "Holy Spirit"}));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_search->services().size(), 2);
    }

    // Typing runs one search, after the operator pauses; clearing the field clears at once,
    // and a search still waiting doesn't bring results back.
    void typingSearchesOnceAfterAPauseAndClearingIsImmediate()
    {
        addSong("Holy Forever", {{"Holy forever"}});
        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        m_search->setQuery("h");
        m_search->setQuery("ho");
        m_search->setQuery("holy");
        QCOMPARE(changed.count(), 0);
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
        QCOMPARE(changed.count(), 1);

        m_search->setQuery("holy f");
        m_search->setQuery("");
        QCOMPARE(changed.count(), 2);
        QVERIFY(m_search->songs().isEmpty());
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QCOMPARE(changed.count(), 2);
        QVERIFY(m_search->songs().isEmpty());

        // Punctuation alone searches for nothing.
        m_search->setQuery(" - ");
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QVERIFY(m_search->songs().isEmpty());
    }

    // Enter searches without waiting, and the search that was waiting doesn't run again.
    void searchingNowSkipsThePause()
    {
        addSong("Holy Forever", {{"Holy forever"}});
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
        m_search->setQuery("nothing");
        QTRY_VERIFY(m_search->songs().isEmpty());

        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        m_search->setQuery("forever");
        m_search->searchNow();
        QCOMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QCOMPARE(changed.count(), 1);
    }

    // A read that fails (here another program has renamed the tables it reads) isn't taken
    // for the end of the library: nothing half-read is kept, and once the reads work again
    // everything is found without any song changing.
    void aFailedReadLosesNoSongs()
    {
        addSong("Holy Forever", {{"Holy forever"}});
        QVERIFY(m_services->createService("Holy Week"));
        QVERIFY(m_services->addHeader(m_services->openId(), "Holy Communion"));
        OtherProgram other(m_songs->folder());
        QSqlQuery q(other.database());
        QVERIFY(q.exec("ALTER TABLE song_group RENAME TO song_group_away"));
        QVERIFY(q.exec("ALTER TABLE service_item RENAME TO service_item_away"));

        m_search->setQuery("holy");
        m_search->searchNow();
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QVERIFY(m_search->songs().isEmpty());
        QVERIFY(m_search->items().isEmpty());

        QVERIFY(q.exec("ALTER TABLE song_group_away RENAME TO song_group"));
        QVERIFY(q.exec("ALTER TABLE service_item_away RENAME TO service_item"));
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
        m_search->setQuery("communion");
        QTRY_COMPARE(titles(m_search->items()), QStringList({"Holy Communion"}));
    }

    // A refresh whose item read fails keeps the services and items already shown, and tries
    // again by itself: what changed meanwhile shows up without another edit or keystroke.
    void aFailedItemReadKeepsServicesAndItemsAndRetries()
    {
        const QString holy = addSong("Holy Forever", {{"Holy forever"}});
        QVERIFY(m_services->createService("Holy Week"));
        const QString week = m_services->openId();
        QVERIFY(m_services->addHeader(week, "Holy Communion"));
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->items()), QStringList({"Holy Communion"}));
        QCOMPARE(titles(m_search->services()), QStringList({"Holy Week"}));

        OtherProgram other(m_songs->folder());
        QSqlQuery q(other.database());
        QVERIFY(q.exec("ALTER TABLE service_item RENAME TO service_item_away"));
        m_songs->songsWritten({QUuid::fromString(holy)});   // a refresh, with the item read failing
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QCOMPARE(titles(m_search->services()), QStringList({"Holy Week"}));
        QCOMPARE(titles(m_search->items()), QStringList({"Holy Communion"}));
        QCOMPARE(m_search->totals().value("items").toInt(), 1);

        // Another program adds an item and lets go: the retry finds it, with no signal.
        QVERIFY(q.exec(QStringLiteral("INSERT INTO service_item_away (id, service_id, position, kind, title) "
                                      "VALUES ('%1', '%2', 1, 'header', 'Holy vigil')")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), week)));
        QVERIFY(q.exec("ALTER TABLE service_item_away RENAME TO service_item"));
        QTRY_COMPARE(titles(m_search->items()), QStringList({"Holy Communion", "Holy vigil"}));
    }

    // While the cache rebuilds, results for another query aren't shown as this one's.
    void resultsForAnotherQueryGoWhileTheCacheRebuilds()
    {
        const QString holy = addSong("Holy Forever", {{"Holy forever"}});
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));

        OtherProgram other(m_songs->folder());
        QSqlQuery q(other.database());
        QVERIFY(q.exec("ALTER TABLE song_group RENAME TO song_group_away"));   // holds up the rebuild
        m_songs->songsWritten({QUuid::fromString(holy)});
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QCOMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));   // same query: kept

        m_search->setQuery("nothing like it");
        QTRY_VERIFY(m_search->songs().isEmpty());
        QVERIFY(q.exec("ALTER TABLE song_group_away RENAME TO song_group"));
        m_search->setQuery("forever");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
    }

    // A common word stops at 50 songs, title matches first, and says how many there were.
    void aCommonWordShowsFiftySongsAndCountsTheRest()
    {
        for (int i = 1; i <= 55; ++i)
            addSong(QStringLiteral("Psalm %1").arg(i, 2, 10, QChar('0')), {{"Sing"}});
        for (int i = 1; i <= 5; ++i)
            addSong(QStringLiteral("Hymn %1").arg(i), {{"A psalm of praise"}});

        m_search->setQuery("psalm");
        QTRY_COMPARE(m_search->songs().size(), GlobalSearch::kGroupLimit);
        QCOMPARE(m_search->totals().value("songs").toInt(), 60);
        QCOMPARE(titles(m_search->songs()).first(), QStringLiteral("Psalm 01"));
        QCOMPARE(titles(m_search->songs()).last(), QStringLiteral("Psalm 50"));

        m_search->setQuery("praise");
        QTRY_COMPARE(m_search->songs().size(), 5);
        QCOMPARE(m_search->totals().value("songs").toInt(), 5);
        m_search->setQuery("");
        QCOMPARE(m_search->totals().value("songs").toInt(), 0);
    }

    // Services by title and items by title, with the service they're in; both follow edits.
    void servicesAndTheirItemsAreFound()
    {
        QVERIFY(m_services->createService("Easter Sunday"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addHeader(easter, "Welcome to Easter"));
        QVERIFY(m_services->createService("Christmas Eve"));
        const QString christmas = m_services->openId();

        m_search->setQuery("EASTER");
        QTRY_COMPARE(titles(m_search->services()), QStringList({"Easter Sunday"}));
        QCOMPARE(m_search->services()[0].toMap().value("id").toString(), easter);
        QCOMPARE(m_search->services()[0].toMap().value("date").toString(), m_services->services()[0].toMap().value("date").toString());
        QCOMPARE(titles(m_search->items()), QStringList({"Welcome to Easter"}));
        const QVariantMap welcome = m_search->items()[0].toMap();
        QCOMPARE(welcome.value("serviceId").toString(), easter);
        QCOMPARE(welcome.value("serviceTitle").toString(), QStringLiteral("Easter Sunday"));
        QVERIFY(!welcome.value("itemId").toString().isEmpty());
        QCOMPARE(welcome.value("kind").toString(), QStringLiteral("header"));
        QCOMPARE(m_search->totals().value("services").toInt(), 1);
        QCOMPARE(m_search->totals().value("items").toInt(), 1);

        QVERIFY(m_services->renameService(christmas, "Easter Vigil"));
        QTRY_COMPARE(m_search->services().size(), 2);
        QVERIFY(m_services->addHeader(christmas, "Light the Easter fire"));
        QTRY_COMPARE(m_search->items().size(), 2);
    }

    // Media by file name, as the media pane lists it; a deleted asset drops out.
    void mediaIsFoundByName()
    {
        const QStringList ids = importImages({"Sunrise.png", "Café Bokeh.png"});
        m_search->setQuery("cafe");
        QTRY_COMPARE(m_search->media().size(), 1);
        const QVariantMap cafe = m_search->media()[0].toMap();
        QCOMPARE(cafe.value("id").toString(), ids[1]);
        QCOMPARE(cafe.value("name").toString(), QStringLiteral("Café Bokeh.png"));
        QCOMPARE(cafe.value("kind").toString(), QStringLiteral("image"));
        QVERIFY(cafe.value("thumbnail").toUrl().isLocalFile());
        QCOMPARE(m_search->totals().value("media").toInt(), 1);

        QVERIFY(m_media->removeAsset(ids[1]));
        QTRY_COMPARE(m_search->media().size(), 0);
    }

    // A library that won't open leaves nothing to find, and the search keeps working.
    void aLibraryThatWontOpenFindsNothing()
    {
        addSong("Holy", {{"Holy holy holy"}});
        QVERIFY(m_services->createService("Holy Week"));
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy"}));

        QFile blocker(m_dir.filePath("not-a-folder"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        QVERIFY(!m_songs->openLibrary(blocker.fileName() + "/library"));
        QTRY_VERIFY(m_search->songs().isEmpty());
        QVERIFY(m_search->services().isEmpty());
        QVERIFY(m_search->items().isEmpty());
        QCOMPARE(m_search->totals().value("songs").toInt(), 0);

        m_search->setQuery("holy week");
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QVERIFY(m_search->services().isEmpty());
    }

    // docs/benchmarks/2026-11-30-global-search.md: a 2000-song synthetic library, six groups
    // of three four-line slides each. The bounds are loose so a slow CI runner doesn't flake;
    // the log has the numbers.
    void searchingTwoThousandSongs()
    {
        const int songCount = 2000;
        QStringList vocabulary = {"grace", "glory", "holy", "lamb", "throne", "mercy", "river", "praise",
                                  "light", "king", "worthy", "name", "heart", "sing", "rise", "love",
                                  "forever", "faithful", "cross", "jesús", "señor", "alleluia", "my", "the",
                                  "of", "and", "you", "we", "your", "is", "in", "will"};
        QRandomGenerator random(160);
        auto line = [&] {
            QStringList words;
            for (int w = 0; w < 7; ++w)
                words << vocabulary[random.bounded(vocabulary.size())];
            words[0][0] = words[0][0].toUpper();
            return words.join(' ');
        };
        {
            SongStore store(*m_songs->library());
            SongStore::Batch batch(store);
            for (int i = 0; i < songCount; ++i) {
                QList<QStringList> groups;
                for (int g = 0; g < 6; ++g) {
                    QStringList slides;
                    for (int sl = 0; sl < 3; ++sl)
                        slides << QStringList{line(), line(), line(), line()}.join('\n');
                    groups << slides;
                }
                Song s = song(QStringLiteral("%1 %2 %3").arg(line().section(' ', 0, 2)).arg(i), groups);
                QVERIFY(store.save(s).ok);
            }
            QVERIFY(batch.commit().ok);
        }
        Song needle = song("Needle", {{"Somewhere in the haystack\nA line nobody else sings"}});
        QVERIFY(m_songs->saveSong(needle, Library::Transaction::Lock::Wait).ok);

        // How long the GUI thread is held at a time: the longest gap between ticks of a 1 ms
        // timer (logged; too noisy on a loaded runner to assert), and how often it ticked.
        QElapsedTimer sinceTick;
        qint64 longestGapMs = 0;
        int ticks = 0;
        QTimer ticker;
        ticker.setInterval(1);
        ticker.setTimerType(Qt::PreciseTimer);
        connect(&ticker, &QTimer::timeout, this, [&] {
            longestGapMs = std::max(longestGapMs, sinceTick.restart());
            ++ticks;
        });
        sinceTick.start();
        ticker.start();

        // From asking (without the typing pause) to results, building the cache if it must.
        // Cleared first, so results that happen to be the same still announce themselves.
        int ticksWhileSearching = 0;
        auto timed = [&](const QString &query) {
            m_search->setQuery({});
            m_search->setQuery(query);
            QSignalSpy results(m_search, &GlobalSearch::resultsChanged);
            QElapsedTimer timer;
            timer.start();
            ticks = 0;
            m_search->searchNow();
            if (results.isEmpty() && !results.wait(60'000))
                qFatal("the search never finished");
            const qint64 ms = timer.elapsed();
            ticksWhileSearching = ticks;
            // Lets the ticker see the gap a search that didn't return to the event loop made. Not
            // qWait, which sleeps between passes and so makes gaps of its own.
            QEventLoop settle;
            QTimer::singleShot(10, &settle, &QEventLoop::quit);
            settle.exec();
            return ms;
        };
        const qint64 firstMs = timed("nobody else");   // builds the cache
        const int ticksWhileBuilding = ticksWhileSearching;
        QCOMPARE(titles(m_search->songs()), QStringList({"Needle"}));
        const qint64 rareMs = timed("a line nobody");
        QCOMPARE(m_search->totals().value("songs").toInt(), 1);
        const qint64 commonMs = timed("grace");
        QCOMPARE(m_search->songs().size(), GlobalSearch::kGroupLimit);
        const int commonTotal = m_search->totals().value("songs").toInt();
        m_songs->songsWritten({needle.id});   // the songs changed: the next search rebuilds
        const qint64 rebuiltMs = timed("haystack");
        QCOMPARE(titles(m_search->songs()), QStringList({"Needle"}));

        qInfo().noquote() << QStringLiteral("%1 songs: first search (builds the cache) %2 ms, rare phrase %3 ms, "
                                            "common word %4 ms (%5 songs matched), after a change %6 ms; "
                                            "longest the GUI thread was held %7 ms; the timer ticked %8 times "
                                            "while the cache was built")
                                 .arg(songCount + 1).arg(firstMs).arg(rareMs).arg(commonMs).arg(commonTotal)
                                 .arg(rebuiltMs).arg(longestGapMs).arg(ticksWhileBuilding);
        QVERIFY2(rareMs < 1000 && commonMs < 1000, "a search over a built cache took over 1 s");
        // Built in one go, the timer would tick once or not at all: the build gives the event
        // loop a turn after every batch.
        QVERIFY2(ticksWhileBuilding >= 10, qPrintable(QString::number(ticksWhileBuilding)));
    }

private:
    // Imports solid-colour images by these names; their asset ids, in the same order.
    QStringList importImages(const QStringList &names)
    {
        QTemporaryDir in;
        for (int i = 0; i < names.size(); ++i) {
            QImage image(64, 36, QImage::Format_RGB32);
            image.fill(QColor::fromHsv(i * 40 % 360, 200, 200));
            if (!image.save(in.filePath(names[i])))
                qFatal("couldn't write a test image");
        }
        QSignalSpy finished(m_media, &MediaLibrary::importFinished);
        if (!m_media->importFiles({QUrl::fromLocalFile(in.path())}) || !finished.wait(10'000))
            qFatal("the import didn't finish");
        QStringList ids;
        for (const QString &name : names) {
            for (const QVariant &a : m_media->assets()) {
                if (a.toMap().value("name").toString() == name)
                    ids << a.toMap().value("id").toString();
            }
        }
        if (ids.size() != names.size())
            qFatal("an image wasn't imported");
        return ids;
    }

    QString addSong(const QString &title, const QList<QStringList> &groups)
    {
        Song s = song(title, groups);
        if (!m_songs->saveSong(s, Library::Transaction::Lock::Wait).ok)
            qFatal("couldn't save a test song");
        return s.id.toString(QUuid::WithoutBraces);
    }

    static QStringList titles(const QVariantList &results)
    {
        QStringList out;
        for (const QVariant &r : results)
            out << r.toMap().value("title").toString();
        return out;
    }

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
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    ServiceList *m_services = nullptr;
    MediaLibrary *m_media = nullptr;
    GlobalSearch *m_search = nullptr;
};

QTEST_MAIN(SearchTest)
#include "tst_search.moc"
