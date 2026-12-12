#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>

namespace visualis {

// A program that can turn a slide deck into PDF (plan 5.7).
struct Converter {
    enum class Kind { None, LibreOffice, PowerPoint };

    Kind kind = Kind::None;
    QString path;      // LibreOffice's soffice, or PowerPoint's .app bundle
    QString version;   // empty when it couldn't be read

    bool found() const { return kind != Kind::None; }
    // "LibreOffice" or "PowerPoint", for messages; empty for none.
    QString name() const;
};

// The converters installed. Both are reported, so conversion can still fall back to LibreOffice
// when PowerPoint is there but can't be driven.
struct Converters {
    Converter libreOffice;
    Converter powerPoint;

    // PowerPoint for Mac when it's installed, since its output is the most faithful (plan 5.7);
    // else LibreOffice; else none.
    Converter preferred() const { return powerPoint.found() ? powerPoint : libreOffice; }
};

// Every call the search makes to the system, so tests can fake an install. A default one is a
// system with nothing installed.
struct ConverterProbe {
    std::function<bool(const QString &path)> isExecutableFile = [](const QString &) { return false; };
    std::function<bool(const QString &path)> isDirectory = [](const QString &) { return false; };
    // The program's path on PATH, or empty.
    std::function<QString(const QString &name)> findOnPath = [](const QString &) { return QString(); };
    // The program's standard output, or nothing when it didn't finish. Gives up once `cancel`
    // turns true.
    std::function<std::optional<QByteArray>(const QString &program, const QStringList &args,
                                            const std::atomic_bool &cancel)>
        run = [](const QString &, const QStringList &, const std::atomic_bool &) { return std::optional<QByteArray>(); };
    // An app bundle's CFBundleShortVersionString, or empty.
    std::function<QString(const QString &bundle)> bundleVersion = [](const QString &) { return QString(); };

    // The real system.
    static ConverterProbe system();
};

// Where LibreOffice's soffice is installed on this platform, in the order searched. PATH comes
// after these.
QStringList libreOfficeLocations();
// Where PowerPoint for Mac is installed; empty on other platforms.
QStringList powerPointLocations();

// "24.8.2.1" from `soffice --version` output such as "LibreOffice 24.8.2.1 ef4f3e7…"; empty
// when the output has no version.
QString parseLibreOfficeVersion(const QByteArray &output);

// Looks for both converters. Runs soffice to read its version, so it may take seconds: call it
// off the GUI thread. Setting `cancel` makes it finish at once, without a version.
Converters findConverters(const ConverterProbe &probe, const std::atomic_bool &cancel);

} // namespace visualis
