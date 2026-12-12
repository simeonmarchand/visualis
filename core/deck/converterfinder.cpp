#include "deck/converterfinder.h"
#include "deck/process.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace visualis {

namespace {

// A cold start of soffice can take seconds.
constexpr int kVersionTimeoutMs = 15000;

QString findSoffice(const ConverterProbe &probe)
{
    for (const QString &path : libreOfficeLocations()) {
        if (probe.isExecutableFile(path))
            return path;
    }
    for (const QString name : {QStringLiteral("soffice"), QStringLiteral("libreoffice")}) {
        if (const QString path = probe.findOnPath(name); !path.isEmpty())
            return path;
    }
    return {};
}

} // namespace

QString Converter::name() const
{
    switch (kind) {
    case Kind::LibreOffice:
        return QStringLiteral("LibreOffice");
    case Kind::PowerPoint:
        return QStringLiteral("PowerPoint");
    case Kind::None:
        break;
    }
    return {};
}

ConverterProbe ConverterProbe::system()
{
    ConverterProbe p;
    p.isExecutableFile = [](const QString &path) {
        const QFileInfo info(path);
        return info.isFile() && info.isExecutable();
    };
    p.isDirectory = [](const QString &path) { return QFileInfo(path).isDir(); };
    p.findOnPath = [](const QString &name) { return QStandardPaths::findExecutable(name); };
    p.run = [](const QString &program, const QStringList &args, const std::atomic_bool &cancel) {
        return runForOutput(program, args, kVersionTimeoutMs, &cancel);
    };
    p.bundleVersion = [](const QString &bundle) {
#ifdef Q_OS_MACOS
        // On macOS, a native-format QSettings file is a property list in XML or binary form.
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
    QStringList locations{QStringLiteral("/usr/lib/libreoffice/program/soffice"),
                          QStringLiteral("/usr/lib64/libreoffice/program/soffice")};
    // LibreOffice's own packages install to /opt/libreoffice<version>.
    const QDir opt(QStringLiteral("/opt"));
    for (const QString &folder : opt.entryList({QStringLiteral("libreoffice*")}, QDir::Dirs, QDir::Name | QDir::Reversed))
        locations << opt.filePath(folder + QStringLiteral("/program/soffice"));
    return locations;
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
    // Development builds print "LibreOfficeDev". Warnings may come before the version line.
    static const QRegularExpression version(QStringLiteral(R"(^LibreOffice\S*\s+(\d+(?:\.\d+)+))"),
                                            QRegularExpression::MultilineOption);
    return version.match(QString::fromUtf8(output)).captured(1);
}

Converters findConverters(const ConverterProbe &probe, const std::atomic_bool &cancel)
{
    Converters found;
    if (const QString soffice = findSoffice(probe); !soffice.isEmpty()) {
        const std::optional<QByteArray> output = probe.run(soffice, {QStringLiteral("--version")}, cancel);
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

} // namespace visualis
