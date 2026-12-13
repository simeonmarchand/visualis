#include "deck/convertercheck.h"
#include "operatorharness.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QtTest>

#include <chrono>
#include <thread>

using namespace visualis;

namespace {

// A probe with LibreOffice in its standard location. When the test passes `release`, `run` waits
// for it, which simulates a slow `soffice --version`.
ConverterProbe libreOfficeInstalled(QSemaphore *release = nullptr, std::atomic_int *runs = nullptr)
{
    const QString soffice = libreOfficeLocations().constFirst();
    ConverterProbe p;
    p.isExecutableFile = [soffice](const QString &path) { return path == soffice; };
    p.run = [release, runs](const QString &, const QStringList &, const std::atomic_bool &) -> std::optional<QByteArray> {
        if (runs)
            ++*runs;
        if (release)
            release->acquire();
        return QByteArray("LibreOffice 24.8.2.1 ef4f3e7\n");
    };
    return p;
}

// `p` with PowerPoint for Mac installed in its standard location.
ConverterProbe withPowerPoint(ConverterProbe p)
{
    const QString bundle = powerPointLocations().constFirst();
    p.isDirectory = [bundle](const QString &path) { return path == bundle; };
    p.bundleVersion = [](const QString &) { return QStringLiteral("16.80"); };
    return p;
}

} // namespace

// Tests ConverterCheck (#342), which runs the converter search for QML off the GUI thread.
class ConverterCheckTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        m_engine.reset();
        ConverterCheck::setQmlProbe(std::nullopt);
    }

    // File > Import PowerPoint… opens the dialog. With no converter, the dialog says what to install.
    void importPowerPointWithNothingInstalledPromptsToInstallLibreOffice()
    {
        ConverterCheck::setQmlProbe(ConverterProbe{});   // nothing installed
        QVERIFY(initHarness());
        QQuickWindow *window = loadOperatorWindow();
        QObject *action = window->findChild<QObject *>("importPowerPointAction");
        QObject *dialog = window->findChild<QObject *>("converterDialog");
        QVERIFY(action && dialog);
        QVERIFY(!dialog->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(item(window, "converterMissing")->isVisible());
        const QString missing = item(window, "converterMissing")->property("text").toString();
        QVERIFY(missing.contains("LibreOffice"));
        QVERIFY(missing.contains("PDF"));   // a PDF of the deck imports without it (#494)
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Import PowerPoint"));
        QVERIFY(item(window, "downloadLibreOffice")->isVisible());
    }

    // When LibreOffice is found, the dialog names it and says where decks are added (#494).
    void importPowerPointWithLibreOfficeSaysWhereToAddDecks()
    {
        ConverterCheck::setQmlProbe(libreOfficeInstalled());
        QVERIFY(initHarness());
        QQuickWindow *window = loadOperatorWindow();
        QObject *action = window->findChild<QObject *>("importPowerPointAction");
        QObject *dialog = window->findChild<QObject *>("converterDialog");
        QVERIFY(action && dialog);

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(item(window, "converterFound")->isVisible());
        const QString found = item(window, "converterFound")->property("text").toString();
        QVERIFY2(found.contains("LibreOffice 24.8.2.1") && found.contains("Keynote"), qPrintable(found));
        QVERIFY(!item(window, "converterMissing")->isVisible());
        QVERIFY(!item(window, "downloadLibreOffice")->isVisible());
        // This uses the exact name of the + menu item, so renaming that item fails this test.
        QObject *addPresentation = window->findChild<QObject *>("addPresentation");
        QVERIFY(addPresentation);
        QQuickItem *howToAdd = item(window, "converterHowToAdd");
        QVERIFY(howToAdd && howToAdd->isVisible());
        QVERIFY(howToAdd->property("text").toString().contains(addPresentation->property("text").toString()));
    }

    // soffice may take seconds, so search() returns at once and the result arrives later.
    void searchDoesntWaitForTheConverter()
    {
        QSemaphore release;
        ConverterCheck check(libreOfficeInstalled(&release));
        QCOMPARE(check.status(), ConverterCheck::NotSearched);

        QSignalSpy changed(&check, &ConverterCheck::changed);
        QElapsedTimer t;
        t.start();
        check.search();
        QVERIFY(t.elapsed() < 1000);
        QCOMPARE(check.status(), ConverterCheck::Searching);
        QCOMPARE(changed.count(), 1);

        release.release();
        QTRY_COMPARE(check.status(), ConverterCheck::Found);
        QCOMPARE(check.name(), QStringLiteral("LibreOffice"));
        QCOMPARE(check.version(), QStringLiteral("24.8.2.1"));
        QCOMPARE(check.path(), libreOfficeLocations().constFirst());
        QCOMPARE(changed.count(), 2);
    }

    // Choosing Import again while a search runs doesn't start a second soffice.
    void aSearchWhileOneRunsIsIgnored()
    {
        QSemaphore release;
        std::atomic_int runs = 0;
        ConverterCheck check(libreOfficeInstalled(&release, &runs));
        check.search();
        check.search();
        release.release(2);
        QTRY_COMPARE(check.status(), ConverterCheck::Found);
        QCOMPARE(runs.load(), 1);
    }

    // Deck import drives only LibreOffice until #485, so PowerPoint alone isn't a converter yet.
    void powerPointAloneIsMissing()
    {
        if (powerPointLocations().isEmpty())
            QSKIP("PowerPoint is searched for only on macOS");
        ConverterCheck check(withPowerPoint(ConverterProbe{}));
        check.search();
        QTRY_COMPARE(check.status(), ConverterCheck::Missing);
        QVERIFY(check.name().isEmpty());
    }

    void withPowerPointAndLibreOfficeItNamesLibreOffice()
    {
        if (powerPointLocations().isEmpty())
            QSKIP("PowerPoint is searched for only on macOS");
        ConverterCheck check(withPowerPoint(libreOfficeInstalled()));
        check.search();
        QTRY_COMPARE(check.status(), ConverterCheck::Found);
        QCOMPARE(check.name(), QStringLiteral("LibreOffice"));
        QCOMPARE(check.path(), libreOfficeLocations().constFirst());
    }

    void nothingInstalledIsMissing()
    {
        ConverterCheck check{ConverterProbe{}};
        check.search();
        QTRY_COMPARE(check.status(), ConverterCheck::Missing);
        QVERIFY(check.name().isEmpty());
    }

    // Quitting during a search kills soffice instead of waiting for its timeout.
    void destroyingItMidSearchCancelsTheConverter()
    {
        std::atomic_bool running = false;
        ConverterProbe p;
        p.isExecutableFile = [](const QString &path) { return path == libreOfficeLocations().constFirst(); };
        p.run = [&running](const QString &, const QStringList &, const std::atomic_bool &cancel) -> std::optional<QByteArray> {
            running = true;
            for (QDeadlineTimer deadline(60000); !cancel && !deadline.hasExpired();)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return std::nullopt;
        };
        auto check = std::make_unique<ConverterCheck>(p);
        check->search();
        QTRY_VERIFY(running.load());
        QElapsedTimer t;
        t.start();
        check.reset();
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }
};

QTEST_MAIN(ConverterCheckTest)
#include "tst_convertercheck.moc"
