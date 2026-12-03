#include "library/library.h"
#include "scripture/translationstore.h"

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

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
        QCOMPARE(store.defaultTranslation(), QStringLiteral("KJV"));
        QCOMPARE(store.fallbackTranslation(), QStringLiteral("BSB"));
    }

    void theDefaultCanBeAnyEnabledTranslation()
    {
        TranslationStore store(*m_library);
        QVERIFY(store.registerBundled({kjv(), bsb()}).ok);
        BibleTranslation api = esv();
        QVERIFY(store.save(api).ok);
        QVERIFY(store.setDefaultTranslation(QStringLiteral("ESV")).ok);
        QCOMPARE(store.defaultTranslation(), QStringLiteral("ESV"));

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
        QCOMPARE(store.fallbackTranslation(), QStringLiteral("BSB"));
        QVERIFY(store.setFallbackTranslation(QStringLiteral("KJV")).ok);
        QCOMPARE(store.fallbackTranslation(), QStringLiteral("KJV"));
    }
};

QTEST_GUILESS_MAIN(TranslationsTest)
#include "tst_translations.moc"
