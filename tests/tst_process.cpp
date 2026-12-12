#include "childprocess.h"
#include "deck/process.h"

#include <QElapsedTimer>
#include <QtTest>

#include <chrono>
#include <cstdio>
#include <thread>

using namespace visualis;

// Tests runForOutput (#342), which runs a converter such as soffice and kills it when it hangs or
// the caller cancels. The test binary acts as the converter.
class ProcessTest : public QObject
{
    Q_OBJECT

private slots:
    void runForOutputReturnsWhatTheProgramPrinted()
    {
        const auto output = runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "print"}, 10000);
        QVERIFY(output);
        QCOMPARE(output->trimmed(), QByteArray("LibreOffice 7.6.4.1 e19e193f88cd"));
    }

    void runForOutputReturnsNothingForAMissingProgram()
    {
        QVERIFY(!runForOutput("/nonexistent/soffice", {"--version"}, 10000));
    }

    // runForOutput kills a hung converter, so a search or conversion always finishes.
    void runForOutputGivesUpOnAProgramThatHangs()
    {
        QElapsedTimer t;
        t.start();
        QVERIFY(!runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "hang"}, 500));
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A broken program that prints without end is stopped before it fills memory.
    void runForOutputGivesUpOnAProgramThatFloodsItsOutput()
    {
        QElapsedTimer t;
        t.start();
        QVERIFY(!runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "flood"}, 60000));
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
    }

    // Quitting during a search must not wait for the timeout.
    void runForOutputStopsWhenCancelled()
    {
        std::atomic_bool cancel = false;
        std::thread canceller([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            cancel = true;
        });
        QElapsedTimer t;
        t.start();
        const auto output = runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "hang"}, 60000, &cancel);
        canceller.join();
        QVERIFY(!output);
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }
};

// Child process mode. Acts as a fake soffice that prints its version, prints without end, or
// never exits.
static int fakeProgram(char **argv)
{
    if (qstrcmp(argv[2], "print") == 0) {
        std::fputs("LibreOffice 7.6.4.1 e19e193f88cd\n", stdout);
        return 0;
    }
    if (qstrcmp(argv[2], "flood") == 0) {
        const QByteArray line(1023, 'x');
        for (;;) {
            if (std::fputs((line + '\n').constData(), stdout) < 0)
                return 1;   // the parent stopped reading
        }
    }
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}

CHILDPROCESS_TEST_MAIN(ProcessTest, QTEST_QAPP_SETUP(QCoreApplication), "--fake-program", 1, fakeProgram)
#include "tst_process.moc"
