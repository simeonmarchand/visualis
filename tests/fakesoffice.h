#pragma once

#include "deck/deckfonts.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>

#ifndef Q_OS_WIN
#include <spawn.h>
#include <unistd.h>
extern char **environ;
#endif

// The test binary run again as a fake soffice (#342, #343). When kMode is set in the
// environment, main() runs fakesoffice::run instead of the tests. The mode goes in the
// environment because the code under test chooses soffice's arguments.
namespace fakesoffice {

// What the fake does in each mode:
//   print      prints a LibreOffice version line
//   flood      prints without end
//   fail       prints an error to standard error and exits with 1
//   no-output  prints an error and exits with 0 without writing a PDF, as LibreOffice does
//   crash      dies by a signal
//   spawn-crash  starts a copy of itself that hangs, writes its process id to kPidFile, and dies
//              by a signal
//   convert    writes <--outdir>/<input's base name>.<--convert-to format>: for pdf, a copy of
//              kPdf or a stub without it; for pptx, a copy of kPptx or a stub without it
//              Asked to run the slide macro (#618), it copies kImages's slide1.png, slide2.png and
//              so on into the macro's folder and reports them, or reports not-opened without it.
//   spawn      starts a copy of itself that hangs, writes its process id to kPidFile, and hangs,
//              as the Linux soffice script starts soffice.bin
//   hang       never exits
//   hang-pptx  hangs when asked for a .pptx, and converts as `convert` does otherwise
//   crash-on-embedded-fonts  dies by a signal while the input file's bytes hold
//              "embedTrueTypeFonts", as LibreOffice does on a broken embedded font (#518), and
//              converts as `convert` does otherwise. Store the test deck's parts uncompressed.
//   fail-on-embedded-fonts  the same, but exits with 1, as soffice may on Linux and Windows
constexpr char kMode[] = "VISUALIS_FAKE_SOFFICE";
// Optional. The fake writes its arguments to this file, one per line, then "FONTCONFIG_FILE=<value>".
constexpr char kLog[] = "VISUALIS_FAKE_SOFFICE_LOG";
constexpr char kPdf[] = "VISUALIS_FAKE_PDF";
constexpr char kImages[] = "VISUALIS_FAKE_SLIDE_IMAGES";
constexpr char kPptx[] = "VISUALIS_FAKE_PPTX";
constexpr char kPidFile[] = "VISUALIS_FAKE_SOFFICE_PIDFILE";
// Optional. The fake adds a line to this file for each run, with the --convert-to format or "macro", so a
// test can count runs. kLog keeps only the last run's arguments.
constexpr char kRuns[] = "VISUALIS_FAKE_SOFFICE_RUNS";

inline QString self()
{
    return QCoreApplication::applicationFilePath();
}

// A font scan for DeckImport::setFontScan. The fake soffice has no fonts. The real scan reads
// every font on the Mac and takes over a minute under asan with other tests running (#501).
inline QList<visualis::FontFace> noInstalledFonts(const QString &, const std::atomic_bool *)
{
    return {};
}

// The macro's arguments, or an empty list when `args` ask for a conversion.
inline QStringList macroArguments(const QStringList &args)
{
    const QString last = args.value(args.size() - 1);
    if (!last.startsWith("macro:///"))
        return {};
    return last.section('(', 1).chopped(2).sliced(1).split("\",\"");
}

// The deck the arguments name, as a path.
inline QString inputFile(const QStringList &args)
{
    const QStringList macro = macroArguments(args);
    return macro.isEmpty() ? args.value(args.size() - 1) : QUrl(macro.first()).toLocalFile();
}

inline bool drawSlides(const QStringList &macro)
{
    const QDir out(QUrl(macro.value(1)).toLocalFile());
    const QDir from(qEnvironmentVariable(kImages));
    int slides = 0;
    if (qEnvironmentVariableIsSet(kImages)) {
        while (QFile::copy(from.filePath(QString("slide%1.png").arg(slides + 1)), out.filePath(QString("slide%1.png").arg(slides + 1))))
            ++slides;
    }
    const QString report = slides == 0                      ? QString("not-opened")
                           : slides > macro.value(4).toInt() ? QString("too-many %1").arg(slides)
                                                             : QString("drawn %1").arg(slides);
    QFile result(out.filePath("result.txt"));
    return result.open(QIODevice::WriteOnly) && result.write(report.toUtf8()) > 0;
}

inline bool convert(const QStringList &args)
{
    if (const QStringList macro = macroArguments(args); !macro.isEmpty())
        return drawSlides(macro);
    const QString input = args.value(args.size() - 1);
    const QString outdir = args.value(args.indexOf("--outdir") + 1);
    const QString format = args.value(args.indexOf("--convert-to") + 1).section(':', 0, 0);
    const QString output = outdir + '/' + QFileInfo(input).completeBaseName() + '.' + format;
    if (!QDir().mkpath(outdir))
        return false;
    const char *source = format == "pptx" ? kPptx : kPdf;
    if (qEnvironmentVariableIsSet(source))
        return QFile::copy(qEnvironmentVariable(source), output);
    QFile file(output);
    return file.open(QIODevice::WriteOnly) && file.write(format == "pptx" ? "PK fake pptx\n" : "%PDF-1.4 fake\n") > 0;
}

inline bool spawnHangingCopy()
{
#ifdef Q_OS_WIN
    return false;
#else
    qputenv(kMode, "hang");   // the copy inherits this process's environment
    const QByteArray program = QFile::encodeName(self());
    char *args[] = {const_cast<char *>(program.constData()), nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, program.constData(), nullptr, nullptr, args, environ) != 0)
        return false;
    // The fake writes the file whole, then renames it, so the test never reads half a number.
    const QString pidFile = qEnvironmentVariable(kPidFile);
    QFile file(pidFile + ".tmp");
    if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray::number(pid)) < 0)
        return false;
    file.close();
    return file.rename(pidFile);
#endif
}

inline int run(int argc, char **argv)
{
    QStringList args;
    for (int i = 1; i < argc; ++i)
        args << QString::fromLocal8Bit(argv[i]);
    if (qEnvironmentVariableIsSet(kLog)) {
        QFile log(qEnvironmentVariable(kLog));
        if (!log.open(QIODevice::WriteOnly))
            return 2;
        log.write((args.join('\n') + "\nFONTCONFIG_FILE=" + qEnvironmentVariable("FONTCONFIG_FILE") + '\n').toUtf8());
    }
    if (qEnvironmentVariableIsSet(kRuns)) {
        QFile runs(qEnvironmentVariable(kRuns));
        if (!runs.open(QIODevice::Append))
            return 2;
        runs.write(((macroArguments(args).isEmpty() ? args.value(args.indexOf("--convert-to") + 1) : "macro") + '\n').toUtf8());
    }
    QByteArray mode = qgetenv(kMode);
    if (mode == "print") {
        std::fputs("LibreOffice 7.6.4.1 e19e193f88cd\n", stdout);
        return 0;
    }
    if (mode == "flood") {
        const QByteArray line(1023, 'x');
        for (;;) {
            if (std::fputs((line + '\n').constData(), stdout) < 0)
                return 1;   // the parent stopped reading
        }
    }
    if (mode == "fail") {
        std::fputs("Error: source file could not be loaded\n", stderr);
        return 1;
    }
    if (mode == "no-output") {
        std::fputs("Error: source file could not be loaded\n", stdout);
        return 0;
    }
    if (mode == "crash-on-embedded-fonts" || mode == "fail-on-embedded-fonts") {
        QFile input(inputFile(args));
        if (!input.open(QIODevice::ReadOnly))
            return 2;
        if (!input.readAll().contains("embedTrueTypeFonts"))
            return convert(args) ? 0 : 2;
        if (mode == "fail-on-embedded-fonts")
            return 1;
        mode = "crash";
    }
    if (mode == "spawn-crash" && !spawnHangingCopy())
        return 2;
    if (mode == "crash" || mode == "spawn-crash") {
#ifdef Q_OS_UNIX
        std::raise(SIGKILL);   // not abort(), which makes macOS write a crash report
#endif
        std::abort();
    }
    if (mode == "convert" || (mode == "hang-pptx" && !args.contains("pptx")))
        return convert(args) ? 0 : 2;
    if (mode == "spawn" && !spawnHangingCopy())
        return 2;
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}

} // namespace fakesoffice

// The test's main(). It does what Qt's QTEST_MAIN wrapper does with the app `setup`, which is
// QTEST_MAIN_SETUP() or, as QTEST_GUILESS_MAIN uses, QTEST_QAPP_SETUP(QCoreApplication). When
// fakesoffice::kMode is set, the binary acts as the fake soffice instead.
#define FAKESOFFICE_TEST_MAIN(TestObject, setup) \
    QTEST_MAIN_WRAPPER(TestObject, setup if (qEnvironmentVariableIsSet(fakesoffice::kMode)) return fakesoffice::run(argc, argv);)
