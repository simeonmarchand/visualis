#include "deck/convertercheck.h"
#include "operatorharness.h"

#include <QElapsedTimer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

namespace {

// LibreOffice in its standard place. `run` waits for `release` when one is given, standing in
// for a slow `soffice --version`.
ConverterProbe libreOfficeInstalled(QSemaphore *release = nullptr, std::atomic_int *runs = nullptr)
{
    const QString soffice = libreOfficeLocations().constFirst();
    ConverterProbe p;
    p.isExecutableFile = [soffice](const QString &path) { return path == soffice; };
    p.isDirectory = [](const QString &) { return false; };
    p.findOnPath = [](const QString &) { return QString(); };
    p.run = [release, runs](const QString &, const QStringList &) -> std::optional<QByteArray> {
        if (runs)
            ++*runs;
        if (release)
            release->acquire();
        return QByteArray("LibreOffice 24.8.2.1 ef4f3e7\n");
    };
    p.bundleVersion = [](const QString &) { return QString(); };
    return p;
}

ConverterProbe nothingInstalled()
{
    ConverterProbe p;
    p.isExecutableFile = [](const QString &) { return false; };
    p.isDirectory = [](const QString &) { return false; };
    p.findOnPath = [](const QString &) { return QString(); };
    p.run = [](const QString &, const QStringList &) { return std::optional<QByteArray>(); };
    p.bundleVersion = [](const QString &) { return QString(); };
    return p;
}

} // namespace

// ConverterCheck (#342): the converter search for QML, run off the GUI thread.
class ConverterCheckTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        m_engine.reset();
        ConverterCheck::setQmlProbe(std::nullopt);
    }

    // The entry point: File > Import PowerPoint… With no converter, it says what to install.
    void importPowerPointWithNothingInstalledPromptsToInstallLibreOffice()
    {
        ConverterCheck::setQmlProbe(nothingInstalled());
        QVERIFY(initHarness());
        QQuickWindow *window = loadOperatorWindow();
        QObject *action = window->findChild<QObject *>("importPowerPointAction");
        QObject *dialog = window->findChild<QObject *>("converterDialog");
        QVERIFY(action && dialog);
        QVERIFY(!dialog->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(item(window, "converterMissing")->isVisible());
        QVERIFY(item(window, "converterMissing")->property("text").toString().contains("LibreOffice"));
        QVERIFY(item(window, "downloadLibreOffice")->isVisible());
    }

    // The search may wait seconds on soffice, so search() returns at once and the result
    // arrives later.
    void searchDoesntWaitForTheConverter()
    {
        QSemaphore release;
        ConverterCheck check(libreOfficeInstalled(&release));
        QVERIFY(!check.searching());
        QVERIFY(!check.found());

        QSignalSpy changed(&check, &ConverterCheck::changed);
        QElapsedTimer t;
        t.start();
        check.search();
        QVERIFY(t.elapsed() < 1000);
        QVERIFY(check.searching());
        QVERIFY(!check.found());
        QCOMPARE(changed.count(), 1);

        release.release();
        QTRY_VERIFY(!check.searching());
        QVERIFY(check.found());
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
        QTRY_VERIFY(!check.searching());
        QCOMPARE(runs.load(), 1);
    }
};

QTEST_MAIN(ConverterCheckTest)
#include "tst_convertercheck.moc"
