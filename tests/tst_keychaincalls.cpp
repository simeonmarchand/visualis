#include "pco/keychaincalls.h"

#include <QObject>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStringList>
#include <QThread>
#include <QtTest>

#include "childprocess.h"
#include "heldcall.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>

using namespace std::chrono_literals;

namespace {

// Something that owns Keychain calls, as PlanningCenter and BibleKeys do.
struct Owner : QObject {
    KeychainCalls calls{this};
};

// Long enough that a call that isn't held always finishes, even on a loaded Mac.
constexpr auto kPlenty = 30s;

// The child side of anAppExitsWithACallStillRunning: gives up on a held call, then returns from
// main(). With "ends", the call ends during exit(), after QCoreApplication is gone.
int exitDuringCallChild(char **argv)
{
    static auto *const call = new HeldCall;   // never destroyed: its thread outlives main()
    if (qstrcmp(argv[2], "ends") == 0)
        std::atexit([] {
            call->release();
            if (!call->waitUntilEnded())
                std::_Exit(3);
        });
    Owner owner;
    owner.calls.setQuitWait(1ms);
    owner.calls.write("save a key", [] { return call->run(); }, [](bool) { std::_Exit(4); });
    return call->waitUntilStarted() ? 0 : 2;
}

} // namespace

class KeychainCallsTest : public QObject
{
    Q_OBJECT

private slots:
    void resultsComeBackInTheOrderMade()
    {
        Owner owner;
        QStringList log;
        std::mutex mutex;
        QStringList ran;
        const auto work = [&](const QString &name) {
            return [&, name] {
                const std::lock_guard lock(mutex);
                ran << name;
                return name;
            };
        };
        const auto done = [&](const QString &name) {
            QCOMPARE(QThread::currentThread(), thread());
            log << name;
        };
        owner.calls.write("save", work("save"), done);
        owner.calls.read(work("load"), done);
        owner.calls.write("remove", work("remove"), done);
        const QStringList order{"save", "load", "remove"};
        QTRY_COMPARE(log, order);
        QCOMPARE(ran, order);
    }

    void onlyOneCallRunsAtATime()
    {
        HeldCall held;
        std::atomic_bool secondRan = false;
        Owner owner;
        owner.calls.setQuitWait(kPlenty);
        const auto release = qScopeGuard([&] { held.release(); });
        owner.calls.read([&] { return held.run(); }, [](bool) {});
        owner.calls.read([&] { return secondRan = true; }, [](bool) {});
        QVERIFY(held.waitUntilStarted());
        QTest::qWait(50);
        QVERIFY(!secondRan);
        held.release();
        QTRY_VERIFY(secondRan);
    }

    // #576: a Keychain dialog holds the call until someone answers it.
    void destroyingTheOwnerDoesntWaitForAHeldCall()
    {
        auto held = std::make_shared<HeldCall>();
        bool doneRan = false;
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(1ms);
        owner->calls.read([held] { return held->run(); }, [&](bool) { doneRan = true; });
        QVERIFY(held->waitUntilStarted());

        owner.reset();
        QVERIFY(!held->ended());

        // The dialog is answered after all: the call ends without its owner.
        held->release();
        QVERIFY(held->waitUntilEnded());
        QTest::qWait(50);
        QVERIFY(!doneRan);
    }

    void aSaveThatFinishesInTimeIsKept()
    {
        auto held = std::make_shared<HeldCall>();
        std::atomic_bool saved = false;
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(kPlenty);
        owner->calls.write("save a key", [&, held] { held->run(); return saved = true; }, [](bool) {});
        QVERIFY(held->waitUntilStarted());

        const std::unique_ptr<QThread> releaser(QThread::create([held] { QThread::msleep(50); held->release(); }));
        releaser->start();
        QTest::failOnWarning();   // nothing was given up
        owner.reset();
        QVERIFY(saved);
        releaser->wait();
    }

    void aCallThatNeverStartedIsDropped()
    {
        auto held = std::make_shared<HeldCall>();
        auto secondRan = std::make_shared<std::atomic_bool>(false);
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(1ms);
        owner->calls.read([held] { return held->run(); }, [](bool) {});
        owner->calls.read([secondRan] { return secondRan->exchange(true); }, [](bool) {});
        QVERIFY(held->waitUntilStarted());
        owner.reset();

        held->release();
        QVERIFY(held->waitUntilEnded());
        QTest::qWait(50);
        QVERIFY(!*secondRan);
    }

    // Reads lose nothing, so only saves and removals are logged.
    void givenUpSavesAndRemovalsAreLogged()
    {
        auto held = std::make_shared<HeldCall>();
        const auto release = qScopeGuard([held] { held->release(); });
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(1ms);
        owner->calls.write("saved before", [] { return true; }, [](bool) {});
        owner->calls.write("save a key", [held] { return held->run(); }, [](bool) {});
        owner->calls.read([] { return true; }, [](bool) {});
        owner->calls.write("remove a key", [] { return true; }, [](bool) {});
        QVERIFY(held->waitUntilStarted());

        QTest::failOnWarning();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Keychain.*save a key"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Keychain.*remove a key"));
        owner.reset();
    }

    void anAppExitsWithACallStillRunning_data()
    {
        QTest::addColumn<QString>("call");
        QTest::newRow("the call never ends") << "stays";
        QTest::newRow("the call ends during exit") << "ends";
    }

    void anAppExitsWithACallStillRunning()
    {
        QFETCH(QString, call);
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--exit-during-call", call});
        QVERIFY(child.waitForFinished(20000));
        const QByteArray err = child.readAllStandardError();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit, err.constData());
        QVERIFY2(child.exitCode() == 0, err.constData());
        QVERIFY2(err.contains("save a key"), err.constData());
    }
};

CHILDPROCESS_TEST_MAIN(KeychainCallsTest, QTEST_QAPP_SETUP(QCoreApplication), "--exit-during-call", 1, exitDuringCallChild)

#include "tst_keychaincalls.moc"
