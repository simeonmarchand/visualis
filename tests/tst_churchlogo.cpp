#include "library/churchlogo.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "media/mediastore.h"
#include "otherprogram.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

// The church logo setting (#360) holds an image from the media library that LiveState's
// go to logo shows. It is stored in the library's settings.
class ChurchLogoTest : public QObject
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
        m_logo = m_engine->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo");
        m_live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
    }

    void cleanup() { m_engine.reset(); }

    void aChosenLogoIsSavedAndGoesToTheLiveState()
    {
        QVERIFY(m_logo->assetId().isEmpty());
        QVERIFY(m_live->logoId().isEmpty());
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QSignalSpy changed(m_logo, &ChurchLogo::assetIdChanged);
        QVERIFY(m_logo->choose(id));
        QCOMPARE(m_logo->assetId(), id);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_live->logoId(), id);
        QCOMPARE(m_songs->library()->setting(kChurchLogoSetting), id);

        QVERIFY(m_logo->choose(""));   // removed
        QVERIFY(m_live->logoId().isEmpty());
        QVERIFY(m_songs->library()->setting(kChurchLogoSetting).isEmpty());
    }

    // The logo belongs to the library. Each library keeps its own.
    void theLogoFollowsTheOpenLibrary()
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVERIFY(m_logo->choose(id));
        QVERIFY(m_songs->openLibrary(m_dir.filePath("another")));
        QVERIFY(m_logo->assetId().isEmpty());
        QVERIFY(m_live->logoId().isEmpty());
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_logo->assetId(), id);
        QCOMPARE(m_live->logoId(), id);
    }

    void aChoiceTheLibraryCantTakeIsUndoneAndSaysSo()
    {
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_logo->choose(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY(t.elapsed() < 1000);   // didn't wait on the lock
        QVERIFY(m_logo->assetId().isEmpty());
        QVERIFY(m_live->logoId().isEmpty());
        QVERIFY(m_logo->report().contains("in use"));
        QVERIFY(other.releaseLock());
        QVERIFY(m_logo->choose(""));   // the logo it has: nothing is left unsaved
        QVERIFY(m_logo->report().isEmpty());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!m_logo->choose(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY(other.releaseLock());
        QVERIFY(m_logo->choose(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QVERIFY(m_logo->report().isEmpty());
    }

private:
    QTemporaryDir m_dir;
    QString m_folder;
    int m_n = 0;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    ChurchLogo *m_logo = nullptr;
    LiveState *m_live = nullptr;
};

QTEST_MAIN(ChurchLogoTest)
#include "tst_churchlogo.moc"
