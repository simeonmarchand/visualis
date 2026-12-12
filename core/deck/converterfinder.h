#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>

namespace visualis {

// A program that can convert a slide deck to PDF (plan 5.7).
struct Converter {
    enum class Kind { None, LibreOffice, PowerPoint };

    Kind kind = Kind::None;
    QString path;      // LibreOffice's soffice, or PowerPoint's .app bundle
    QString version;   // empty when it couldn't be read

    bool found() const { return kind != Kind::None; }
    // "LibreOffice" or "PowerPoint", shown in messages. Empty when there is no converter.
    QString name() const;
};

// The installed converters. The search reports both, so conversion can fall back to LibreOffice
// when PowerPoint is installed but can't be automated.
struct Converters {
    Converter libreOffice;
    Converter powerPoint;

    // PowerPoint for Mac when it's installed, because its output matches the original deck most
    // closely (plan 5.7). Otherwise LibreOffice, or none.
    Converter preferred() const { return powerPoint.found() ? powerPoint : libreOffice; }
};

// Every system call the search makes, so tests can fake an install. A default-constructed probe
// reports nothing installed.
struct ConverterProbe {
    std::function<bool(const QString &path)> isExecutableFile = [](const QString &) { return false; };
    std::function<bool(const QString &path)> isDirectory = [](const QString &) { return false; };
    // The program's path on PATH, or empty.
    std::function<QString(const QString &name)> findOnPath = [](const QString &) { return QString(); };
    // The program's standard output, or nothing when the program didn't finish. Stops waiting
    // once `cancel` turns true.
    std::function<std::optional<QByteArray>(const QString &program, const QStringList &args,
                                            const std::atomic_bool &cancel)>
        run = [](const QString &, const QStringList &, const std::atomic_bool &) { return std::optional<QByteArray>(); };
    // An app bundle's CFBundleShortVersionString, or empty.
    std::function<QString(const QString &bundle)> bundleVersion = [](const QString &) { return QString(); };

    // Calls the real system.
    static ConverterProbe system();
};

// The standard soffice locations on this platform, in search order. The search checks PATH after
// these.
QStringList libreOfficeLocations();
// PowerPoint for Mac's install locations. Empty on other platforms.
QStringList powerPointLocations();

// Returns "24.8.2.1" from `soffice --version` output such as "LibreOffice 24.8.2.1 ef4f3e7…".
// Returns empty when the output has no version.
QString parseLibreOfficeVersion(const QByteArray &output);

// Looks for both converters. It runs soffice to read the version, which may take seconds, so call
// it off the GUI thread. Setting `cancel` makes it return at once, without a version.
Converters findConverters(const ConverterProbe &probe, const std::atomic_bool &cancel);

} // namespace visualis
