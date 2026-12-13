#include "library/cclilicense.h"
#include "library/songlibrary.h"
#include "library/templatelibrary.h"
#include "live/livestate.h"
#include "otherprogram.h"
#include "template/templatestore.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

// The church's CCLI license number (#362), which Settings edits and lyrics templates' credit
// line shows. It is stored in the library's settings.
class CcliLicenseTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        m_folder = m_dir.filePath(QString::number(++m_n));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
        m_license = m_engine->singletonInstance<CcliLicense *>("Visualis.Ui", "CcliLicense");
        QCOMPARE(m_license, m_songs->ccliLicenseSetting());   // one instance, QML's and C++'s
    }

    void cleanup() { m_engine.reset(); }

    void aNumberIsSavedTrimmedAndSignalled()
    {
        QVERIFY(m_license->number().isEmpty());
        QSignalSpy changed(m_license, &CcliLicense::numberChanged);
        QSignalSpy songsChanged(m_songs, &SongLibrary::ccliLicenseChanged);
        QVERIFY(m_license->setNumber("  7654321 "));
        QCOMPARE(m_license->number(), QStringLiteral("7654321"));
        QCOMPARE(m_songs->ccliLicense(), QStringLiteral("7654321"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(songsChanged.count(), 1);
        QVERIFY(m_license->report().isEmpty());

        QVERIFY(m_license->setNumber("7654321"));   // the same: nothing to save or signal
        QCOMPARE(changed.count(), 1);

        QVERIFY(m_license->setNumber(""));   // cleared
        QVERIFY(m_songs->ccliLicense().isEmpty());
        QCOMPARE(changed.count(), 2);
    }

    // The number belongs to the library. Each library keeps its own.
    void theNumberFollowsTheOpenLibrary()
    {
        QVERIFY(m_license->setNumber("7654321"));
        QSignalSpy changed(m_license, &CcliLicense::numberChanged);
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QVERIFY(m_license->number().isEmpty());
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_license->number(), QStringLiteral("7654321"));
        QCOMPARE(changed.count(), 2);
    }

    void aNumberTooLongIsRefusedAndSaysSo()
    {
        QVERIFY(m_license->setNumber("7654321"));
        QVERIFY(!m_license->setNumber(QString(41, u'1')));
        QCOMPARE(m_license->number(), QStringLiteral("7654321"));
        QVERIFY2(m_license->report().contains("40"), qPrintable(m_license->report()));
        QVERIFY(m_license->setNumber(QString(40, u'1')));
        QVERIFY(m_license->report().isEmpty());
    }

    void aNumberTheLibraryCantTakeIsUndoneAndSaysSo()
    {
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_license->setNumber("7654321"));
        QVERIFY(t.elapsed() < 1000);   // didn't wait on the lock
        QVERIFY(m_license->number().isEmpty());
        QVERIFY2(m_license->report().contains("in use"), qPrintable(m_license->report()));
        QVERIFY(other.releaseLock());
        QVERIFY(m_license->setNumber("7654321"));
        QVERIFY(m_license->report().isEmpty());
    }

    // What's on screen shows a new number at once: a library song live, through a template
    // with its credit on.
    void aNewNumberShowsOnTheLiveSong()
    {
        Template t = builtInLyricsTemplate();
        t.id = {};
        t.name = "Credited";
        t.creditSlides = CreditSlides::First;
        t.regions << creditRegion(t);
        QVERIFY(m_songs->templateLibrary()->save(t, TemplateStore::Lock::Wait).ok);
        QVERIFY(m_songs->createFromPaste("Joy", "Verse 1\nJoy to the world\n"));
        std::optional<Song> song = m_songs->loadSong(QUuid::fromString(m_songs->selectedId()));
        QVERIFY(song);
        song->defaultTemplate = t.id;
        song->credits.ccliNumber = "1234567";
        QVERIFY(m_songs->saveSong(*song).ok);
        QVERIFY(m_songs->goLive(0));

        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QCOMPARE(live->content().regions.value("credit").text, QStringLiteral("Joy\nCCLI Song # 1234567"));
        QVERIFY(m_license->setNumber("7654321"));
        QCOMPARE(live->content().regions.value("credit").text,
                 QStringLiteral("Joy\nCCLI Song # 1234567 · CCLI License # 7654321"));
    }

private:
    QTemporaryDir m_dir;
    QString m_folder;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    CcliLicense *m_license = nullptr;
};

QTEST_MAIN(CcliLicenseTest)
#include "tst_cclilicense.moc"
