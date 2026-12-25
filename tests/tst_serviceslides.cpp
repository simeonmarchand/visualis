#include "live/livestate.h"
#include "service/servicestore.h"
#include "song/slidelist.h"
#include "template/overrides.h"

#include <QElapsedTimer>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include "operatorharness.h"
#include "otherprogram.h"
#include "testbuild.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the settings that a service item stores for single slides: a slide's own time (#602) and its macro (#604).
// tst_serviceedits tests the settings of a whole item.
class ServiceSlidesTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // One slide of an item with a slide timer stays live for its own time (#602), in every kind of item.
    void aSlidesOwnTimeIsSetAndRemoved_data()
    {
        aSlideOfEachKind();
    }

    void aSlidesOwnTimeIsSetAndRemoved()
    {
        QFETCH(int, item);
        QFETCH(int, slide);
        const QString sunday = deckSongAndText();
        const QString id = itemId(item);
        const auto own = [&](int n) { return slideField(item, n, "ownTime").toString(); };
        const auto stored = [&] {
            return ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday))->items[item].overrides["advance"].toObject();
        };
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "startOver"));
        const QJsonObject before = stored();
        QCOMPARE(before, (QJsonObject{{"seconds", 10}, {"then", "startOver"}}));   // as #377 stores it
        QCOMPARE(own(slide), QString());
        QCOMPARE(slideField(item, slide, "ownSeconds").toInt(), 0);
        QVERIFY(m_services->goLive(item, slide));
        const Content content = m_live->content();
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);

        const QString key = slideField(item, slide, "itemSlideKey").toString();
        QVERIFY(!key.isEmpty());
        QVERIFY2(m_services->setSlideTime(sunday, id, {key}, 20), qPrintable(m_services->report()));
        QCOMPARE(own(slide), QStringLiteral("0:20"));
        QCOMPARE(slideField(item, slide, "ownSeconds").toInt(), 20);
        QCOMPARE(itemField(item, "advanceText"),
                 QStringLiteral("Slides stay for 10 seconds, some have their own time, then it starts over"));
        for (int n = 0; n < m_services->slidesFor(item).size(); ++n)
            QCOMPARE(own(n), n == slide ? QStringLiteral("0:20") : QString());
        QCOMPARE(overrides::ownSlideSeconds(m_live->item().source->overrides, key), 20);

        // Changing the item's length doesn't change the slide's own time.
        QVERIFY(m_services->setItemAdvance(sunday, id, 8, "startOver"));
        QCOMPARE(own(slide), QStringLiteral("0:20"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "startOver"));

        QVERIFY(m_services->setSlideTime(sunday, id, {key}, 0));
        QCOMPARE(own(slide), QString());
        QCOMPARE(itemField(item, "advanceText"), QStringLiteral("Each slide stays for 10 seconds, then it starts over"));
        QCOMPARE(stored(), before);

        QVERIFY(m_services->setSlideTime(sunday, id, {key}, 3600));
        QCOMPARE(own(slide), QStringLiteral("1:00:00"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 0, "stay"));   // removes the timer, and this with it
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "startOver"));
        QCOMPARE(own(slide), QString());
        QCOMPARE(m_live->content(), content);
        QCOMPARE(wentLive.count(), 0);
    }

    void severalSlidesGetOneTimeTogether()
    {
        const QString sunday = deckSongAndText();
        QVERIFY(m_services->setItemAdvance(sunday, itemId(1), 10, "stay"));
        const QStringList keys{slideField(1, 0, "itemSlideKey").toString(), slideField(1, 2, "itemSlideKey").toString()};
        QVERIFY(m_services->setSlideTime(sunday, itemId(1), keys, 20));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 20);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 2, "ownSeconds").toInt(), 20);
        QVERIFY(m_services->setSlideTime(sunday, itemId(1), keys, 0));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 2, "ownSeconds").toInt(), 0);
    }

    void aSlidesOwnTimeIsRefusedWithAReason()
    {
        const QString sunday = deckSongAndText();
        const QString deck = itemId(0);
        const QString key = slideField(0, 0, "itemSlideKey").toString();
        const auto refuses = [&](const QString &id, const QStringList &keys, int seconds, const char *why) {
            return !m_services->setSlideTime(sunday, id, keys, seconds) && m_services->report().contains(why);
        };
        QVERIFY2(refuses(deck, {key}, 20, "no slide timer"), qPrintable(m_services->report()));
        QVERIFY(m_services->setItemAdvance(sunday, deck, 10, "stay"));
        for (const int bad : {-1, 3601})
            QVERIFY2(refuses(deck, {key}, bad, "1 hour"), qPrintable(m_services->report()));
        const QString gone = slideKey(QUuid::fromString(deck), 99);
        QVERIFY2(refuses(deck, {gone}, 20, "no longer"), qPrintable(m_services->report()));
        QVERIFY2(refuses(deck, {key, gone}, 20, "no longer"), qPrintable(m_services->report()));
        QVERIFY2(refuses(deck, {}, 20, "no longer"), qPrintable(m_services->report()));
        QCOMPARE(slideField(0, 0, "ownSeconds").toInt(), 0);
    }

    void settingASlidesTimeWhileTheLibraryIsBusyFailsAtOnce()
    {
        const QString sunday = deckSongAndText();
        QVERIFY(m_services->setItemAdvance(sunday, itemId(0), 10, "stay"));
        const QString key = slideField(0, 0, "itemSlideKey").toString();
        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_services->setSlideTime(sunday, itemId(0), {key}, 20));
        QVERIFY2(m_services->report().contains("in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QCOMPARE(slideField(0, 0, "ownSeconds").toInt(), 0);
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->setSlideTime(sunday, itemId(0), {key}, 20));
        QCOMPARE(m_services->report(), QString());
    }

    // After an edit to the song, a stored time can name a slide that no longer exists. Edits of the timer keep that
    // time, because the slide can come back. Only No Slide Timer removes it.
    void aTimeStaysWhileItsSlideIsGone()
    {
        const QString sunday = deckSongAndText();
        const QString id = itemId(1);
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "stay"));
        const Song whole = *m_songs->loadSong(QUuid::fromString(itemField(1, "songId")));
        QVERIFY(whole.groups.size() == 2 && whole.groups[0].slides.size() == 2);
        const QString first = slideKey(whole.groups[0].id, 0), second = slideKey(whole.groups[0].id, 1);
        QVERIFY2(m_services->setSlideTime(sunday, id, {second}, 20), qPrintable(m_services->report()));

        const auto save = [&](Song song) { return m_songs->saveSong(song).ok; };
        Song shorter = whole;
        shorter.groups[0].slides.removeLast();
        QVERIFY(save(shorter));
        QCOMPARE(m_services->slidesFor(1).size(), 2);
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 0);
        QVERIFY(!itemField(1, "advanceText").contains("own time"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 12, "stay"));
        QVERIFY(m_services->setSlideTime(sunday, id, {first}, 5));

        QVERIFY(save(whole));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 5);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 20);

        QVERIFY(save(shorter));
        QVERIFY(m_services->setItemAdvance(sunday, id, 0, "stay"));
        QVERIFY(m_services->setItemAdvance(sunday, id, 10, "stay"));
        QVERIFY(save(whole));
        QCOMPARE(slideField(1, 0, "ownSeconds").toInt(), 0);
        QCOMPARE(slideField(1, 1, "ownSeconds").toInt(), 0);
    }

    // A slide runs a saved macro when it goes live (#604), in every kind of item. tst_slidemacro tests when it runs.
    void aSlidesMacroIsSetAndRemoved_data()
    {
        aSlideOfEachKind();
    }

    void aSlidesMacroIsSetAndRemoved()
    {
        QFETCH(int, item);
        QFETCH(int, slide);
        const QString sunday = deckSongAndText();
        const QString id = itemId(item);
        const Macro sermon{.id = QUuid::createUuid(), .name = "Sermon Start", .steps = {{"show_black"}}};
        const QString macroId = sermon.id.toString(QUuid::WithoutBraces);
        m_live->setMacros({sermon});
        const auto stored = [&] {
            return ServiceStore(*m_songs->library()).load(QUuid::fromString(sunday))->items[item].overrides;
        };
        const QJsonObject before = stored();
        QVERIFY(m_services->goLive(item, slide));
        QSignalSpy wentLive(m_live, &LiveState::slideWentLive);
        QSignalSpy ran(m_live, &LiveState::slideMacroRan);

        const QString key = slideField(item, slide, "itemSlideKey").toString();
        QVERIFY2(m_services->setSlideMacro(sunday, id, {key}, macroId, "Sermon Start"), qPrintable(m_services->report()));
        for (int n = 0; n < m_services->slidesFor(item).size(); ++n)
            QCOMPARE(slideField(item, n, "macro").toMap(),
                     n == slide ? (QVariantMap{{"id", macroId}, {"name", "Sermon Start"}}) : QVariantMap());
        // Choosing a macro for the live slide doesn't run it. Taking the slide live again later does.
        QCOMPARE(ran.count(), 0);
        QCOMPARE(wentLive.count(), 0);
        QCOMPARE(m_live->cover(), LiveState::Cover::None);
        const int other = item == 2 ? 0 : 2;
        QVERIFY(m_services->goLive(other, 0));
        QCOMPARE(ran.count(), 0);
        QVERIFY(m_services->goLive(item, slide));
        QCOMPARE(ran.count(), 1);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);

        QVERIFY(m_services->setSlideMacro(sunday, id, {key}, {}, {}));
        QCOMPARE(slideField(item, slide, "macro").toMap(), QVariantMap());
        QCOMPARE(stored(), before);
    }

    void severalSlidesGetOneMacroTogether()
    {
        const QString sunday = deckSongAndText();
        const QString macroId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QStringList keys{slideField(1, 0, "itemSlideKey").toString(), slideField(1, 2, "itemSlideKey").toString()};
        QVERIFY(m_services->setSlideMacro(sunday, itemId(1), keys, macroId, "Sermon Start"));
        const auto chosen = [&](int slide) { return slideField(1, slide, "macro").toMap().value("id").toString(); };
        QCOMPARE(chosen(0), macroId);
        QCOMPARE(chosen(1), QString());
        QCOMPARE(chosen(2), macroId);
    }

    void aSlidesMacroIsRefusedWithAReason()
    {
        const QString sunday = deckSongAndText();
        const QString deck = itemId(0);
        const QString key = slideField(0, 0, "itemSlideKey").toString();
        const QString macroId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto refuses = [&](const QStringList &keys, const QString &macro, const char *why) {
            return !m_services->setSlideMacro(sunday, deck, keys, macro, "Sermon Start") && m_services->report().contains(why);
        };
        QVERIFY2(refuses({key}, "launch", "isn't a macro"), qPrintable(m_services->report()));
        const QString gone = slideKey(QUuid::fromString(deck), 99);
        QVERIFY2(refuses({key, gone}, macroId, "no longer"), qPrintable(m_services->report()));
        QVERIFY2(refuses({}, macroId, "no longer"), qPrintable(m_services->report()));
        QCOMPARE(slideField(0, 0, "macro").toMap(), QVariantMap());

        QTRY_VERIFY(!m_services->preflightChecking());
        OtherProgram other(m_dir.filePath(QString::number(m_libraries)));
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY2(refuses({key}, macroId, "in use by another program"), qPrintable(m_services->report()));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
        QVERIFY(other.releaseLock());
        QVERIFY(m_services->setSlideMacro(sunday, deck, {key}, macroId, "Sermon Start"));
        QCOMPARE(m_services->report(), QString());
    }

private:
    // The rows for a test that takes one slide of each kind of item in deckSongAndText().
    static void aSlideOfEachKind()
    {
        QTest::addColumn<int>("item");
        QTest::addColumn<int>("slide");
        QTest::newRow("a deck's slide") << 0 << 1;
        QTest::newRow("a song's slide") << 1 << 1;
        QTest::newRow("a text's slide") << 2 << 0;
    }
    QVariant slideField(int item, int slide, const char *field) const
    {
        return m_services->slidesFor(item).value(slide).toMap().value(field);
    }
    QString itemId(int index) const { return itemField(index, "id"); }
};

QTEST_MAIN(ServiceSlidesTest)
#include "tst_serviceslides.moc"
