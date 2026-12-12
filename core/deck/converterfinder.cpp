#include "deck/converterfinder.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace visualis {

ConverterProbe ConverterProbe::system(std::shared_ptr<const std::atomic_bool> cancel)
{
    ConverterProbe p;
    p.isExecutableFile = [](const QString &path) {
        const QFileInfo info(path);
        return info.isFile() && info.isExecutable();
    };
    p.isDirectory = [](const QString &path) { return QFileInfo(path).isDir(); };
    p.findOnPath = [](const QString &name) { return QStandardPaths::findExecutable(name); };
    p.run = [cancel](const QString &program, const QStringList &args) {
        return runForOutput(program, args, kConverterVersionTimeoutMs, cancel.get());
    };
    p.bundleVersion = [](const QString &bundle) {
#ifdef Q_OS_MACOS
        // On macOS a native-format QSettings file is a property list, XML or binary.
        const QSettings info(bundle + QStringLiteral("/Contents/Info.plist"), QSettings::NativeFormat);
        return info.value(QStringLiteral("CFBundleShortVersionString")).toString();
#else
        Q_UNUSED(bundle)
        return QString();
#endif
    };
    return p;
}

QStringList libreOfficeLocations()
{
#if defined(Q_OS_MACOS)
    const QString inBundle = QStringLiteral("/LibreOffice.app/Contents/MacOS/soffice");
    return {QStringLiteral("/Applications") + inBundle, QDir::homePath() + QStringLiteral("/Applications") + inBundle};
#elif defined(Q_OS_WIN)
    return {QStringLiteral("C:/Program Files/LibreOffice/program/soffice.exe"),
            QStringLiteral("C:/Program Files (x86)/LibreOffice/program/soffice.exe")};
#else
    return {QStringLiteral("/usr/lib/libreoffice/program/soffice"), QStringLiteral("/usr/lib64/libreoffice/program/soffice"),
            QStringLiteral("/opt/libreoffice/program/soffice")};
#endif
}

QStringList powerPointLocations()
{
#if defined(Q_OS_MACOS)
    const QString bundle = QStringLiteral("/Applications/Microsoft PowerPoint.app");
    return {bundle, QDir::homePath() + bundle};
#else
    return {};
#endif
}

QString parseLibreOfficeVersion(const QByteArray &output)
{
    // "LibreOfficeDev" for development builds. Warnings may come before the line.
    static const QRegularExpression version(QStringLiteral(R"(^LibreOffice\S*\s+(\d+(?:\.\d+)+))"),
                                            QRegularExpression::MultilineOption);
    return version.match(QString::fromUtf8(output)).captured(1);
}

Converters findConverters(const ConverterProbe &probe)
{
    Converters found;
    QString soffice;
    for (const QString &path : libreOfficeLocations()) {
        if (probe.isExecutableFile(path)) {
            soffice = path;
            break;
        }
    }
    for (const QString name : {QStringLiteral("soffice"), QStringLiteral("libreoffice")}) {
        if (soffice.isEmpty())
            soffice = probe.findOnPath(name);
    }
    if (!soffice.isEmpty()) {
        const std::optional<QByteArray> output = probe.run(soffice, {QStringLiteral("--version")});
        found.libreOffice = {Converter::Kind::LibreOffice, soffice, output ? parseLibreOfficeVersion(*output) : QString()};
    }
    for (const QString &bundle : powerPointLocations()) {
        if (probe.isDirectory(bundle)) {
            found.powerPoint = {Converter::Kind::PowerPoint, bundle, probe.bundleVersion(bundle)};
            break;
        }
    }
    return found;
}

std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel)
{
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(program, args);
    // Short waits, so a cancel is seen within one of them.
    constexpr int kStepMs = 50;
    const QDeadlineTimer deadline(timeoutMs);
    while (!process.waitForFinished(kStepMs)) {
        if (process.state() == QProcess::NotRunning)   // it never started
            return std::nullopt;
        if (deadline.hasExpired() || (cancel && cancel->load())) {
            process.kill();
            process.waitForFinished(1000);
            return std::nullopt;
        }
    }
    if (process.exitStatus() != QProcess::NormalExit)
        return std::nullopt;
    return process.readAllStandardOutput();
}

} // namespace visualis
