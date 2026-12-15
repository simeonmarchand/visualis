#include "testbibles.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "scripture/biblelibrary.h"
#include "scripture/passagelookup.h"
#include "scripture/usfx.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

// A passage looked up and taken live without adding it to a service (#416).
class PassageLookupTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_libraries = 0;

    // A bibles.sqlite holding the tiny synthetic fixture as each of `abbrevs`.
    QString buildBibles(const QStringList &abbrevs)
    {
        QList<std::pair<QString, UsfxImport>> bibles;
        for (const QString &abbrev : abbrevs) {
            QFile f(QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"));
            if (!f.open(QIODevice::ReadOnly))
                return {};
            bibles.append({abbrev, importUsfx(f)});
        }
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        return writeTestBibles(path, bibles).isEmpty() ? path : QString();
    }

    QString newLibrary() { return m_dir.filePath(QStringLiteral("library-%1").arg(++m_libraries)); }

    // Everything a lookup works with, a library open and a service open.
    struct App {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles;
        ServiceList services;
        PassageLookup lookup;

        App(const QString &biblesPath)
            : bibles(&songs, biblesPath), services(&songs, &live), lookup(&services, &live, &songs)
        {
            services.followBibles(&bibles);
        }
    };

private slots:
    void init() { QSettings().remove(QStringLiteral("scripture/lookupHistory")); }

    // A looked-up passage goes live from its first slide in the church's default translation,
    // with its reference and attribution, and nothing is added to the open service.
    void aPassageGoesLiveWithoutJoiningTheService()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));

        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));

        QVERIFY(app.live.hasSlide());
        QCOMPARE(app.live.slideIndex(), 0);
        const Content content = app.live.content();
        QCOMPARE(content.regions.value("reference").text, QStringLiteral("Acts 8:36–38"));
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QVERIFY(content.regions.value("main").text.contains(QStringLiteral("A verse.")));
        QVERIFY(app.services.items().isEmpty());
        // It came from no service, so the sidebar doesn't mark the open one live.
        QCOMPARE(app.live.liveServiceIdString(), QString());
        QCOMPARE(app.live.itemIndex(), -1);
    }

    // Next at the passage's last slide stays there, as for a library song: the service the
    // operator is running doesn't start under the reader.
    void nextStopsAtThePassagesEnd()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.services.createService(QStringLiteral("Sunday")));
        QVERIFY(app.services.addText(app.services.openId(), QStringLiteral("Welcome"), QStringLiteral("Good morning")));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36-38")));
        const QString itemId = app.live.itemIdString();
        QVERIFY(app.live.goToSlide(app.live.slideCount() - 1));

        QVERIFY(!app.live.next());
        QCOMPARE(app.live.itemIdString(), itemId);
        QVERIFY(!app.live.nextIsEndOfService());
    }

    // A reference that can't be read says why, and what's live stays.
    void anUnreadableReferenceChangesNothingLive()
    {
        App app(buildBibles({"KJV"}));
        QVERIFY(app.songs.openLibrary(newLibrary()));
        QVERIFY(app.lookup.show(QStringLiteral("Acts 8:36")));
        const LiveItem shown = app.live.item();

        QVERIFY(!app.lookup.show(QStringLiteral("Hezekiah 3:1")));
        QCOMPARE(app.live.item(), shown);
        QVERIFY2(app.services.report().startsWith(QStringLiteral("Nothing was shown")), qPrintable(app.services.report()));
    }
};

QTEST_MAIN(PassageLookupTest)
#include "tst_passagelookup.moc"
