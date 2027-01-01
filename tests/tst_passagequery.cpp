#include "fakeapibible.h"
#include "testbibles.h"

#include "library/songlibrary.h"
#include "scripture/apibibles.h"
#include "scripture/biblelibrary.h"
#include "scripture/passagequery.h"
#include "scripture/translationstore.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

class FakeKey : public CredentialStore
{
public:
    FakeKey() : CredentialStore(QStringLiteral("fake")) {}
    std::optional<QByteArray> loadSecret(QString *) const override { return QByteArray("synthetic-key"); }
};

const QString kNxt = QStringLiteral("nxt-01");

QByteArray chapterPath(const QString &chapter)
{
    return QStringLiteral("/v1/bibles/%1/chapters/%2").arg(kNxt, chapter).toLatin1();
}

} // namespace

// A passage as the operator types it, with the translation picked for it (#637). The fixture has Psalms 1 and 2, and
// Acts 8 and 9.
class PassageQueryTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<SongLibrary> m_songs;
    std::unique_ptr<BibleLibrary> m_bibles;
    std::unique_ptr<PassageQuery> m_query;
    int m_libraries = 0;

    // Registers a translation that isn't bundled, as the Bibles page does.
    bool registerTranslation(const QString &abbrev, const QString &source, bool enabled)
    {
        BibleTranslation t;
        t.abbrev = abbrev;
        t.name = abbrev + QStringLiteral(" Bible");
        t.source = source;
        t.licenseBasis = QStringLiteral("quotation_limits");
        t.attributionShort = abbrev;
        t.enabled = enabled;
        const bool saved = TranslationStore(*m_songs->library()).save(t).ok;
        m_bibles->installedChanged(abbrev);   // reads the registry again
        return saved;
    }

    // Registers NXT, which comes from `server`, and connects the query to it.
    std::unique_ptr<ApiBibles> fetchFrom(const FakeApiBible &server, int pauseMs = 50, int slowMs = 60'000)
    {
        BibleTranslation t{{}, "NXT", "Next Test Bible", "api_bible", R"({"bibleId":"nxt-01"})", "api_terms", "NXT", "Notice", true};
        if (!TranslationStore(*m_songs->library()).save(t).ok)
            qFatal("not registered");
        m_bibles->registryChanged();
        auto api = std::make_unique<ApiBibles>(m_songs.get(), m_bibles.get(), nullptr,
                                               [](const QString &) { return std::make_shared<FakeKey>(); });
        api->setBaseUrl(server.url());
        m_query->setWaits(pauseMs, slowMs);
        m_query->setFetcher(api.get());
        return api;
    }

    QStringList listed() const
    {
        QStringList out;
        for (const QVariant &t : m_query->translations())
            out << t.toMap().value("abbrev").toString();
        return out;
    }

private slots:
    void init()
    {
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        QVERIFY(!writeTestBiblesFrom(path, QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"), {"BSB", "KJV", "WEB"}).isEmpty());
        m_songs = std::make_unique<SongLibrary>();
        m_bibles = std::make_unique<BibleLibrary>(m_songs.get(), path);
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QStringLiteral("library-%1").arg(m_libraries))));
        m_query = std::make_unique<PassageQuery>();
        m_query->setBibles(m_bibles.get());
    }

    void cleanup()
    {
        m_query.reset();
        m_bibles.reset();
        m_songs.reset();
    }

    // The registry's translations, with the church's default first and picked. The list leaves out a translation
    // that's turned off and includes one that's registered later.
    void offersTheEnabledTranslationsWithTheDefaultFirst()
    {
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
        QCOMPARE(listed(), QStringList({"KJV", "BSB", "WEB"}));

        QSignalSpy listChanged(m_query.get(), &PassageQuery::translationsChanged);
        QVERIFY(registerTranslation("NIV", "pasted", true));
        QVERIFY(registerTranslation("OLD", "pasted", false));
        QCOMPARE(listed(), QStringList({"KJV", "BSB", "WEB", "NIV"}));
        QCOMPARE(listChanged.size(), 1);
        m_query->setText("Acts 8:36");
        m_query->pick("WEB");
        QCOMPARE(listChanged.size(), 1);   // a pick keeps the chips that are there

        m_query->setText("");
        QVERIFY(m_bibles->setDefaultTranslation("WEB"));
        QCOMPARE(m_query->translation(), QStringLiteral("WEB"));
        QCOMPARE(listed().first(), QStringLiteral("WEB"));
    }

    // Correcting the reference keeps the pick, even while the text can't be read. An empty text clears it. The
    // church's default never changes.
    void aPickLastsUntilTheTextIsEmptied()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setText("Acts 8:");
        m_query->setText("Acts 8:37");
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        QCOMPARE(m_query->reference(), QStringLiteral("Acts 8:37"));
        QCOMPARE(m_bibles->defaultTranslation(), QStringLiteral("KJV"));

        m_query->setText("");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
        m_query->setText("Acts 8:36");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
        m_query->pick("NLT");   // not one of the church's
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
    }

    // Typing an abbreviation after the reference picks that translation. The added text leaves the abbreviation out.
    void aTypedTranslationIsPicked()
    {
        m_query->setText("acts 8:36 (bsb)");
        QVERIFY(m_query->ok());
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        QCOMPARE(m_query->reference(), QStringLiteral("Acts 8:36"));
        QCOMPARE(m_query->query(), QStringLiteral("acts 8:36"));

        m_query->setText("acts 8:36 NLT");
        QVERIFY(!m_query->ok());
        QVERIFY(!m_query->error().isEmpty());
    }

    // The later of a click and a typed abbreviation counts. Correcting the verse in "Acts 8:36 BSB" doesn't undo a
    // click made after the abbreviation was typed.
    void theLastOfAClickAndATypedTranslationCounts()
    {
        m_query->setText("Acts 8:36 BSB");
        m_query->pick("WEB");
        m_query->setText("Acts 8: BSB");
        m_query->setText("Acts 8:37 BSB");
        QCOMPARE(m_query->translation(), QStringLiteral("WEB"));
        m_query->setText("Acts 8:37 KJV");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
        m_query->setText("Acts 8:37");   // the typed one is taken back, so the click counts again
        QCOMPARE(m_query->translation(), QStringLiteral("WEB"));
    }

    // Cmd+T steps through all the translations and then starts again at the first.
    void theKeyStepsThroughTheTranslations()
    {
        m_query->setText("Acts 8:36");
        QStringList seen;
        for (int i = 0; i < 4; ++i) {
            m_query->pickNext();
            seen << m_query->translation();
        }
        QCOMPARE(seen, QStringList({"BSB", "WEB", "KJV", "BSB"}));
    }

    // Deleting a typed abbreviation undoes its pick. The pick is then the click made before it, or the default if
    // there was none.
    void deletingATypedTranslationTakesItBack()
    {
        m_query->setText("Acts 8:36 BSB");
        m_query->setText("Acts 8:36 B");
        m_query->setText("Acts 8:36");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
        m_query->setText("Acts 8:36 BSB");   // typed again, picked again
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // After Add or Show live, another reference starts from the default. The same reference keeps the pick, so the
    // operator can click Add or Show live again.
    void anotherReferenceAfterAnAddStartsFromTheDefault()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->setUsed(true);
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setText("acts 8:36 ");
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setText("Ps 1:1");   // typed over the whole text, so it was never empty
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));

        // The next lookup works like any other, so correcting its reference keeps the click.
        m_query->pick("WEB");
        m_query->setText("Ps 1:2");
        QCOMPARE(m_query->translation(), QStringLiteral("WEB"));

        m_query->setUsed(true);
        m_query->setText("Ps 2:1 BSB");   // an abbreviation in the new text still counts
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // Closing the search after Add or Show live clears the click, and the pick is then what the text says. Closing it
    // without either keeps the click, since the operator may come back to the same lookup.
    void closingAfterAnAddStartsOver()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setUsed(true);
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));

        m_query->setText("Acts 8:36 BSB");
        m_query->pick("WEB");
        m_query->setUsed(true);
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // An Add or Show live that was refused doesn't end the pick, even when an earlier one went through: the operator
    // tries the same lookup again.
    void aRefusalKeepsThePick()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->setUsed(true);
        m_query->setUsed(false);
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // Review: the pick that a refusal keeps belongs to that passage. The operator may give up on it, and type another
    // reference over it later.
    void aPickKeptAfterARefusalEndsWithAnotherReference()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->setUsed(false);
        m_query->setText("Acts 8:37");   // corrected while the search is open
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->closed();
        m_query->setText("acts 8:37 ");
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setText("Ps 1:1");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
    }

    // Review: a refusal doesn't undo an Add before it, so another reference still starts from the default.
    void aRefusalAfterAnAddStillEndsWithAnotherReference()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->setUsed(true);
        m_query->setUsed(false);
        m_query->setText("Ps 1:1");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
    }

    // A dialog that opens starts from the default, also when the pick was made with nothing typed.
    void startingOverEndsAPickMadeBeforeTyping()
    {
        m_query->pick("BSB");
        m_query->startOver();
        m_query->setText("Acts 8:36");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
    }

    // Turning off the picked translation changes the pick to the default.
    void aTranslationTurnedOffIsNoLongerPicked()
    {
        QVERIFY(registerTranslation("NIV", "pasted", true));
        m_query->setText("Acts 8:36");
        m_query->pick("NIV");
        QCOMPARE(m_query->translation(), QStringLiteral("NIV"));
        BibleTranslation niv = *findTranslation(m_bibles->registered(), "NIV");
        niv.enabled = false;
        QVERIFY(TranslationStore(*m_songs->library()).save(niv).ok);
        m_bibles->installedChanged("NIV");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
    }

    // When the picked translation can't show the passage, the message to the operator names that translation.
    void saysWhenTheTranslationLacksThePassage()
    {
        m_query->setText("Acts 8:36");
        QCOMPARE(m_query->problem(), QString());
        m_query->setText("Acts 10:1");
        m_query->pick("BSB");
        QVERIFY2(m_query->problem().contains("BSB"), qPrintable(m_query->problem()));
        m_query->pick("WEB");
        QVERIFY2(m_query->problem().contains("WEB"), qPrintable(m_query->problem()));
        m_query->setText("Acts 10:");   // can't be read: `error` says why
        QCOMPARE(m_query->problem(), QString());
    }

    // #208: "Psalm 1", "Psalm 11" and "Psalm 119" are three chapters, and a church has a monthly limit.
    void asksForATypedPassageOnceTheTypingPauses()
    {
        FakeApiBible server;
        server.on(chapterPath("PSA.119"), {200, FakeApiBible::chapter("PSA", 119, {"One.", "Two."}), {}, true});
        const auto api = fetchFrom(server, 200);
        QVERIFY(m_bibles->setDefaultTranslation("NXT"));
        for (const char *text : {"Psalm", "Psalm 1", "Psalm 11", "Psalm 119", "Psalm 119:2"})
            m_query->setText(text);
        QVERIFY(m_query->getting());
        QCOMPARE(m_query->progress(), QStringLiteral("Getting Psalm 119:2 (NXT)…"));
        QCOMPARE(m_query->problem(), QString());
        QTRY_COMPARE(server.requests.size(), 1);
        server.release();
        QTRY_VERIFY(!m_query->getting());
        QCOMPARE(m_query->problem(), QString());
        QCOMPARE(m_query->progress(), QString());
        QCOMPARE(server.paths(), QList<QByteArray>{chapterPath("PSA.119")});

        m_query->setText("Ruth 1-4");   // a whole book is never fetched for being typed
        QVERIFY(!m_query->getting());
        QVERIFY(!m_query->problem().isEmpty());
        QTest::qWait(300);
        QCOMPARE(server.requests.size(), 1);
    }

    void asksAtOnceForAClickedTranslation()
    {
        FakeApiBible server;
        server.on(chapterPath("PSA.1"), {200, FakeApiBible::chapter("PSA", 1, {"One."})});
        const auto api = fetchFrom(server, 60'000);
        m_query->setText("Psalm 1");
        QVERIFY(!m_query->getting());   // the KJV is here
        m_query->pick("NXT");
        QVERIFY(m_query->getting());
        QTRY_VERIFY(!m_query->getting());
        QCOMPARE(m_query->problem(), QString());
        QCOMPARE(m_query->translation(), QStringLiteral("NXT"));
    }

    void offersAnotherTranslationWhenTheAnswerIsSlow()
    {
        FakeApiBible server;
        server.on(chapterPath("PSA.1"), {200, FakeApiBible::chapter("PSA", 1, {"One."}), {}, true});
        const auto api = fetchFrom(server, 10, 300);
        QVERIFY(m_bibles->setDefaultTranslation("NXT"));
        m_query->setText("Psalm 1");
        QCOMPARE(m_query->instead(), QString());
        QTRY_COMPARE(m_query->instead(), QStringLiteral("BSB"));   // the default is the one that's missing
        QVERIFY(m_query->getting());
        QCOMPARE(m_query->progress(), QStringLiteral("API.Bible hasn't answered yet. Getting Psalm 1 (NXT)…"));
        m_query->pick(m_query->instead());
        QVERIFY(!m_query->getting());
        QCOMPARE(m_query->instead(), QString());
        QCOMPARE(m_query->problem(), QString());
        m_query->pick("NXT");
        QCOMPARE(m_query->instead(), QString());   // the time starts again
        server.release();
        QTRY_VERIFY(!m_query->getting());
    }

    void saysAtOnceWhatIsWrong()
    {
        FakeApiBible server;
        server.on(chapterPath("PSA.1"), {503, "{}"});
        server.on(chapterPath("PSA.2"), {200, FakeApiBible::chapter("PSA", 2, {"One."})});
        const auto api = fetchFrom(server, 10);
        m_query->setText("Psalm 1 NXT");
        QTRY_COMPARE(m_query->problem(), QStringLiteral("API.Bible answered with an error (HTTP 503)."));
        QVERIFY(!m_query->getting());
        QCOMPARE(m_query->instead(), QStringLiteral("KJV"));
        QTest::qWait(100);
        QCOMPARE(server.requests.size(), 1);   // ApiBibles tries this one again later
        api->want("NXT", parseReference("Psalm 1").ranges);   // as a retry does
        QVERIFY(m_query->getting());
        QCOMPARE(m_query->instead(), QStringLiteral("KJV"));   // it isn't gone under the pointer
        QTRY_VERIFY(!m_query->getting());
        m_query->setText("Psalm 2 NXT");       // but another passage doesn't wait for that
        QTRY_VERIFY(!m_query->getting() && m_query->problem().isEmpty());

        server.on(chapterPath("ACT.8"), {401, "{}"});
        m_query->setText("Acts 8 NXT");
        QTRY_COMPARE(m_query->problem(), QStringLiteral("API.Bible rejected the key. Check it in Settings > Bibles."));
        const qsizetype asked = server.requests.size();
        m_query->setText("Acts 9 NXT");
        QCOMPARE(m_query->instead(), QStringLiteral("KJV"));
        QTest::qWait(100);
        QCOMPARE(server.requests.size(), asked);
        server.on(chapterPath("ACT.9"), {200, FakeApiBible::chapter("ACT", 9, {"One."})});
        api->keyChanged(false);
        QTRY_VERIFY(!m_query->getting() && m_query->problem().isEmpty());
    }
};

QTEST_MAIN(PassageQueryTest)
#include "tst_passagequery.moc"
