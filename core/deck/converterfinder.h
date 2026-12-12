#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace visualis {

// A program that can turn a slide deck into PDF (plan 5.7).
struct Converter {
    enum class Kind { None, LibreOffice, PowerPoint };

    Kind kind = Kind::None;
    QString path;      // LibreOffice's soffice, or PowerPoint's .app bundle
    QString version;   // empty when it couldn't be read

    bool found() const { return kind != Kind::None; }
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

// Every call the search makes to the system, so tests can fake an install.
struct ConverterProbe {
    std::function<bool(const QString &path)> isExecutableFile;
    std::function<bool(const QString &path)> isDirectory;
    // The program's path on PATH, or empty.
    std::function<QString(const QString &name)> findOnPath;
    // The program's standard output, or nothing when it didn't finish.
    std::function<std::optional<QByteArray>(const QString &program, const QStringList &args)> run;
    // An app bundle's CFBundleShortVersionString, or empty.
    std::function<QString(const QString &bundle)> bundleVersion;

    // The real system. Setting `cancel` makes a run in progress give up at once.
    static ConverterProbe system(std::shared_ptr<const std::atomic_bool> cancel = {});
};

// How long the search waits for `soffice --version`. A cold start took 4 s on the dev Mac.
inline constexpr int kConverterVersionTimeoutMs = 15000;

// Where LibreOffice's soffice is installed on this platform, in the order searched. PATH comes
// after these.
QStringList libreOfficeLocations();
// Where PowerPoint for Mac is installed; empty on other platforms.
QStringList powerPointLocations();

// "24.8.2.1" from `soffice --version` output such as "LibreOffice 24.8.2.1 ef4f3e7…"; empty
// when the output has no version.
QString parseLibreOfficeVersion(const QByteArray &output);

// Looks for both converters. Runs soffice to read its version, so it may take seconds: call it
// off the GUI thread.
Converters findConverters(const ConverterProbe &probe);

// Runs `program` and returns its standard output once it exits. Returns nothing when it can't
// start, crashes, runs past `timeoutMs`, or `cancel` turns true; then it is killed.
std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel = nullptr);

} // namespace visualis
