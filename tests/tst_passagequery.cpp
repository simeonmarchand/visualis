#include "testbibles.h"

#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/passagequery.h"
#include "scripture/translationstore.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

// A passage as it's typed, with the translation picked for it (#637). The fixture has Psalms 1–2 and Acts 8–9.
class PassageQueryTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<SongLibrary> m_songs;
    std::unique_ptr<BibleLibrary> m_bibles;
    std::unique_ptr<PassageQuery> m_query;
    int m_libraries = 0;

    // Registers a translation that isn't bundled, which the Bibles page does.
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

    // The registry's translations, the church's default first and chosen. One that's turned off isn't offered,
    // and one registered later is.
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

    // A pick stays while the reference is corrected, also through a text that can't be read, and ends with an
    // empty text. The church's default is never changed.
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

    // An abbreviation typed after the reference picks it, and isn't part of what's added.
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

    // The last of a click and a typed abbreviation counts. Correcting the verse in "Acts 8:36 BSB" doesn't undo a
    // click made after it was typed.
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

    // The key goes through them all and around.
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

    // Deleting a typed abbreviation takes its pick back: to a click made before it, or else to the default.
    void deletingATypedTranslationTakesItBack()
    {
        m_query->setText("Acts 8:36 BSB");
        m_query->setText("Acts 8:36 B");
        m_query->setText("Acts 8:36");
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));
        m_query->setText("Acts 8:36 BSB");   // typed again, picked again
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // After an Add or Show live, another reference starts from the default. The same one keeps the pick, for another
    // click on Add or Show live.
    void anotherReferenceAfterAnAddStartsFromTheDefault()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->used();
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setText("acts 8:36 ");
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->setText("Ps 1:1");   // typed over the whole text, so it was never empty
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));

        // The next one is a lookup like any other: a click stays while it's corrected.
        m_query->pick("WEB");
        m_query->setText("Ps 1:2");
        QCOMPARE(m_query->translation(), QStringLiteral("WEB"));

        m_query->used();
        m_query->setText("Ps 2:1 BSB");   // an abbreviation in the new text still counts
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // Closing the search after an Add or Show live ends the click, and goes back to what the text says. Closing it
    // without one keeps the click, since the operator may come back to the same lookup.
    void closingAfterAnAddStartsOver()
    {
        m_query->setText("Acts 8:36");
        m_query->pick("BSB");
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
        m_query->used();
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("KJV"));

        m_query->setText("Acts 8:36 BSB");
        m_query->pick("WEB");
        m_query->used();
        m_query->closed();
        QCOMPARE(m_query->translation(), QStringLiteral("BSB"));
    }

    // A pick whose translation is turned off goes back to the default.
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

    // The operator is told when the picked translation can't show the passage, by its name.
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
};

QTEST_MAIN(PassageQueryTest)
#include "tst_passagequery.moc"
