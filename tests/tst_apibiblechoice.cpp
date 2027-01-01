#include "library/library.h"
#include "scripture/apibiblechoice.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

// #208: choosing translations from API.Bible. The names and notices are made up, except where a test says so.
class ApiBibleChoiceTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    const ApiBible m_bible{"id-01", "NXT", "Next Test Bible", "Next Test Bible, Copyright 2020 Test Press. All rights reserved."};

    QList<BibleTranslation> all() const { return TranslationStore(*m_library).list(); }
    BibleTranslation registered(const QString &abbrev) const { return findTranslation(all(), abbrev).value_or(BibleTranslation{}); }
    void add(const QString &abbrev, const QString &source)
    {
        BibleTranslation t{{}, abbrev, abbrev + " Bible", source, "{}", "quotation_limits", abbrev, {}, true};
        const TranslationStore::Result r = TranslationStore(*m_library).save(t);
        QVERIFY2(r.ok, qPrintable(r.error));
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        Library::OpenResult opened = Library::open(m_dir->filePath("library"));
        QVERIFY2(opened.library, qPrintable(opened.message));
        m_library = std::move(opened.library);
        QVERIFY(TranslationStore(*m_library).registerBundled({{"KJV", "King James Version", "public_domain", "KJV", {}, "x"}}).ok);
    }

    void registersTheChosenOnes()
    {
        const TranslationStore::Result r = saveApiBibles(*m_library, {m_bible}, {});
        QVERIFY2(r.ok, qPrintable(r.error));
        const BibleTranslation t = registered("nxt");
        QVERIFY(!t.id.isEmpty());
        QCOMPARE(t.abbrev, "NXT");
        QCOMPARE(t.name, m_bible.name);
        QVERIFY(t.fromApiBible());
        QCOMPARE(t.apiBibleId(), "id-01");
        QCOMPARE(t.licenseBasis, "api_terms");
        QCOMPARE(t.attributionShort, "NXT");
        QCOMPARE(t.attributionFull, m_bible.copyright);
        QVERIFY(t.enabled);

        // Choosing the Bible again updates its notice.
        ApiBible newer = m_bible;
        newer.copyright = "Copyright 2027 Test Press.";
        QVERIFY(saveApiBibles(*m_library, {newer}, {}).ok);
        QCOMPARE(registered("NXT").id, t.id);
        QCOMPARE(registered("NXT").attributionFull, newer.copyright);
        QCOMPARE(all().size(), 2);
    }

    void aPastedOneKeepsItsId()
    {
        add("nxt", "pasted");
        const QString id = registered("NXT").id;
        QCOMPARE(apiBibleProblem(all(), m_bible), "");
        QVERIFY(saveApiBibles(*m_library, {m_bible}, {}).ok);
        QCOMPARE(registered("NXT").id, id);
        QCOMPARE(registered("NXT").apiBibleId(), "id-01");
    }

    void refusesAnAbbreviationThatsTaken_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("problem");
        QTest::newRow("bundled") << "bundled" << "KJV comes with Visualis.";
        QTest::newRow("installed") << "installed" << "NXT is installed from a file. Remove that one first.";
        QTest::newRow("licensed file") << "licensed" << "The library already has another translation called NXT.";
        QTest::newRow("another API.Bible one") << "api_bible" << "Another NXT is chosen.";
    }
    void refusesAnAbbreviationThatsTaken()
    {
        QFETCH(QString, source);
        QFETCH(QString, problem);
        ApiBible bible = m_bible;
        if (source == "bundled")
            bible.abbreviation = "kjv";
        else if (source == "api_bible")
            QVERIFY(saveApiBibles(*m_library, {{"id-02", "NXT", "Another", {}}}, {}).ok);
        else
            add("NXT", source);
        const QList<BibleTranslation> before = all();
        QCOMPARE(apiBibleProblem(before, bible), problem);
        const TranslationStore::Result r = saveApiBibles(*m_library, {{"id-09", "OTH", "Fine", {}}, bible}, {});
        QVERIFY(!r.ok);
        QCOMPARE(r.error, problem);
        QCOMPARE(all(), before);   // all or nothing
    }

    void removesTheOnesNoLongerChosen()
    {
        QVERIFY(saveApiBibles(*m_library, {m_bible, {"id-02", "OTH", "Other", {}}}, {}).ok);
        QVERIFY(TranslationStore(*m_library).setDefaultTranslation("NXT").ok);
        // The Bible that replaces it can use its abbreviation.
        QVERIFY(saveApiBibles(*m_library, {{"id-03", "NXT", "Another edition", {}}}, {"id-01"}).ok);
        QCOMPARE(registered("NXT").apiBibleId(), "id-03");
        QCOMPARE(registered("OTH").apiBibleId(), "id-02");
        QCOMPARE(m_library->setting(TranslationStore::kDefaultSetting), "NXT");   // it's still there
        QVERIFY(saveApiBibles(*m_library, {}, {"id-03", "not-there"}).ok);
        QCOMPARE(registered("NXT").id, "");
        QCOMPARE(m_library->setting(TranslationStore::kDefaultSetting), "KJV");
    }

    void knowsWhichOnesAreLicensed()
    {
        QVERIFY(isLicensed(m_bible));
        for (const char *open : {"", "PUBLIC DOMAIN", "This is in the public domain.", "Released under a Creative Commons license",
                                 "CC BY-SA 4.0", "No copyright"})
            QVERIFY2(!isLicensed({"id", "X", "X", open}), open);
    }

    void findsThePublishersSite_data()
    {
        QTest::addColumn<QString>("abbreviation");
        QTest::addColumn<QString>("notice");
        QTest::addColumn<QString>("site");
        QTest::newRow("a link") << "NXT" << "To learn more, visit http://www.example.org/a and http://b.example." << "http://www.example.org/a";
        QTest::newRow("a name") << "NXT" << "All rights reserved. example.org" << "https://example.org";
        QTest::newRow("ends a sentence") << "NXT" << "See https://example.org." << "https://example.org";
        QTest::newRow("none") << "NXT" << "Copyright 2020 by Test Press, Inc. All rights reserved." << "";
        // From appendix B of API.Bible's terms, read on 2027-01-01.
        QTest::newRow("CSB") << "CSB" << "" << "https://bhpublishinggroup.com";
        QTest::newRow("NLT") << "nlt" << "" << "https://tyndale.com";
        QTest::newRow("NKJV") << "NKJV" << "" << "https://harpercollins.com";
    }
    void findsThePublishersSite()
    {
        QFETCH(QString, abbreviation);
        QFETCH(QString, notice);
        QFETCH(QString, site);
        QCOMPARE(publisherSite(abbreviation, notice).toString(), site);
    }
};

QTEST_GUILESS_MAIN(ApiBibleChoiceTest)
#include "tst_apibiblechoice.moc"
