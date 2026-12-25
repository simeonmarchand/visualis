#include "library/library.h"
#include "scripture/translationstore.h"

#include <QElapsedTimer>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include "otherprogram.h"

using namespace visualis;

namespace {

BibleTranslation esv()
{
    BibleTranslation t;
    t.abbrev = QStringLiteral("ESV");
    t.name = QStringLiteral("English Standard Version");
    t.source = QStringLiteral("api_esv");
    t.licenseBasis = QStringLiteral("api_terms");
    t.attributionShort = QStringLiteral("ESV");
    return t;
}

BundledTranslation kjv()
{
    return {QStringLiteral("KJV"), QStringLiteral("King James Version"), QStringLiteral("public_domain"),
            QStringLiteral("KJV"), QString(), QStringLiteral("eng-kjv2006_usfx.xml")};
}

BundledTranslation bsb()
{
    return {QStringLiteral("BSB"), QStringLiteral("Berean Standard Bible"), QStringLiteral("public_domain"),
            QStringLiteral("BSB"), QString(), QStringLiteral("engbsb_usfx.xml")};
}

} // namespace

class TranslationsTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<Library> m_library;

private:
    // Uses the choices as they are stored.
    QString defaultOf(const TranslationStore &store) const
    {
        return TranslationStore::usableDefault(store.list(), m_library->setting(TranslationStore::kDefaultSetting));
    }
    QString fallbackOf(const TranslationStore &store) const
    {
        return TranslationStore::usableFallback(store.list(), m_library->setting(TranslationStore::kFallbackSetting));
    }

private slots:
    void init()
    {
        m_library.reset();
        QVERIFY(m_dir.isValid());
        const QString folder = m_dir.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
        Library::OpenResult r = Library::open(folder);
        QVERIFY2(r.library, qPrintable(r.message));
        m_library = std::move(r.library);
    }

    void cleanup() { m_library.reset(); }

    void aTranslationWithoutALicenseBasisIsRefused()
    {
        TranslationStore store(*m_library);
        BibleTranslation t = esv();
        t.licenseBasis.clear();
        const TranslationStore::Result r = store.save(t);
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains(QStringLiteral("license basis")), qPrintable(r.error));
        QVERIFY(store.list().isEmpty());
    }

    void theTableRefusesAnEmptyLicenseBasisToo()
    {
        QSqlQuery q(m_library->database());
        QVERIFY(!q.exec("INSERT INTO bible_translation (id, abbrev, name, source, license_basis, attribution_short) "
                        "VALUES ('x', 'X', 'X', 'api_esv', '', 'X')"));
    }

    void anUnknownLicenseBasisOrSourceIsRefused()
    {
        TranslationStore store(*m_library);
        BibleTranslation basis = esv();
        basis.licenseBasis = QStringLiteral("we_asked_nicely");
        QVERIFY(!store.save(basis).ok);
        BibleTranslation source = esv();
        source.source = QStringLiteral("ftp");
        QVERIFY(!store.save(source).ok);
        QVERIFY(store.list().isEmpty());
    }

    void aSavedTranslationListsWithItsRecord()
    {
        TranslationStore store(*m_library);
        BibleTranslation t = esv();
        t.attributionFull = QStringLiteral("Scripture quotations are from the ESV.");
        t.enabled = false;
        QVERIFY(store.save(t).ok);
        QVERIFY(!t.id.isEmpty());
        QCOMPARE(store.list(), QList<BibleTranslation>{t});
    }

    void twoTranslationsCantShareAnAbbreviation()
    {
        TranslationStore store(*m_library);
        BibleTranslation a = esv();
        QVERIFY(store.save(a).ok);
        BibleTranslation b = esv();
        b.abbrev = QStringLiteral("esv");
        const TranslationStore::Result r = store.save(b);
        QVERIFY(!r.ok);
        QVERIFY(b.id.isEmpty());
        QCOMPARE(store.list().size(), 1);
    }

    void bundledTranslationsAreRegisteredOnceAndListFirst()
    {
        TranslationStore store(*m_library);
        BibleTranslation api = esv();
        QVERIFY(store.save(api).ok);
        const QList<BundledTranslation> bundled = {kjv(), bsb()};
        QVERIFY(store.registerBundled(bundled).ok);
        QVERIFY(store.registerBundled(bundled).ok);   // the next start changes nothing

        const QList<BibleTranslation> all = store.list();
        QCOMPARE(all.size(), 3);
        QCOMPARE(all[0].id, QStringLiteral("bundled:BSB"));
        QCOMPARE(all[0].source, QStringLiteral("bundled"));
        QCOMPARE(all[0].licenseBasis, QStringLiteral("public_domain"));
        QCOMPARE(all[1].abbrev, QStringLiteral("KJV"));
        QCOMPARE(all[1].name, QStringLiteral("King James Version"));
        QCOMPARE(all[2].abbrev, QStringLiteral("ESV"));
    }

    void aNewBuildRefreshesTheBundledRecord()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv()}).ok);
        BundledTranslation renamed = kjv();
        renamed.attributionFull = QStringLiteral("Crown copyright in the UK.");
        QVERIFY(store.registerBundled({renamed}).ok);
        QCOMPARE(store.list().value(0).attributionFull, QStringLiteral("Crown copyright in the UK."));
    }

    void aBundledTranslationWithoutABasisRegistersNothing()
    {
        TranslationStore store(*m_library);
        BundledTranslation bad = bsb();
        bad.licenseBasis.clear();
        const TranslationStore::Result r = store.registerBundled({kjv(), bad});
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains(QStringLiteral("BSB")), qPrintable(r.error));
        QVERIFY(store.list().isEmpty());
    }

    void bundledTranslationsCantBeEditedOrRemoved()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv()}).ok);
        BibleTranslation t = store.list().value(0);
        t.name = QStringLiteral("Renamed");
        QVERIFY(!store.save(t).ok);
        QVERIFY(!store.remove(t.id).ok);

        BibleTranslation added = esv();
        added.source = QStringLiteral("bundled");   // only bibles.sqlite says what's bundled
        QVERIFY(!store.save(added).ok);
        QCOMPARE(store.list().size(), 1);
        QCOMPARE(store.list().value(0).name, QStringLiteral("King James Version"));
    }

    void otherTranslationsCanBeRemoved()
    {
        TranslationStore store(*m_library);
        BibleTranslation t = esv();
        QVERIFY(store.save(t).ok);
        QVERIFY(store.remove(t.id).ok);
        QVERIFY(store.list().isEmpty());
        QVERIFY(!store.remove(t.id).ok);
    }

    void theDefaultIsKjvAndTheFallbackBsbUntilChanged()
    {
        TranslationStore store(*m_library);
        QCOMPARE(defaultOf(store), QStringLiteral("KJV"));
        QCOMPARE(fallbackOf(store), QStringLiteral("BSB"));
    }

    void theDefaultCanBeAnyEnabledTranslation()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv(), bsb()}).ok);
        BibleTranslation api = esv();
        QVERIFY(store.save(api).ok);
        QVERIFY(store.setDefaultTranslation(QStringLiteral("ESV")).ok);
        QCOMPARE(defaultOf(store), QStringLiteral("ESV"));

        QVERIFY(!store.setDefaultTranslation(QStringLiteral("NIV")).ok);   // not registered
        api.enabled = false;
        QVERIFY(store.save(api).ok);
        QVERIFY(!store.setDefaultTranslation(QStringLiteral("ESV")).ok);
    }

    void theFallbackMustBeBundled()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv(), bsb()}).ok);
        BibleTranslation api = esv();
        QVERIFY(store.save(api).ok);
        const TranslationStore::Result r = store.setFallbackTranslation(QStringLiteral("ESV"));
        QVERIFY(!r.ok);
        QCOMPARE(fallbackOf(store), QStringLiteral("BSB"));
        QVERIFY(store.setFallbackTranslation(QStringLiteral("KJV")).ok);
        QCOMPARE(fallbackOf(store), QStringLiteral("KJV"));
    }

    // A default that's turned off, renamed or removed afterwards falls back to KJV, so scripture
    // never asks for a translation the church no longer has.
    void aDefaultThatsGoneOrOffFallsBackToKjv_data()
    {
        QTest::addColumn<QString>("change");
        QTest::newRow("disabled") << "disable";
        QTest::newRow("renamed") << "rename";
        QTest::newRow("removed") << "remove";
    }

    void aDefaultThatsGoneOrOffFallsBackToKjv()
    {
        QFETCH(QString, change);
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv(), bsb()}).ok);
        BibleTranslation api = esv();
        QVERIFY(store.save(api).ok);
        QVERIFY(store.setDefaultTranslation(QStringLiteral("ESV")).ok);

        if (change == "remove") {
            QVERIFY(store.remove(api.id).ok);
        } else {
            if (change == "disable")
                api.enabled = false;
            else
                api.abbrev = QStringLiteral("ESV2016");
            QVERIFY(store.save(api).ok);
        }
        QCOMPARE(defaultOf(store), QStringLiteral("KJV"));
    }

    void aFallbackThatsNoLongerBundledFallsBackToBsb()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv(), bsb()}).ok);
        QVERIFY(store.setFallbackTranslation(QStringLiteral("KJV")).ok);
        // A library opened by a build whose bundle never had KJV, written by hand here.
        QVERIFY(QSqlQuery(m_library->database()).exec("DELETE FROM bible_translation WHERE abbrev = 'KJV'"));
        QCOMPARE(fallbackOf(store), QStringLiteral("BSB"));
    }

    // The fallback has to work without the network: a "BSB" that's the church's own (an API
    // translation, say, with the bundled BSB skipped) isn't it.
    void theFallbackIsNeverATranslationThatIsntBundled()
    {
        TranslationStore store(*m_library);
        BibleTranslation mine = esv();
        mine.abbrev = QStringLiteral("BSB");
        QVERIFY(store.save(mine).ok);
        QCOMPARE(store.registerBundled({kjv(), bsb()}).skipped, QStringList{QStringLiteral("BSB")});
        QCOMPARE(fallbackOf(store), QStringLiteral("KJV"));
    }

    void aBundledIdCantBeClaimed()
    {
        TranslationStore store(*m_library);
        BibleTranslation t = esv();
        t.id = QStringLiteral("bundled:ESV");
        QVERIFY(!store.save(t).ok);
        QVERIFY(store.list().isEmpty());
    }

    void registeringABundledTranslationRestoresItsSource()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv()}).ok);
        QVERIFY(QSqlQuery(m_library->database()).exec("UPDATE bible_translation SET source = 'pasted'"));
        QVERIFY(store.registerBundled({kjv()}).ok);
        QCOMPARE(store.list().value(0).source, QStringLiteral("bundled"));
    }

    // The church added a translation under an abbreviation a later bundle uses: the church's
    // stays, that bundled one is skipped and named, and the rest register.
    void aBundledTranslationWhoseAbbreviationIsTakenIsSkipped()
    {
        TranslationStore store(*m_library);
        BibleTranslation mine = esv();
        mine.abbrev = QStringLiteral("bsb");
        QVERIFY(store.save(mine).ok);
        const TranslationStore::Result r = store.registerBundled({kjv(), bsb()});
        QVERIFY(r.ok);
        QCOMPARE(r.skipped, QStringList{QStringLiteral("BSB")});
        const QList<BibleTranslation> all = store.list();
        QCOMPARE(all.size(), 2);
        QCOMPARE(all[0].id, QStringLiteral("bundled:KJV"));
        QCOMPARE(all[1].id, mine.id);
    }

    // Another program holding the write lock makes every write fail at once with `busy`, so
    // the GUI thread never waits out the busy timeout, and nothing changes.
    void everyWriteIsBusyAtOnceWhileAnotherProgramWrites()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv(), bsb()}).ok);
        BibleTranslation api = esv();
        QVERIFY(store.save(api).ok);
        const QList<BibleTranslation> before = store.list();
        {
            OtherProgram other(m_library->folder());
            QVERIFY(other.holdWriteLock());

            QElapsedTimer t;
            t.start();
            BibleTranslation renamed = api;
            renamed.name = QStringLiteral("Renamed");
            BibleTranslation added = esv();
            added.abbrev = QStringLiteral("NLT");
            BundledTranslation web = kjv();
            web.abbrev = QStringLiteral("WEB");
            const QList<TranslationStore::Result> results = {
                store.save(renamed),
                store.save(added),
                store.remove(api.id),
                store.registerBundled({kjv(), web}),
                store.setDefaultTranslation(QStringLiteral("ESV")),
                store.setFallbackTranslation(QStringLiteral("KJV")),
            };
            const qint64 elapsed = t.elapsed();
            for (qsizetype i = 0; i < results.size(); ++i)
                QVERIFY2(!results[i].ok && results[i].busy, qPrintable(QStringLiteral("write %1: %2").arg(i).arg(results[i].error)));
            QVERIFY_DIDNT_WAIT_ON_LOCK(elapsed);
            QVERIFY(added.id.isEmpty());

            QVERIFY(other.releaseLock());
        }
        QCOMPARE(store.list(), before);
        QCOMPARE(defaultOf(store), QStringLiteral("KJV"));
        QCOMPARE(fallbackOf(store), QStringLiteral("BSB"));
    }
};

QTEST_GUILESS_MAIN(TranslationsTest)
#include "tst_translations.moc"
