#include "library/globalsearch.h"
#include "library/medialibrary.h"
#include "library/searchtext.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/bundledsource.h"
#include "scripture/reference.h"
#include "scripture/usfx.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "testbibles.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QRandomGenerator>
#include <QTimer>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <algorithm>
#include <memory>

#include "otherprogram.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

namespace {

// Synthetic verses (not any real translation's wording), so a test sees which one it searched.
UsfxImport syntheticBible(const QString &johnText)
{
    UsfxImport b;
    b.verses = {
        UsfxVerse{QStringLiteral("JHN"), 3, 16, 16, true, johnText, johnText},
        UsfxVerse{QStringLiteral("ACT"), 9, 1, 2, true, QStringLiteral("Two verses merged, as one breathed."), {}},
    };
    // More verses with "evening" than one group shows.
    for (int v = 1; v <= GlobalSearch::kGroupLimit + 10; ++v)
        b.verses << UsfxVerse{QStringLiteral("GEN"), 2, v, v, false, QStringLiteral("And it was evening."), {}};
    // After them in Bible order: "evening" finds these too, "evening " (a finished word) doesn't.
    for (int v = 1; v <= 5; ++v)
        b.verses << UsfxVerse{QStringLiteral("GEN"), 3, v, v, false, QStringLiteral("Many evenings."), {}};
    return b;
}

} // namespace

// Global search (#160, #183): one search over the libraries, songs (titles and lyrics) and
// media, with fuzzy matching.
class SearchTest : public QObject
{
    Q_OBJECT

private slots:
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
        // Longer than any title: a pasted lyric line, found through the lyrics instead, and
        // never scored letter by letter on the GUI thread.
        QTest::newRow("longer than a title") << "Amazing Grace" << QStringLiteral("amazing grace ").repeated(5) << false;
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
        QTest::newRow("a typo over spread letters") << "graet" << "How Great Thou Art" << "Grace Eternal";
        QTest::newRow("a typo of a whole word") << "graet" << "How Great Thou Art" << "Grace That Is Greater";
        QTest::newRow("a typo over letters in a row") << "neddle" << "Needle" << "Needed Love";
        QTest::newRow("a typo after the first letter") << "neddle" << "Needle" << "Meddle";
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

    // #504: search covers a slide's own text for an added box as part of that slide, and the
    // snippet shows it after the slide's lyric.
    void aSlidesBoxTextFindsItsSong()
    {
        Song s = song("Communion Hymn", {{"Bread of heaven", "Feed me now"}});
        s.groups[0].fitSlideOverrides();
        overrides::setRegionText(s.groups[0].slideOverrides[1], "label", "Take and eat\nRemember");
        QVERIFY(m_songs->saveSong(s, Library::Transaction::Lock::Wait).ok);
        addSong("Other", {{"Take and"}});

        m_search->setQuery("take and eat");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Communion Hymn"}));
        QCOMPARE(m_search->songs()[0].toMap().value("snippet").toString(),
                 QStringLiteral("Feed me now / Take and eat / Remember"));
    }

    // Box text saved with the slide overrides alone, as Edit mode saves it, reaches search too:
    // new text is found, and text taken back is no longer found.
    void boxTextSavedWithTheOverridesIsSearchedAfresh()
    {
        Song s = song("Communion Hymn", {{"Bread of heaven", "Feed me now"}});
        QVERIFY(m_songs->saveSong(s, Library::Transaction::Lock::Wait).ok);
        m_search->setQuery("bread of heaven");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Communion Hymn"}));   // the cache is built
        m_search->setQuery("take and eat");
        QTRY_VERIFY(m_search->songs().isEmpty());

        s.groups[0].fitSlideOverrides();
        overrides::setRegionText(s.groups[0].slideOverrides[1], "label", "Take and eat");
        QVERIFY(m_songs->saveSlideOverrides(s, Library::Transaction::Lock::Wait).ok);
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Communion Hymn"}));

        overrides::resetRegionText(s.groups[0].slideOverrides[1], "label");
        QVERIFY(m_songs->saveSlideOverrides(s, Library::Transaction::Lock::Wait).ok);
        QTRY_VERIFY(m_search->songs().isEmpty());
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
        QTest::newRow("a typo in a title that's in a longer one") << "amazimg" << "Amazing Grace";
        QTest::newRow("a wrong letter, not one in a row") << "neddle" << "Needle";
    }

    void fuzzyAndMistypedQueriesFindTheSongMeantFirst()
    {
        QFETCH(QString, query);
        QFETCH(QString, first);
        for (const char *title : {"Amazing Love", "Grace Alone", "A Mighty Fortress", "Amazing Grace", "How Great Is Our God",
                                  "How Great Thou Art", "Great Are You Lord", "Mighty to Save", "God of Wonders",
                                  "Grace Eternal", "Grace That Is Greater", "Graves Into Gardens",
                                  "Amazing Grace (My Chains Are Gone)", "Needed Love", "Meddle", "Needle"})
            addSong(title, {{"Sing to the Lord"}});
        m_search->setQuery(query);
        QTRY_VERIFY(!m_search->songs().isEmpty());
        QCOMPARE(titles(m_search->songs()).first(), first);
    }

    // One typo away from a title's word beats a title that only has the letters in order:
    // the three "great" titles tie, by title, ahead of Grace Eternal and the like.
    void aTypoOfAWordComesBeforeLettersInOrder()
    {
        for (const char *title : {"Grace Eternal", "Grace That Is Greater", "Graves Into Gardens", "How Great Thou Art",
                                  "Great Are You Lord", "How Great Is Our God"})
            addSong(title, {{"Sing to the Lord"}});
        m_search->setQuery("graet");
        QTRY_COMPARE(titles(m_search->songs()).mid(0, 4),
                     QStringList({"Great Are You Lord", "How Great Is Our God", "How Great Thou Art", "Grace That Is Greater"}));
    }

    // Songs whose titles have every word of the query come first, then songs with it as a
    // phrase in their lyrics, then titles that only match fuzzily; each best first.
    void lyricMatchesRankBetweenTitlesWithTheWordsAndFuzzyTitles_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QStringList>("order");
        QTest::newRow("scattered letters") << "holy" << QStringList({"Holy Forever", "We Fall Down", "How Lovely Is Your Dwelling"});
        QTest::newRow("a word split in two") << "forever" << QStringList({"Holy Forever", "Ten Thousand Reasons", "For Ever"});
        QTest::newRow("words inside words") << "me om" << QStringList({"Sublime Homes", "Wonderful Merciful Savior"});
    }

    void lyricMatchesRankBetweenTitlesWithTheWordsAndFuzzyTitles()
    {
        QFETCH(QString, query);
        QFETCH(QStringList, order);
        addSong("How Lovely Is Your Dwelling", {{"Sing"}});
        addSong("We Fall Down", {{"And cry holy, holy, holy"}});
        addSong("Holy Forever", {{"Sing"}});
        addSong("For Ever", {{"Sing"}});
        addSong("Ten Thousand Reasons", {{"Forever and ever"}});
        addSong("Sublime Homes", {{"Sing"}});
        addSong("Wonderful Merciful Savior", {{"Come, Omega, come"}});
        m_search->setQuery(query);
        QTRY_COMPARE(titles(m_search->songs()), order);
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
        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        m_songs->setSearch("h");
        m_songs->setSearch("ho");
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QCOMPARE(changed.count(), 0);

        addSong("Holy Spirit", {{"Holy Spirit you are welcome here"}});   // still follows real changes
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever", "Holy Spirit"}));
        QCOMPARE(changed.count(), 1);
    }

    // Issue #409. The library's song count counts all songs, or only the songs the sidebar's
    // filter shows.
    void theSongCountFollowsTheLibraryAndTheFilter()
    {
        QCOMPARE(m_songs->countText(), QStringLiteral("0 songs"));
        addSong("Song 1", {{"Sing to the Lord"}});
        QCOMPARE(m_songs->countText(), QStringLiteral("1 song"));
        addSong("Song 2", {{"Sing to the Lord"}});
        addSong("Song 3", {{"Sing to the Lord"}});
        QCOMPARE(m_songs->countText(), QStringLiteral("3 songs"));
        m_songs->setSearch("2");
        QCOMPARE(m_songs->countText(), QStringLiteral("1 of 3 songs"));
        m_songs->setSearch("hymn");
        QCOMPARE(m_songs->countText(), QStringLiteral("0 of 3 songs"));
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
        OtherProgram other(m_songs->folder());
        QSqlQuery q(other.database());
        QVERIFY(q.exec("ALTER TABLE song_group RENAME TO song_group_away"));

        m_search->setQuery("holy");
        m_search->searchNow();
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QVERIFY(m_search->songs().isEmpty());

        QVERIFY(q.exec("ALTER TABLE song_group_away RENAME TO song_group"));
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy Forever"}));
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

    // Only the libraries are searched (#183): a service and an item with the word in their
    // titles aren't found, and there are no totals for them.
    void servicesAndTheirItemsAreNotSearched()
    {
        addSong("Easter Song", {{"Hear the bells ringing"}});
        QVERIFY(m_services->createService("Easter Sunday"));
        QVERIFY(m_services->addHeader(m_services->openId(), "Welcome to Easter"));

        m_search->setQuery("easter");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Easter Song"}));
        QCOMPARE(m_search->totals().keys(), QStringList({"bible", "media", "songs", "verses"}));
    }

    // #206: a query that reads as a reference offers that reading, in the church's default
    // translation, ahead of the other groups. A book name alone doesn't: "John" may be a song.
    void aReferenceOffersAReading_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("reference");
        QTest::newRow("verses") << "Rom 8:28-39" << "Romans 8:28–39";
        QTest::newRow("a chapter") << "psalm 23" << "Psalm 23";
        QTest::newRow("a numbered book") << "1 cor 13:4-7" << "1 Corinthians 13:4–7";
        QTest::newRow("a book alone") << "John" << "";
        QTest::newRow("a numbered book alone") << "1 John" << "";
        QTest::newRow("could be two books") << "Ju 3" << "";
        QTest::newRow("a song") << "Amazing Grace" << "";
    }

    void aReferenceOffersAReading()
    {
        QFETCH(QString, query);
        QFETCH(QString, reference);
        m_search->setQuery(query);
        m_search->searchNow();
        QTRY_COMPARE(m_search->totals().value("bible").toInt(), reference.isEmpty() ? 0 : 1);
        if (reference.isEmpty()) {
            QVERIFY(m_search->bible().isEmpty());
            return;
        }
        const QVariantMap row = m_search->bible().value(0).toMap();
        QCOMPARE(row.value("reference").toString(), reference);
        QCOMPARE(row.value("query").toString(), query);   // added as written
        QCOMPARE(m_search->passage()->translation(), QStringLiteral("KJV"));
        QCOMPARE(m_search->passage()->query(), query);
    }

    // #637: a translation after only a book name is still a song search, because the text may be a song title. So is a
    // translation after anything else that isn't a reference.
    void aTranslationAfterNoChapterStaysASongSearch()
    {
        QVERIFY(useBibles());
        for (const char *query : {"John WEB", "Jude WEB", "Charlotte's WEB"}) {
            m_search->setQuery(QString::fromLatin1(query));
            m_search->searchNow();
            QVERIFY2(m_search->bible().isEmpty(), query);
        }
        m_search->setQuery(QStringLiteral("Jude 3 WEB"));
        m_search->searchNow();
        QCOMPARE(m_search->bible().value(0).toMap().value("query").toString(), QStringLiteral("Jude 3"));
    }

    // #637: a pick applies only to the passage. The verse search still uses the church's default. Clearing the search
    // clears the pick.
    void aPickLeavesTheVersesInTheDefaultTranslation()
    {
        BibleLibrary *bibles = useBibles();
        QVERIFY(bibles);
        m_search->setQuery(QStringLiteral("John 3:16"));
        m_search->searchNow();
        m_search->passage()->pick(QStringLiteral("WEB"));
        QCOMPARE(m_search->passage()->translation(), QStringLiteral("WEB"));

        m_search->setQuery(QStringLiteral("so loved"));
        m_search->searchNow();
        QCOMPARE(m_search->verses().value(0).toMap().value("translation").toString(), QStringLiteral("KJV"));
        QCOMPARE(m_search->verses().value(0).toMap().value("snippet").toString(), kKjvJohn);
        QCOMPARE(bibles->defaultTranslation(), QStringLiteral("KJV"));

        m_search->setQuery({});
        QCOMPARE(m_search->passage()->translation(), QStringLiteral("KJV"));
    }

    // #239: a Verses group finds verses by their words in the church's default translation,
    // each a reading to add: the reference, the translation and the verse as its snippet.
    void aPhraseFindsItsVerse()
    {
        QVERIFY(useBibles());
        m_search->setQuery(QStringLiteral("so loved the world"));
        QTRY_COMPARE(m_search->totals().value("verses").toInt(), 1);
        QCOMPARE(m_search->verses().size(), 1);
        const QVariantMap row = m_search->verses().value(0).toMap();
        QCOMPARE(row.value("reference").toString(), QStringLiteral("John 3:16"));
        QCOMPARE(row.value("query").toString(), QStringLiteral("John 3:16"));
        QCOMPARE(row.value("translation").toString(), QStringLiteral("KJV"));
        QCOMPARE(row.value("snippet").toString(), kKjvJohn);
    }

    // #208: this Mac has only the NXT chapters that readings name, so a search would find nothing and not say why.
    void versesComeFromTheFallbackWhileTheDefaultIsFromApiBible()
    {
        QVERIFY(useBibles());
        m_search->setQuery(QStringLiteral("so loved the world"));
        QTRY_COMPARE(m_search->verses().size(), 1);
        QCOMPARE(m_search->versesInstead(), QString());
        BibleTranslation t{{}, "NXT", "Next Test Bible", "api_bible", R"({"bibleId":"nxt-01"})", "api_terms", "NXT", "Notice", true};
        QVERIFY(TranslationStore(*m_songs->library()).save(t).ok);
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        bibles->registryChanged();
        QVERIFY(bibles->setDefaultTranslation("NXT"));
        m_search->setQuery(QStringLiteral("breathed"));
        QTRY_COMPARE(m_search->versesInstead(), bibles->fallbackTranslation());
        QCOMPARE(m_search->verses().value(0).toMap().value("translation").toString(), bibles->fallbackTranslation());
    }

    // A merged verse shows as its range, and adds as the same verses.
    void aMergedVerseIsItsRange()
    {
        QVERIFY(useBibles());
        m_search->setQuery(QStringLiteral("one breathed"));
        QTRY_COMPARE(m_search->verses().size(), 1);
        const QVariantMap row = m_search->verses().value(0).toMap();
        QCOMPARE(row.value("reference").toString(), QStringLiteral("Acts 9:1–2"));
        QVERIFY(sameVerses(row.value("query").toString(), QStringLiteral("Acts 9:1-2")));
    }

    // Under three letters matches too much to mean anything (#238's benchmark: "l" alone is
    // 14,558 verses), so verses wait for the third.
    void versesWaitForTheThirdLetter_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<int>("found");
        QTest::newRow("two letters") << "lo" << 0;
        QTest::newRow("two letters and a space") << "so " << 0;
        QTest::newRow("three letters") << "lov" << 1;
    }

    void versesWaitForTheThirdLetter()
    {
        QFETCH(QString, query);
        QFETCH(int, found);
        QVERIFY(useBibles());
        m_search->setQuery(query);
        m_search->searchNow();
        QTRY_VERIFY(m_search->totals().contains("verses"));
        QCOMPARE(m_search->totals().value("verses").toInt(), found);
        QCOMPARE(m_search->verses().size(), found);
    }

    // A reference still offers its reading with the Bibles there to search.
    void aReferenceStillOffersItsReading()
    {
        QVERIFY(useBibles());
        m_search->setQuery(QStringLiteral("John 3:16"));
        m_search->searchNow();
        QTRY_COMPARE(m_search->bible().size(), 1);
    }

    // At most kGroupLimit rows, with how many matched in the total.
    void versesAreCappedWithTheirTotal()
    {
        QVERIFY(useBibles());
        m_search->setQuery(QStringLiteral("evening"));
        QTRY_COMPARE(m_search->totals().value("verses").toInt(), GlobalSearch::kGroupLimit + 15);
        QCOMPARE(m_search->verses().size(), GlobalSearch::kGroupLimit);
    }

    // A song saved while a query waits in the field runs the search again, but not the verse
    // find, which holds the GUI thread and can't have changed. Here the find would fail: the
    // index is gone.
    void aSongChangeDoesNotFindVersesAgain()
    {
        BibleLibrary *bibles = useBibles();
        QVERIFY(bibles);
        m_search->setQuery(QStringLiteral("so loved"));
        QTRY_COMPARE(m_search->totals().value("verses").toInt(), 1);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("old"));
            db.setDatabaseName(bibles->biblesPath());
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec(QStringLiteral("DROP TABLE verse_text")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("old"));
        QTest::failOnWarning(QRegularExpression(QStringLiteral("couldn't search")));

        addSong("So Loved", {{"A line"}});
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"So Loved"}));
        QCOMPARE(m_search->totals().value("verses").toInt(), 1);
    }

    // A finished last word ("evening ") finds fewer verses than the same word being typed. The
    // first fifty are the same, so only the new total tells the panel, and it does so while
    // the song cache is still being rebuilt.
    void aFinishedWordChangesTheVerseTotal()
    {
        QVERIFY(useBibles());
        m_search->setQuery(QStringLiteral("evening"));
        QTRY_COMPARE(m_search->totals().value("verses").toInt(), GlobalSearch::kGroupLimit + 15);
        QTRY_VERIFY(m_search->totals().contains("songs"));   // the song cache is built
        const QVariantList first = m_search->verses();

        addSong("Holy Forever", {{"Holy forever"}});   // the cache is out of date again
        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        m_search->setQuery(QStringLiteral("evening "));
        m_search->searchNow();
        QCOMPARE(m_search->totals().value("verses").toInt(), GlobalSearch::kGroupLimit + 10);
        QCOMPARE(m_search->verses(), first);
        QCOMPARE(changed.count(), 1);   // from this search, before the rebuild runs
    }

    // While the song cache rebuilds, the library totals going alone aren't news: the run after
    // the rebuild brings them back.
    void libraryTotalsAloneWaitForTheRebuild()
    {
        m_search->setQuery(QStringLiteral("zq"));   // under three letters: no verses either
        QTRY_VERIFY(m_search->totals().contains("songs"));   // the song cache is built
        QCOMPARE(m_search->totals().value("songs").toInt(), 0);

        addSong("Holy Forever", {{"Holy forever"}});   // the cache is out of date again
        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        m_search->setQuery(QStringLiteral("zx"));
        m_search->searchNow();
        QVERIFY(!m_search->totals().contains("songs"));   // another query's totals went
        QCOMPARE(changed.count(), 0);
        QTRY_VERIFY(m_search->totals().contains("songs"));
        QCOMPARE(changed.count(), 1);
    }

    // Only the default translation is searched, and a new default is searched at once.
    void theDefaultTranslationIsSearched()
    {
        BibleLibrary *bibles = useBibles();
        QVERIFY(bibles);
        m_search->setQuery(QStringLiteral("so loved"));
        QTRY_COMPARE(m_search->verses().size(), 1);
        QCOMPARE(m_search->totals().value("verses").toInt(), 1);   // not WEB's John 3:16 as well
        QTRY_VERIFY(m_search->totals().contains("songs"));   // the song cache's run is done
        // The same count and reference: only the change in the verse itself tells the panel.
        QSignalSpy changed(m_search, &GlobalSearch::resultsChanged);
        QVERIFY(bibles->setDefaultTranslation(QStringLiteral("WEB")));
        QTRY_VERIFY(changed.count() > 0);
        QTRY_COMPARE(m_search->verses().value(0).toMap().value("snippet").toString(), kWebJohn);
        QCOMPARE(m_search->verses().value(0).toMap().value("translation").toString(), QStringLiteral("WEB"));
    }

    // Bibles without the search index (an older build's) find no verses and say so once, not
    // again each time a Bibles setting changes.
    void bibleWithoutAnIndexWarnsOnce()
    {
        BibleLibrary *bibles = useBibles();
        QVERIFY(bibles);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("old"));
            db.setDatabaseName(bibles->biblesPath());
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec(QStringLiteral("DROP TABLE verse_text")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("old"));

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("can't search the Bibles in")));
        m_search->setQuery(QStringLiteral("so loved"));
        m_search->searchNow();
        QCOMPARE(m_search->totals().value("verses").toInt(), 0);
        QTest::failOnWarning(QRegularExpression(QStringLiteral("can't search")));
        QVERIFY(bibles->setDefaultTranslation(QStringLiteral("WEB")));
        m_search->searchNow();
        QCOMPARE(m_search->totals().value("verses").toInt(), 0);
    }

    // Media by file name, as the media pane lists it, fuzzily and best first; a deleted
    // asset drops out.
    void mediaIsFoundByName()
    {
        const QStringList ids = importImages({"Sunrise.png", "Café Bokeh.png", "Sunset Clouds.png"});
        m_search->setQuery("snst");
        QTRY_COMPARE(m_search->media().size(), 1);
        QCOMPARE(m_search->media()[0].toMap().value("name").toString(), QStringLiteral("Sunset Clouds.png"));
        m_search->setQuery("sunse");
        QTRY_COMPARE(m_search->media().size(), 2);
        QCOMPARE(m_search->media()[0].toMap().value("name").toString(), QStringLiteral("Sunset Clouds.png"));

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
        m_search->setQuery("holy");
        QTRY_COMPARE(titles(m_search->songs()), QStringList({"Holy"}));

        QFile blocker(m_dir.filePath("not-a-folder"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        QVERIFY(!m_songs->openLibrary(blocker.fileName() + "/library"));
        QTRY_VERIFY(m_search->songs().isEmpty());
        QCOMPARE(m_search->totals().value("songs").toInt(), 0);

        m_search->setQuery("holy holy");
        QTest::qWait(GlobalSearch::kDebounceMs * 3);
        QVERIFY(m_search->songs().isEmpty());
    }

    // docs/benchmarks/2026-11-30-global-search.md: a 2000-song synthetic library, six groups
    // of three four-line slides each. The log has the numbers.
    void searchingTwoThousandSongs()
    {
        const int songCount = 2000;
        QStringList vocabulary = {"grace", "glory", "holy", "lamb", "throne", "mercy", "river", "praise",
                                  "light", "king", "worthy", "name", "heart", "sing", "rise", "love",
                                  "forever", "faithful", "cross", "jesús", "señor", "alleluia", "my", "the",
                                  "of", "and", "you", "we", "your", "is", "in", "will"};
        QRandomGenerator random(160);
        QStringList lyrics;   // every slide, for the baseline the searches are timed against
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
                    lyrics << slides;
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

        // The baseline folds every slide's lyrics, which is the work the cache saves on each search
        // (#298). Both loops run over the same 5.4 million characters in memory, so load and asan
        // stretch both. The loops also run long enough that timer and scheduling noise don't matter.
        auto foldingMs = [&] {
            QElapsedTimer timer;
            timer.start();
            {
                QStringList keys;
                keys.reserve(lyrics.size());
                for (const QString &slide : std::as_const(lyrics))
                    keys << searchKey(slide);
            }
            const qint64 ms = timer.elapsed();
            sinceTick.restart();   // the test held the GUI thread here, not a search
            return ms;
        };
        // Three rounds, each folding once and then running each search once. The check compares
        // each search with the fold in the same round and takes the median round, so a change in
        // load between rounds doesn't count, and neither does one preempted sample.
        QList<qint64> foldMs, rareMs, commonMs, scatteredMs, typoMs, longMs;
        int commonTotal = 0, scatteredTotal = 0;
        for (int round = 0; round < 3; ++round) {
            foldMs << foldingMs();
            rareMs << timed("a line nobody");
            QCOMPARE(m_search->totals().value("songs").toInt(), 1);
            commonMs << timed("grace");
            QCOMPARE(m_search->songs().size(), GlobalSearch::kGroupLimit);
            commonTotal = m_search->totals().value("songs").toInt();
            scatteredMs << timed("hlylmb");   // letters spread through many titles
            scatteredTotal = m_search->totals().value("songs").toInt();
            typoMs << timed("neddle");
            QCOMPARE(titles(m_search->songs()).value(0), QStringLiteral("Needle"));
            longMs << timed("worthy is the lamb who was slain");
        }
        auto listOf = [](const QList<qint64> &ms) {
            QStringList out;
            for (const qint64 m : ms)
                out << QString::number(m);
            return out.join(QStringLiteral(", "));
        };
        auto median = [](QList<qint64> ms) {
            std::sort(ms.begin(), ms.end());
            return ms[ms.size() / 2];
        };
        // A search's time as a share of the fold in the same round, the median of the rounds.
        auto shareOfFold = [&](const QList<qint64> &searchMs) {
            QList<double> shares;
            for (qsizetype round = 0; round < searchMs.size(); ++round)
                shares << double(searchMs[round]) / std::max<qint64>(foldMs[round], 1);
            std::sort(shares.begin(), shares.end());
            return shares[shares.size() / 2];
        };
        m_songs->songsWritten({needle.id});   // the songs changed: the next search rebuilds
        const qint64 rebuiltMs = timed("haystack");
        QCOMPARE(titles(m_search->songs()), QStringList({"Needle"}));

        qInfo().noquote() << QStringLiteral("%1 songs: first search (builds the cache) %2 ms; over the built cache, "
                                            "medians of three rounds: rare phrase %3 ms, common word %4 ms "
                                            "(%5 songs matched), scattered letters %6 ms (%7 matched), a typo %8 ms, "
                                            "a long query %9 ms; after a change %10 ms; "
                                            "longest the GUI thread was held %11 ms; the timer ticked %12 times "
                                            "while the cache was built; folding the lyrics took %13 ms, the median")
                                 .arg(songCount + 1).arg(firstMs).arg(median(rareMs)).arg(median(commonMs))
                                 .arg(commonTotal).arg(median(scatteredMs)).arg(scatteredTotal).arg(median(typoMs))
                                 .arg(median(longMs)).arg(rebuiltMs).arg(longestGapMs).arg(ticksWhileBuilding)
                                 .arg(median(foldMs));
        // A search over the built cache takes a tenth to a seventh as long as folding the lyrics,
        // in debug and asan, loaded or not. Requiring under half catches a search that folds the
        // lyrics again, or the slowest query getting about four times slower.
        for (const QList<qint64> &ms : {rareMs, commonMs, scatteredMs, typoMs, longMs}) {
            const double share = shareOfFold(ms);
            QVERIFY2(share < 0.5, qPrintable(QStringLiteral("a search took %1 of the fold's time (median of the rounds); "
                                                            "search %2 ms, folding the lyrics %3 ms")
                                                 .arg(share, 0, 'f', 2).arg(listOf(ms), listOf(foldMs))));
        }
        // Built in one go, the timer would tick once or not at all: the build gives the event
        // loop a turn after every batch.
        QVERIFY2(ticksWhileBuilding >= 10, qPrintable(QString::number(ticksWhileBuilding)));
    }

private:
    static inline const QString kKjvJohn = QStringLiteral("For the maker so loved the world that he gave.");
    static inline const QString kWebJohn = QStringLiteral("For the maker so loved the world, he gave.");

    // KJV and WEB in a bibles.sqlite of their own, registered in the open library; null if
    // it couldn't be written.
    BibleLibrary *useBibles()
    {
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(m_libraries));
        const bool written =
            writeTestBibles(path, {{QStringLiteral("KJV"), syntheticBible(kKjvJohn)}, {QStringLiteral("WEB"), syntheticBible(kWebJohn)}})
                .isEmpty();
        auto *bibles = m_engine->singletonInstance<BibleLibrary *>("Visualis.Ui", "BibleLibrary");
        if (!written || !bibles)
            return nullptr;
        bibles->setBiblesPath(path);
        return bibles;
    }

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
