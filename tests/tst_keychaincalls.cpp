#include "pco/keychaincalls.h"

#include <QDeadlineTimer>
#include <QObject>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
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
#include <thread>

using namespace std::chrono_literals;

namespace {

// An object that owns Keychain calls, as PlanningCenter and BibleKeys do.
struct Owner : QObject {
    KeychainCalls calls{this};
};

// The calls that ran, recorded from the Keychain thread.
class Names
{
public:
    void add(const QString &name)
    {
        const std::lock_guard lock(m_mutex);
        m_names << name;
    }
    QStringList all() const
    {
        const std::lock_guard lock(m_mutex);
        return m_names;
    }

private:
    mutable std::mutex m_mutex;
    QStringList m_names;
};

// Releases `call` from another thread, when the owner's destructor is probably waiting for it.
std::unique_ptr<QThread> releaseSoon(const std::shared_ptr<HeldCall> &call)
{
    std::unique_ptr<QThread> thread(QThread::create([call] {
        QThread::msleep(50);
        call->release();
    }));
    thread->start();
    return thread;
}

// A call that isn't held always finishes within this time, even on a loaded Mac.
constexpr auto kPlenty = 30s;

// The child side of anAppExitsWithACallStillRunning. It abandons a held call, then returns from
// main(). With "ends", the call ends during exit(), after QCoreApplication is destroyed.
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
        const auto ran = std::make_shared<Names>();
        QStringList log;
        Owner owner;
        const auto work = [ran](const QString &name) { return [ran, name] { ran->add(name); return name; }; };
        const auto done = [&](const QString &name) {
            QCOMPARE(QThread::currentThread(), thread());
            log << name;
        };
        owner.calls.write("save", work("save"), done);
        owner.calls.read(work("load"), done);
        owner.calls.write("remove", work("remove"), done);
        const QStringList order{"save", "load", "remove"};
        QTRY_COMPARE(log, order);
        QCOMPARE(ran->all(), order);
    }

    void onlyOneCallRunsAtATime()
    {
        const auto held = std::make_shared<HeldCall>();
        const auto secondRan = std::make_shared<std::atomic_bool>(false);
        const auto release = qScopeGuard([held] { held->release(); });
        Owner owner;
        owner.calls.read([held] { return held->run(); }, [](bool) {});
        owner.calls.read([secondRan] { return secondRan->exchange(true); }, [](bool) {});
        QVERIFY(held->waitUntilStarted());
        QTest::qWait(50);
        QVERIFY(!*secondRan);
        held->release();
        QTRY_VERIFY(*secondRan);
    }

    // #576: a Keychain dialog blocks the call until someone answers the dialog. Abandoning a read
    // loses no data, so the destructor doesn't wait for it, however long the limit is.
    void destroyingTheOwnerDoesntWaitForAHeldRead()
    {
        const auto held = std::make_shared<HeldCall>();
        const auto secondRan = std::make_shared<std::atomic_bool>(false);
        bool doneRan = false;
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(kPlenty);
        owner->calls.read([held] { return held->run(); }, [&](bool) { doneRan = true; });
        owner->calls.read([secondRan] { return secondRan->exchange(true); }, [](bool) {});
        QVERIFY(held->waitUntilStarted());

        QTest::failOnWarning();   // nothing lost, nothing logged
        owner.reset();
        QVERIFY(!held->ended());

        // Someone answers the dialog after all. The call ends after its owner is gone.
        held->release();
        QVERIFY(held->waitUntilEnded());
        QTest::qWait(50);
        QVERIFY(!doneRan);
        QVERIFY(!*secondRan);
    }

    void destroyingTheOwnerDoesntWaitForAHeldSave()
    {
        const auto held = std::make_shared<HeldCall>();
        const auto release = qScopeGuard([held] { held->release(); });
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(1ms);
        owner->calls.write("save a key", [held] { return held->run(); }, [](bool) {});
        QVERIFY(held->waitUntilStarted());

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Keychain.*save a key"));
        owner.reset();
        QVERIFY(!held->ended());
    }

    // The destructor waits only for saves and removals, so a read made after them doesn't run
    // during the wait. If this thread stalls for so long that the save ends before the destructor
    // starts, the read may run, so one round without it is enough. Without the skip, the read runs
    // in every round.
    void aReadStillWaitingDoesntStartOnceTheOwnerIsGoing()
    {
        constexpr int kRounds = 20;
        bool skipped = false;
        for (int i = 0; i < kRounds && !skipped; ++i) {
            const auto save = std::make_shared<HeldCall>();
            const auto readRan = std::make_shared<std::atomic_bool>(false);
            auto owner = std::make_unique<Owner>();
            owner->calls.setQuitWait(kPlenty);
            owner->calls.write("save a key", [save] { return save->run(); }, [](bool) {});
            owner->calls.read([readRan] { return readRan->exchange(true); }, [](bool) {});
            QVERIFY(save->waitUntilStarted());

            const auto releaser = releaseSoon(save);
            owner.reset();
            releaser->wait();
            QVERIFY(save->ended());
            skipped = !*readRan;
        }
        QVERIFY(skipped);
    }

    // The owner is destroyed while its call is ending on the Keychain thread. Mostly for asan. It
    // stops after a few seconds, because on a loaded Mac all the rounds could take minutes.
    void theOwnerCanGoAtTheMomentACallEnds()
    {
        constexpr int kRounds = 2000;
        const QDeadlineTimer limit(5s);
        for (int i = 0; i < kRounds && !limit.hasExpired(); ++i) {
            const auto go = std::make_shared<std::atomic_bool>(false);
            const auto started = std::make_shared<QSemaphore>();
            const auto alive = std::make_shared<bool>(true);   // only this thread uses it
            auto owner = std::make_unique<Owner>();
            owner->calls.read([go, started] {
                started->release();
                while (!*go)
                    std::this_thread::yield();
                return QByteArray(64, 'x');
            }, [alive](const QByteArray &) { QVERIFY(*alive); });
            started->acquire();
            *go = true;
            // Each pass runs the destructor at a different moment around the end of the call.
            for (std::atomic_int spin = (i % 100) * 20; spin > 0; --spin) { }
            owner.reset();
            *alive = false;
            QCoreApplication::processEvents();
        }
    }

    void aSaveThatFinishesInTimeIsKept()
    {
        const auto held = std::make_shared<HeldCall>();
        const auto saved = std::make_shared<std::atomic_bool>(false);
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(kPlenty);
        owner->calls.write("save a key", [held, saved] { return saved->exchange(held->run()); }, [](bool) {});
        QVERIFY(held->waitUntilStarted());

        const auto releaser = releaseSoon(held);
        QTest::failOnWarning();   // nothing was given up
        owner.reset();
        QVERIFY(*saved);
        releaser->wait();
    }

    void aSaveBehindAHeldReadIsDroppedAndLogged()
    {
        const auto held = std::make_shared<HeldCall>();
        const auto saved = std::make_shared<std::atomic_bool>(false);
        auto owner = std::make_unique<Owner>();
        owner->calls.setQuitWait(1ms);
        owner->calls.read([held] { return held->run(); }, [](bool) {});
        owner->calls.write("save a key", [saved] { return saved->exchange(true); }, [](bool) {});
        QVERIFY(held->waitUntilStarted());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Keychain.*save a key"));
        owner.reset();

        held->release();
        QVERIFY(held->waitUntilEnded());
        QTest::qWait(50);
        QVERIFY(!*saved);
    }

    void onlySavesAndRemovalsGivenUpAreLogged()
    {
        const auto held = std::make_shared<HeldCall>();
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
