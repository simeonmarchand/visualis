#include "deck/converterfinder.h"

#include <QHash>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

// A fake system with nothing installed until a test installs something.
struct FakeSystem {
    QSet<QString> executables;
    QSet<QString> directories;
    QHash<QString, QString> onPath;              // name → path
    QHash<QString, QByteArray> versionOutput;    // program → what `--version` prints
    QHash<QString, QString> bundleVersions;      // .app → version
    QStringList ran;

    ConverterProbe probe()
    {
        ConverterProbe p;
        p.isExecutableFile = [this](const QString &path) { return executables.contains(path); };
        p.isDirectory = [this](const QString &path) { return directories.contains(path); };
        p.findOnPath = [this](const QString &name) { return onPath.value(name); };
        p.run = [this](const QString &program, const QStringList &args, const std::atomic_bool &) -> std::optional<QByteArray> {
            ran << program + ' ' + args.join(' ');
            if (!versionOutput.contains(program))
                return std::nullopt;
            return versionOutput.value(program);
        };
        p.bundleVersion = [this](const QString &bundle) { return bundleVersions.value(bundle); };
        return p;
    }

    Converters find()
    {
        const std::atomic_bool notCancelled = false;
        return findConverters(probe(), notCancelled);
    }
};

} // namespace

// Tests the search for a slide deck converter (#342, plan 5.7).
class ConverterFinderTest : public QObject
{
    Q_OBJECT

private slots:
    void libreOfficeInAStandardPlaceIsFoundWithItsVersion()
    {
        QVERIFY(!libreOfficeLocations().isEmpty());
        const QString soffice = libreOfficeLocations().constLast();
        FakeSystem system;
        system.executables << soffice;
        system.versionOutput[soffice] = "LibreOffice 24.8.2.1 ef4f3e7b0d5d0a6b0e0f\n";

        const Converter found = system.find().preferred();
        QCOMPARE(found.kind, Converter::Kind::LibreOffice);
        QCOMPARE(found.path, soffice);
        QCOMPARE(found.version, QStringLiteral("24.8.2.1"));
        QCOMPARE(found.name(), QStringLiteral("LibreOffice"));
        QCOMPARE(system.ran, QStringList{soffice + " --version"});
    }

    // An app launched from the Finder gets a short PATH, so the search checks the standard
    // locations first.
    void aStandardPlaceWinsOverPath()
    {
        const QString soffice = libreOfficeLocations().constFirst();
        FakeSystem system;
        system.executables << soffice << "/somewhere/bin/soffice";
        system.onPath["soffice"] = "/somewhere/bin/soffice";
        QCOMPARE(system.find().libreOffice.path, soffice);
    }

    void libreOfficeOnlyOnPathIsFound_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("soffice") << "soffice";
        QTest::newRow("libreoffice") << "libreoffice";   // what some Linux packages put on PATH
    }

    void libreOfficeOnlyOnPathIsFound()
    {
        QFETCH(QString, name);
        FakeSystem system;
        system.onPath[name] = "/somewhere/bin/" + name;
        system.versionOutput["/somewhere/bin/" + name] = "LibreOffice 7.6.4.1 e19e193f88cd6c\n";

        const Converter found = system.find().preferred();
        QCOMPARE(found.kind, Converter::Kind::LibreOffice);
        QCOMPARE(found.path, "/somewhere/bin/" + name);
        QCOMPARE(found.version, QStringLiteral("7.6.4.1"));
    }

    // PowerPoint's output matches the original deck most closely, so the search picks it whenever
    // it's installed (plan 5.7). The search still reports LibreOffice as a fallback.
    void powerPointIsPreferredWhenInstalled()
    {
        if (powerPointLocations().isEmpty())
            QSKIP("PowerPoint for Mac is only looked for on macOS");
        const QString bundle = powerPointLocations().constLast();
        const QString soffice = libreOfficeLocations().constFirst();
        FakeSystem system;
        system.directories << bundle;
        system.bundleVersions[bundle] = "16.89";
        system.executables << soffice;
        system.versionOutput[soffice] = "LibreOffice 24.8.2.1 ef4f3e7\n";

        const Converters found = system.find();
        QCOMPARE(found.preferred().kind, Converter::Kind::PowerPoint);
        QCOMPARE(found.preferred().path, bundle);
        QCOMPARE(found.preferred().version, QStringLiteral("16.89"));
        QCOMPARE(found.preferred().name(), QStringLiteral("PowerPoint"));
        QCOMPARE(found.libreOffice.path, soffice);
    }

    // A LibreOffice whose version can't be read still counts as a converter. The version is only
    // for display.
    void aLibreOfficeWithAnUnreadableVersionIsStillFound_data()
    {
        QTest::addColumn<bool>("runs");
        QTest::addColumn<QByteArray>("output");
        QTest::newRow("didn't finish") << false << QByteArray();
        QTest::newRow("printed nothing") << true << QByteArray();
        QTest::newRow("printed something else") << true << QByteArray("Segmentation fault\n");
    }

    void aLibreOfficeWithAnUnreadableVersionIsStillFound()
    {
        QFETCH(bool, runs);
        QFETCH(QByteArray, output);
        const QString soffice = libreOfficeLocations().constFirst();
        FakeSystem system;
        system.executables << soffice;
        if (runs)
            system.versionOutput[soffice] = output;

        const Converter found = system.find().preferred();
        QCOMPARE(found.kind, Converter::Kind::LibreOffice);
        QCOMPARE(found.path, soffice);
        QVERIFY(found.version.isEmpty());
    }

    // The search skips a standard location that isn't an executable file, such as a folder left by
    // a partly removed install.
    void nothingInstalledFindsNoConverter()
    {
        FakeSystem system;
        system.directories << libreOfficeLocations().constFirst();   // a folder, not a program
        const Converters found = system.find();
        QVERIFY(!found.preferred().found());
        QVERIFY(!found.libreOffice.found());
        QVERIFY(!found.powerPoint.found());
        QVERIFY(found.preferred().name().isEmpty());
        QVERIFY(system.ran.isEmpty());
    }

    void theVersionIsReadFromSofficeOutput_data()
    {
        QTest::addColumn<QByteArray>("output");
        QTest::addColumn<QString>("version");
        QTest::newRow("release") << QByteArray("LibreOffice 24.8.2.1 ef4f3e7b0d5d0a6b\n") << "24.8.2.1";
        QTest::newRow("development build") << QByteArray("LibreOfficeDev 25.2.0.0.alpha0 4b5e1\n") << "25.2.0.0";
        QTest::newRow("Linux package") << QByteArray("LibreOffice 7.3.7.2 30(Build:2)\n") << "7.3.7.2";
        QTest::newRow("after a warning")
            << QByteArray("Warning: failed to launch javaldx - java may not function correctly\nLibreOffice 7.6.4.1 e19e\n")
            << "7.6.4.1";
        QTest::newRow("Windows line ends") << QByteArray("LibreOffice 24.2.7.2 ee3885\r\n") << "24.2.7.2";
        QTest::newRow("no version") << QByteArray("LibreOffice\n") << "";
        QTest::newRow("another program") << QByteArray("OpenOffice 4.1.15\n") << "";
        QTest::newRow("not text") << QByteArray("\xff\xfe\x00\x01", 4) << "";
    }

    void theVersionIsReadFromSofficeOutput()
    {
        QFETCH(QByteArray, output);
        QFETCH(QString, version);
        QCOMPARE(parseLibreOfficeVersion(output), version);
    }

    // Runs the real system calls against a synthetic install in a temporary folder.
    void theSystemProbeChecksFilesAndReadsABundleVersion()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ConverterProbe probe = ConverterProbe::system();
#ifdef Q_OS_WIN
        QFile program(dir.filePath("soffice.exe"));   // Windows decides by the extension
#else
        QFile program(dir.filePath("soffice"));
#endif
        QVERIFY(program.open(QIODevice::WriteOnly));
        program.close();
        QVERIFY(!probe.isExecutableFile(program.fileName()));
        QVERIFY(program.setPermissions(program.permissions() | QFile::ExeOwner | QFile::ExeUser));
        QVERIFY(probe.isExecutableFile(program.fileName()));
        QVERIFY(!probe.isExecutableFile(dir.path()));
        QVERIFY(!probe.isExecutableFile(dir.filePath("missing")));
        QVERIFY(probe.isDirectory(dir.path()));
        QVERIFY(!probe.isDirectory(program.fileName()));

#ifdef Q_OS_MACOS
        const QString bundle = dir.filePath("Microsoft PowerPoint.app");
        QVERIFY(QDir().mkpath(bundle + "/Contents"));
        QFile plist(bundle + "/Contents/Info.plist");
        QVERIFY(plist.open(QIODevice::WriteOnly));
        plist.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                    "<plist version=\"1.0\"><dict>\n"
                    "<key>CFBundleIdentifier</key><string>com.microsoft.Powerpoint</string>\n"
                    "<key>CFBundleShortVersionString</key><string>16.89</string>\n"
                    "</dict></plist>\n");
        plist.close();
        QCOMPARE(probe.bundleVersion(bundle), QStringLiteral("16.89"));
        QVERIFY(probe.bundleVersion(dir.filePath("Missing.app")).isEmpty());
#endif
    }

    void powerPointLocationsAreOnlyOnMac()
    {
#ifdef Q_OS_MACOS
        QCOMPARE(powerPointLocations().constFirst(), QStringLiteral("/Applications/Microsoft PowerPoint.app"));
#else
        QVERIFY(powerPointLocations().isEmpty());
#endif
    }
};

QTEST_GUILESS_MAIN(ConverterFinderTest)
#include "tst_converterfinder.moc"
