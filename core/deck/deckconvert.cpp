#include "deck/deckconvert.h"
#include "deck/process.h"
#include "media/mediafiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

namespace visualis {

bool isDeckFile(const QString &fileName)
{
    static const QStringList kExtensions{QStringLiteral("pptx"), QStringLiteral("pptm"), QStringLiteral("ppsx"),
                                         QStringLiteral("ppt"),  QStringLiteral("pps"),  QStringLiteral("key"),
                                         QStringLiteral("odp")};
    return kExtensions.contains(QFileInfo(fileName).suffix(), Qt::CaseInsensitive);
}

QStringList libreOfficeFontFolders(const QString &soffice)
{
    // soffice is <bundle>/Contents/MacOS/soffice, or a link to it. Its fonts are in
    // <bundle>/Contents/Resources/fonts.
    const QString real = QFileInfo(soffice).canonicalFilePath();
    const QString ownFonts = QDir::cleanPath(QFileInfo(real.isEmpty() ? soffice : real).absolutePath()
                                             + QStringLiteral("/../Resources/fonts"));
    return {QStringLiteral("/System/Library/Fonts"), QStringLiteral("/Library/Fonts"),
            QDir::homePath() + QStringLiteral("/Library/Fonts"), ownFonts};
}

namespace {

// Fontconfig's name for the weight nearest `weight` (100 to 900, as CSS counts).
QLatin1StringView fontconfigWeight(int weight)
{
    static constexpr QLatin1StringView kNames[]{
        QLatin1StringView("thin"),   QLatin1StringView("extralight"), QLatin1StringView("light"),
        QLatin1StringView("regular"), QLatin1StringView("medium"),    QLatin1StringView("semibold"),
        QLatin1StringView("bold"),   QLatin1StringView("extrabold"),  QLatin1StringView("black"),
    };
    return kNames[std::clamp((weight + 50) / 100, 1, 9) - 1];
}

} // namespace

QByteArray libreOfficeFontsConfig(const QString &soffice, const QString &cacheFolder, const QList<FontRule> &rules)
{
    QString body;   // folders, then rules
    for (const QString &folder : libreOfficeFontFolders(soffice))
        body += QStringLiteral("  <dir>%1</dir>\n").arg(folder.toHtmlEscaped());
    const auto assign = [](const QString &name, const QString &value) {
        return QStringLiteral(R"(<edit name="%1" mode="assign" binding="strong">%2</edit>)").arg(name, value);
    };
    for (const FontRule &rule : rules) {
        body += QStringLiteral(R"(  <match target="pattern"><test name="family"><string>%1</string></test>)")
                    .arg(rule.name.toHtmlEscaped())
                + assign(QStringLiteral("family"), QStringLiteral("<string>%1</string>").arg(rule.face.family.toHtmlEscaped()))
                + assign(QStringLiteral("weight"), QStringLiteral("<const>%1</const>").arg(fontconfigWeight(rule.face.weight)))
                + (rule.face.italic ? assign(QStringLiteral("slant"), QStringLiteral("<const>italic</const>")) : QString())
                + QStringLiteral("</match>\n");
    }
    return QStringLiteral(R"(<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
%1  <match target="pattern">
    <edit name="family" mode="append" binding="weak"><string>Helvetica Neue</string></edit>
  </match>
  <cachedir>%2</cachedir>
</fontconfig>
)")
        .arg(body, cacheFolder.toHtmlEscaped())
        .toUtf8();
}

namespace {

PdfConversion failed(DeckFailure failure, const QString &error)
{
    return {QString(), failure, error};
}

// The first line LibreOffice printed, for the error message.
QString firstLine(const QByteArray &output)
{
    for (const QByteArray &line : output.split('\n')) {
        if (const QString text = QString::fromUtf8(line).trimmed(); !text.isEmpty())
            return text;
    }
    return {};
}

} // namespace

PdfConversion convertToPdf(const QString &soffice, const QString &deck, const QString &workFolder,
                           const PdfOptions &options, const std::atomic_bool *cancel)
{
    const QString name = QFileInfo(deck).fileName();
    if (!isDeckFile(name))
        return failed(DeckFailure::NotADeck, QStringLiteral("\"%1\" isn't a presentation. Visualis converts "
                                                             "PowerPoint, Keynote, and OpenDocument decks.").arg(name));

    // Checked before opening: a FIFO, or a file in iCloud that isn't downloaded, would block the
    // copy past any cancel (#115).
    if (const QString blocks = readWouldBlock(deck); !blocks.isEmpty())
        return failed(DeckFailure::Unreadable, QStringLiteral("Couldn't read \"%1\": %2.").arg(name, blocks));
    if (!QFileInfo::exists(deck))
        return failed(DeckFailure::Unreadable, QStringLiteral("\"%1\" couldn't be found.").arg(name));
    const QDir work(workFolder);
    const QString copy = work.filePath(QStringLiteral("deck.") + QFileInfo(deck).suffix().toLower());
    if (QFile source(deck); !source.copy(copy))
        return failed(DeckFailure::Unreadable, QStringLiteral("Couldn't read \"%1\": %2").arg(name, source.errorString()));

    const QString outFolder = work.filePath(QStringLiteral("pdf"));
    const QStringList args{QStringLiteral("--headless"),
                           QStringLiteral("--norestore"),
                           QStringLiteral("-env:UserInstallation=")
                               + QUrl::fromLocalFile(work.filePath(QStringLiteral("profile"))).toString(QUrl::FullyEncoded),
                           QStringLiteral("--convert-to"),
                           QStringLiteral("pdf"),
                           QStringLiteral("--outdir"),
                           outFolder,
                           copy};
    ProgramOptions program{.timeoutMs = options.timeoutMs, .cancel = cancel, .withErrors = true};
#ifdef Q_OS_MACOS
    const QString fontsConfig = work.filePath(QStringLiteral("fonts.conf"));
    QFile config(fontsConfig);
    if (!config.open(QIODevice::WriteOnly) || config.write(libreOfficeFontsConfig(soffice, options.fontCacheFolder)) < 0)
        return failed(DeckFailure::ConverterFailed, QStringLiteral("Couldn't prepare LibreOffice: %1").arg(config.errorString()));
    config.close();
    program.environment.insert(QStringLiteral("FONTCONFIG_FILE"), fontsConfig);
#endif

    const ProgramRun run = runProgram(soffice, args, program);
    switch (run.outcome) {
    case ProgramRun::Outcome::Finished:
        break;
    case ProgramRun::Outcome::FailedToStart:
        return failed(DeckFailure::ConverterFailed, QStringLiteral("LibreOffice couldn't be started (%1).").arg(soffice));
    case ProgramRun::Outcome::Crashed:
        return failed(DeckFailure::ConverterFailed, QStringLiteral("LibreOffice crashed while converting \"%1\".").arg(name));
    case ProgramRun::Outcome::TimedOut:
        return failed(DeckFailure::TimedOut, QStringLiteral("LibreOffice took more than %1 seconds to convert \"%2\" "
                                                            "and was stopped.").arg(options.timeoutMs / 1000).arg(name));
    case ProgramRun::Outcome::Cancelled:
        return failed(DeckFailure::Cancelled, QStringLiteral("Cancelled."));
    case ProgramRun::Outcome::OutputTooLong:
        return failed(DeckFailure::ConverterFailed, QStringLiteral("LibreOffice printed too much while converting \"%1\" "
                                                                   "and was stopped.").arg(name));
    }
    if (run.exitCode != 0) {
        const QString said = firstLine(run.output);
        return failed(DeckFailure::ConverterFailed,
                      QStringLiteral("LibreOffice couldn't convert \"%1\" (exit code %2)%3")
                          .arg(name)
                          .arg(run.exitCode)
                          .arg(said.isEmpty() ? QStringLiteral(".") : QStringLiteral(": ") + said));
    }
    const QString pdf = QDir(outFolder).filePath(QStringLiteral("deck.pdf"));
    if (!QFileInfo(pdf).isFile())
        return failed(DeckFailure::Unreadable, QStringLiteral("LibreOffice couldn't open \"%1\". It may be damaged, "
                                                              "password-protected, or not a presentation.").arg(name));
    return {pdf, DeckFailure::None, QString()};
}

} // namespace visualis
