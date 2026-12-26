#include "deck/deckconvert.h"
#include "deck/process.h"
#include "deck/slidemacro.h"
#include "media/mediafiles.h"
#include "template/overrides.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QVersionNumber>

#include <algorithm>
#include <functional>

namespace visualis {

const QStringList &deckExtensions()
{
    static const QStringList kExtensions{QStringLiteral("pptx"), QStringLiteral("pptm"), QStringLiteral("ppsx"),
                                         QStringLiteral("ppt"),  QStringLiteral("pps"),  QStringLiteral("key"),
                                         QStringLiteral("odp")};
    return kExtensions;
}

bool isDeckFile(const QString &fileName)
{
    return deckExtensions().contains(QFileInfo(fileName).suffix(), Qt::CaseInsensitive);
}

bool isPdfFile(const QString &fileName)
{
    return QFileInfo(fileName).suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0;
}

const QStringList &presentationExtensions()
{
    static const QStringList kExtensions = deckExtensions() + QStringList{QStringLiteral("pdf")};
    return kExtensions;
}

bool isPresentationFile(const QString &fileName)
{
    return presentationExtensions().contains(QFileInfo(fileName).suffix(), Qt::CaseInsensitive);
}

DeckKind deckKindOf(const QString &path, bool isFolder)
{
    if (!isPresentationFile(path))
        return isFolder ? DeckKind::SlideImages : DeckKind::None;
    if (isFolder)
        return DeckKind::None;
    return isPdfFile(path) ? DeckKind::Pdf : DeckKind::Deck;
}

namespace {

// Decks whose fonts can be read straight from the file.
const QStringList kOfficeOpenXml{QStringLiteral("pptx"), QStringLiteral("pptm"), QStringLiteral("ppsx")};
// Old binary PowerPoint decks, whose fonts are read from the .pptx LibreOffice makes of them.
const QStringList kBinaryPowerPoint{QStringLiteral("ppt"), QStringLiteral("pps")};

} // namespace

bool fontsAreChecked(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    return kOfficeOpenXml.contains(suffix) || kBinaryPowerPoint.contains(suffix);
}

bool drawsEmbeddedFonts(const QString &libreOfficeVersion)
{
    return QVersionNumber::fromString(libreOfficeVersion) >= QVersionNumber(26, 8);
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

// Returns fontconfig's name for the weight nearest `weight`, a CSS weight from 100 to 900.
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
                + assign(QStringLiteral("style"), QStringLiteral("<string>%1</string>").arg(rule.face.style.toHtmlEscaped()))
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

QString timedOut(int timeoutMs, const QString &name)
{
    return QStringLiteral("LibreOffice took more than %1 seconds to convert \"%2\" and was stopped.").arg(timeoutMs / 1000).arg(name);
}

// The LibreOffice profile's folder in the work folder.
const QString kProfile = QStringLiteral("profile");

// A file LibreOffice made, or the reason it didn't make one.
struct Converted {
    QString file;
    DeckFailure failure = DeckFailure::None;
    QString error;
    bool aborted = false;   // LibreOffice crashed or exited with an error
};

// Runs LibreOffice with `task`, the arguments that say what to do with `copy`, the deck `name`
// copied into the work folder. Every run uses the work folder's own LibreOffice profile. On macOS
// LibreOffice draws with the fonts config and `rules`. The result has no file: the caller checks
// what the task wrote.
Converted runLibreOffice(const QString &soffice, const QString &copy, const QString &name, const QStringList &task,
                         const QList<FontRule> &rules, int timeoutMs, const PdfOptions &options,
                         const std::atomic_bool *cancel)
{
    const QDir work = QFileInfo(copy).dir();
    const QStringList args = QStringList{QStringLiteral("--headless"), QStringLiteral("--norestore"),
                                         QStringLiteral("-env:UserInstallation=")
                                             + QUrl::fromLocalFile(work.filePath(kProfile)).toString(QUrl::FullyEncoded)}
                           + task;
    ProgramOptions program{.timeoutMs = timeoutMs, .cancel = cancel, .withErrors = true};
#ifdef Q_OS_MACOS
    const QString fontsConfig = work.filePath(QStringLiteral("fonts.conf"));
    QFile config(fontsConfig);
    if (!config.open(QIODevice::WriteOnly) || config.write(libreOfficeFontsConfig(soffice, options.fontCacheFolder, rules)) < 0)
        return {{}, DeckFailure::ConverterFailed, QStringLiteral("Couldn't prepare LibreOffice: %1").arg(config.errorString())};
    config.close();
    program.environment.insert(QStringLiteral("FONTCONFIG_FILE"), fontsConfig);
#else
    Q_UNUSED(rules)
    Q_UNUSED(options)
#endif

    const ProgramRun run = runProgram(soffice, args, program);
    switch (run.outcome) {
    case ProgramRun::Outcome::Finished:
        break;
    case ProgramRun::Outcome::FailedToStart:
        return {{}, DeckFailure::ConverterFailed, QStringLiteral("LibreOffice couldn't be started (%1).").arg(soffice)};
    case ProgramRun::Outcome::Crashed:
        return {.failure = DeckFailure::ConverterFailed,
                .error = QStringLiteral("LibreOffice crashed while converting \"%1\".").arg(name),
                .aborted = true};
    case ProgramRun::Outcome::TimedOut:
        return {{}, DeckFailure::TimedOut, timedOut(timeoutMs, name)};
    case ProgramRun::Outcome::Cancelled:
        return {{}, DeckFailure::Cancelled, QStringLiteral("Cancelled.")};
    case ProgramRun::Outcome::OutputTooLong:
        return {{}, DeckFailure::ConverterFailed, QStringLiteral("LibreOffice printed too much while converting \"%1\" "
                                                                "and was stopped.").arg(name)};
    }
    if (run.exitCode != 0) {
        const QString said = firstLine(run.output);
        return {.failure = DeckFailure::ConverterFailed,
                .error = QStringLiteral("LibreOffice couldn't convert \"%1\" (exit code %2)%3")
                    .arg(name)
                    .arg(run.exitCode)
                    .arg(said.isEmpty() ? QStringLiteral(".") : QStringLiteral(": ") + said),
                .aborted = true};
    }
    return {};
}

Converted couldntOpen(const QString &name)
{
    return {{}, DeckFailure::Unreadable, QStringLiteral("LibreOffice couldn't open \"%1\". It may be damaged, "
                                                       "password-protected, or not a presentation.").arg(name)};
}

// Converts `copy` to `format` ("pdf" or "pptx") in <work folder>/<format>/.
Converted convertTo(const QString &format, const QString &soffice, const QString &copy, const QString &name,
                    const QList<FontRule> &rules, int timeoutMs, const PdfOptions &options, const std::atomic_bool *cancel)
{
    const QString outFolder = QFileInfo(copy).dir().filePath(format);
    const Converted run = runLibreOffice(soffice, copy, name,
                                         {QStringLiteral("--convert-to"), format, QStringLiteral("--outdir"), outFolder, copy},
                                         rules, timeoutMs, options, cancel);
    if (run.failure != DeckFailure::None)
        return run;
    const QString made = QDir(outFolder).filePath(QFileInfo(copy).completeBaseName() + '.' + format);
    return QFileInfo(made).isFile() ? Converted{.file = made} : couldntOpen(name);
}

// Draws the slides of `copy` as PNGs in <work folder>/slides/ with the macro installSlideMacro put
// in the profile. `file` in the result is that folder.
Converted drawSlides(const ImageOptions &images, const QString &soffice, const QString &copy, const QString &name,
                     const QList<FontRule> &rules, int timeoutMs, const PdfOptions &options, const std::atomic_bool *cancel)
{
    const QString folder = QFileInfo(copy).dir().filePath(QStringLiteral("slides"));
    // A crashed first try may have left images.
    if (!QDir(folder).removeRecursively() || !QDir().mkpath(folder))
        return {{}, DeckFailure::ConverterFailed, QStringLiteral("Couldn't prepare LibreOffice: no folder for the slides.")};
    const Converted run = runLibreOffice(soffice, copy, name, {slideMacroUrl(copy, folder, images.size, images.maxSlides)},
                                         rules, timeoutMs, options, cancel);
    if (run.failure != DeckFailure::None)
        return run;
    const SlideMacroResult result = readSlideMacroResult(folder);
    switch (result.outcome) {
    case SlideMacroResult::Outcome::Drawn:
        return {.file = folder};
    case SlideMacroResult::Outcome::NotOpened:
        return couldntOpen(name);
    case SlideMacroResult::Outcome::TooMany:
        return {{}, DeckFailure::TooManyPages,
                QStringLiteral("The presentation has %1 slides; Visualis takes at most %2.").arg(result.slides).arg(images.maxSlides)};
    case SlideMacroResult::Outcome::Failed:
        break;
    }
    return {{}, DeckFailure::ConverterFailed,
            QStringLiteral("LibreOffice couldn't draw the slides of \"%1\"%2")
                .arg(name, result.error.isEmpty() ? QStringLiteral(".") : QStringLiteral(": ") + result.error)};
}


// "4", "4 and 7", or "4, 7 and 9".
QString numberList(const QList<int> &numbers)
{
    QStringList list;
    for (const int n : numbers)
        list << QString::number(n);
    const QString last = list.takeLast();
    return list.isEmpty() ? last : QStringLiteral("%1 and %2").arg(list.join(QStringLiteral(", ")), last);
}

// For the operator: the slides whose notes notesIn cut or couldn't read, as PowerPoint numbers
// them, or empty when there are none.
QString notesWarning(const DeckNotesRead &notes)
{
    const int limit = overrides::kMaxNotesLength;
    QStringList sentences;
    if (notes.cut.size() == 1)
        sentences << QStringLiteral("PowerPoint slide %1 has notes over %2 characters. The stage display shows the "
                                    "first %2.").arg(numberList(notes.cut)).arg(limit);
    else if (notes.cut.size() > 1)
        sentences << QStringLiteral("PowerPoint slides %1 have notes over %2 characters. The stage display shows the "
                                    "first %2 of each.").arg(numberList(notes.cut)).arg(limit);
    if (notes.unreadable.size() == 1)
        sentences << QStringLiteral("The notes of PowerPoint slide %1 couldn't be read, so it has none.")
                         .arg(numberList(notes.unreadable));
    else if (notes.unreadable.size() > 1)
        sentences << QStringLiteral("The notes of PowerPoint slides %1 couldn't be read, so they have none.")
                         .arg(numberList(notes.unreadable));
    return sentences.join(QLatin1Char(' '));
}

// What's read from a deck's .pptx before LibreOffice renders it.
struct PptxRead {
    QStringList fonts;
    DeckNotesRead notes;
    EmbeddedFonts embedded;   // read from .pptx, .pptm and .ppsx copies only
    QString error;   // why neither was read
};

// Returns the fonts `copy` uses and its speaker notes, read in one pass under one read budget.
// LibreOffice first converts an old binary PowerPoint deck to .pptx (spike P4, Finding 6).
PptxRead readPptxOf(const QString &soffice, const QString &copy, const QString &name, int timeoutMs,
                    const PdfOptions &options, const std::atomic_bool *cancel)
{
    if (!fontsAreChecked(copy))
        return {.error = QStringLiteral("Visualis reads the fonts and notes of PowerPoint decks only.")};
    QString pptx = copy;
    if (!kOfficeOpenXml.contains(QFileInfo(copy).suffix())) {
        const Converted converted = convertTo(QStringLiteral("pptx"), soffice, copy, name, {}, timeoutMs, options, cancel);
        if (converted.failure != DeckFailure::None)
            return {.error = converted.error};
        pptx = converted.file;
    }
    PptxPackage package(pptx, cancel);
    PptxRead read{.fonts = fontsIn(package), .notes = notesIn(package), .error = package.error()};
    if (!read.error.isEmpty())
        return {.error = read.error};
    // Read the embedded font parts after the deck's fonts and notes, so the font parts can't use up
    // the read budget first.
    // LibreOffice makes a .ppt's PDF from the .ppt, so the .pptx it made says nothing about the
    // fonts the PDF shows.
    if (pptx == copy)
        read.embedded = embeddedFontsIn(package);
    return read;
}

// Copies `deck`, named `name`, into a new file at `copy`, which Visualis can rewrite for the
// retry. Not QFile::copy: on APFS that clones the file with its flags and permissions. A
// Finder-locked deck then gives a locked clone that QFile::copy can't finish, and a read-only
// deck gives a copy the retry can't rewrite. Setting `cancel` stops the copy.
PdfConversion copyDeck(const QString &deck, const QString &copy, const QString &name, const std::atomic_bool *cancel)
{
    constexpr qint64 kStepBytes = 1024 * 1024;
    const auto unreadable = [&](const QString &why) {
        return failed(DeckFailure::Unreadable, QStringLiteral("Couldn't read \"%1\": %2").arg(name, why));
    };
    const auto unwritable = [&](const QFile &target) {
        // A write cut short by a full disk sets no error.
        const QString why = target.error() == QFileDevice::NoError ? QStringLiteral("the disk may be full.") : target.errorString();
        return failed(DeckFailure::Unreadable, QStringLiteral("Couldn't copy \"%1\" to a temporary folder: %2").arg(name, why));
    };
    QFile source(deck);
    if (!source.open(QIODevice::ReadOnly))
        return unreadable(source.errorString());
    QFile target(copy);
    if (!target.open(QIODevice::WriteOnly))
        return unwritable(target);
    for (;;) {
        if (cancel && cancel->load())
            return failed(DeckFailure::Cancelled, QStringLiteral("Cancelled."));
        const QByteArray chunk = source.read(kStepBytes);
        if (chunk.isEmpty())
            break;
        if (target.write(chunk) != chunk.size())
            return unwritable(target);
    }
    if (source.error() != QFileDevice::NoError)
        return unreadable(source.errorString());
    if (!target.flush())
        return unwritable(target);
    return {};
}

// What converting a deck made, and what was read from the deck first.
struct DeckConversion {
    Converted made;
    FontReport fonts;
    NotesReport notes;
};

// One LibreOffice run that makes the slides from the deck's copy.
using Convert = std::function<Converted(const QString &copy, const QString &name, const QList<FontRule> &rules, int timeoutMs)>;

// The steps convertToPdf and convertToImages share: copies the deck, reads its fonts and notes, and
// runs `convert`, a second time without the embedded fonts when they make LibreOffice abort.
DeckConversion convertCopy(const QString &soffice, const QString &deck, const QString &workFolder, const PdfOptions &options,
                           const std::atomic_bool *cancel, const Convert &convert)
{
    const auto failed = [](DeckFailure failure, const QString &error) { return DeckConversion{.made = {{}, failure, error}}; };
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
    if (const PdfConversion copied = copyDeck(deck, copy, name, cancel); !copied.ok())
        return failed(copied.failure, copied.error);

    // Check the fonts first, so the fonts config LibreOffice draws with includes their rules.
    const QDeadlineTimer deadline(options.timeoutMs);
    const PptxRead read = readPptxOf(soffice, copy, name, options.timeoutMs / 2, options, cancel);
    if (cancel && cancel->load())
        return failed(DeckFailure::Cancelled, QStringLiteral("Cancelled."));
    FontCheck check = checkFonts(read.fonts, options.installedFonts,
                                 drawsEmbeddedFonts(options.libreOfficeVersion) ? read.embedded.names : QStringList());

    Converted made = convert(copy, name, check.rules, int(deadline.remainingTime()));
    QString fontsWarning;
    // A broken embedded font makes LibreOffice abort, which would lose the whole deck (spike
    // #516). Convert once more without the embedded fonts, and check the fonts without them.
    if (made.aborted && read.embedded.listed && dropEmbeddedFonts(copy)) {
        check = checkFonts(read.fonts, options.installedFonts);
        made = convert(copy, name, check.rules, int(deadline.remainingTime()));
        // Only the first run had the embedded fonts. Older versions weren't tested, so don't say
        // the fonts caused the failure.
        fontsWarning = QStringLiteral("LibreOffice couldn't convert the deck with its embedded fonts, so Visualis "
                                      "converted it without them.");
    }
    if (made.failure == DeckFailure::TimedOut)   // say the whole conversion's limit, not what was left of it
        return failed(DeckFailure::TimedOut, timedOut(options.timeoutMs, name));
    if (made.failure != DeckFailure::None)
        return {.made = made};
    const QString notesError = read.error.isEmpty() ? read.notes.error : read.error;
    return {made,
            {check.missing, read.error.isEmpty() ? QString() : QStringLiteral("Couldn't check the deck's fonts: %1").arg(read.error),
             fontsWarning},
            {read.notes.notes, notesError.isEmpty() ? QString() : QStringLiteral("Couldn't read the deck's notes: %1").arg(notesError),
             notesWarning(read.notes)}};
}

} // namespace

PdfConversion convertToPdf(const QString &soffice, const QString &deck, const QString &workFolder,
                           const PdfOptions &options, const std::atomic_bool *cancel)
{
    const DeckConversion c = convertCopy(soffice, deck, workFolder, options, cancel,
        [&](const QString &copy, const QString &name, const QList<FontRule> &rules, int timeoutMs) {
            return convertTo(QStringLiteral("pdf"), soffice, copy, name, rules, timeoutMs, options, cancel);
        });
    return {c.made.file, c.made.failure, c.made.error, c.fonts, c.notes};
}

ImageConversion convertToImages(const QString &soffice, const QString &deck, const QString &workFolder,
                                const PdfOptions &options, const ImageOptions &images, const std::atomic_bool *cancel)
{
    // Before the first run, which for an old .ppt is the conversion to .pptx: LibreOffice sets up a
    // profile the first time it uses it.
    if (const QString why = installSlideMacro(QDir(workFolder).filePath(kProfile)); !why.isEmpty())
        return {{}, DeckFailure::ConverterFailed, QStringLiteral("Couldn't prepare LibreOffice: %1").arg(why)};
    const DeckConversion c = convertCopy(soffice, deck, workFolder, options, cancel,
        [&](const QString &copy, const QString &name, const QList<FontRule> &rules, int timeoutMs) {
            return drawSlides(images, soffice, copy, name, rules, timeoutMs, options, cancel);
        });
    ImageConversion result{{}, c.made.failure, c.made.error, c.fonts, c.notes};
    if (result.ok())
        result.images = slideMacroImages(c.made.file);
    return result;
}

} // namespace visualis
