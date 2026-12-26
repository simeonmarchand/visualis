#include "deck/slidemacro.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

namespace visualis {

namespace {

const QString kResultFile = QStringLiteral("result.txt");

QString imageName(int slide)
{
    return QStringLiteral("slide%1.png").arg(slide);
}

// Marks the profile as set up, so LibreOffice's first start doesn't replace user/basic.
constexpr char kSettings[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<oor:items xmlns:oor="http://openoffice.org/2001/registry" xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">
<item oor:path="/org.openoffice.Setup/Office"><prop oor:name="ooSetupInstCompleted" oor:op="fuse"><value>true</value></prop></item>
</oor:items>
)";

constexpr char kLibraries[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE library:libraries PUBLIC "-//OpenOffice.org//DTD OfficeDocument 1.0//EN" "libraries.dtd">
<library:libraries xmlns:library="http://openoffice.org/2000/library" xmlns:xlink="http://www.w3.org/1999/xlink">
 <library:library library:name="Standard" library:link="false"/>
</library:libraries>
)";

constexpr char kLibrary[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE library:library PUBLIC "-//OpenOffice.org//DTD OfficeDocument 1.0//EN" "library.dtd">
<library:library xmlns:library="http://openoffice.org/2000/library" library:name="Standard" library:readonly="false" library:passwordprotected="false">
 <library:element library:name="Visualis"/>
</library:library>
)";

// The arguments arrive as strings. MacroExecutionMode 0 is NEVER_EXECUTE, for the deck's own macros.
// Every path ends LibreOffice, because a macro run keeps soffice open. Report ignores its own errors
// (a full disk), because one raised inside an error handler would stop the macro before that.
constexpr char kMacro[] = R"(
Function Prop(propName, propValue)
  Dim p As New com.sun.star.beans.PropertyValue
  p.Name = propName
  p.Value = propValue
  Prop = p
End Function

Sub Report(folder, text)
  Dim n
  On Error Resume Next
  n = FreeFile
  Open folder & "/result.txt" For Output As #n
  Print #n, text
  Close #n
End Sub

Sub DrawSlides(deck, folder, maxWidth, maxHeight, maxSlides)
  Dim doc, page, filter, i, shown, scaling, ok
  On Error GoTo NotOpened
  doc = StarDesktop.loadComponentFromURL(deck, "_blank", 0, Array(Prop("Hidden", True), Prop("ReadOnly", True), Prop("MacroExecutionMode", 0)))
  On Error GoTo Failed
  If IsNull(doc) Then
    Report(folder, "not-opened")
    GoTo Quit
  End If
  If Not doc.supportsService("com.sun.star.presentation.PresentationDocument") Then
    Report(folder, "not-opened")
    GoTo Quit
  End If
  shown = 0
  For i = 0 To doc.DrawPages.Count - 1
    If doc.DrawPages.getByIndex(i).Visible Then shown = shown + 1
  Next i
  If shown > CLng(maxSlides) Then
    Report(folder, "too-many " & shown)
    GoTo Quit
  End If
  shown = 0
  For i = 0 To doc.DrawPages.Count - 1
    page = doc.DrawPages.getByIndex(i)
    If page.Visible Then
      shown = shown + 1
      scaling = CDbl(maxWidth) / page.Width
      If CDbl(maxHeight) / page.Height < scaling Then scaling = CDbl(maxHeight) / page.Height
      filter = createUnoService("com.sun.star.drawing.GraphicExportFilter")
      filter.setSourceDocument(page)
      ok = filter.filter(Array(Prop("URL", folder & "/slide" & shown & ".png"), Prop("MediaType", "image/png"), Prop("FilterData", Array(Prop("PixelWidth", CLng(page.Width * scaling)), Prop("PixelHeight", CLng(page.Height * scaling))))))
      If Not ok Then
        Report(folder, "failed slide " & shown & " couldn't be written.")
        GoTo Quit
      End If
    End If
  Next i
  Report(folder, "drawn " & shown)
Quit:
  On Error Resume Next
  If Not IsNull(doc) Then doc.close(True)
  StarDesktop.terminate()
  Exit Sub
NotOpened:
  Report(folder, "not-opened")
  Resume Quit
Failed:
  Report(folder, "failed " & Error)
  Resume Quit
End Sub
)";

QByteArray macroModule()
{
    return QByteArrayLiteral(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE script:module PUBLIC "-//OpenOffice.org//DTD OfficeDocument 1.0//EN" "module.dtd">
<script:module xmlns:script="http://openoffice.org/2000/script" script:name="Visualis" script:language="StarBasic">)")
         + QString::fromLatin1(kMacro).toHtmlEscaped().toUtf8() + QByteArrayLiteral("</script:module>\n");
}

QString encodedUrl(const QString &path)
{
    // Links resolved, because LibreOffice reads /var, which is a link on macOS, as another folder.
    const QString real = QFileInfo(path).canonicalFilePath();
    // Encoded twice, because LibreOffice decodes the whole macro URL before it reads the arguments.
    // Once would turn a quote or # in a folder's name back into itself, and the macro wouldn't run.
    return QUrl::fromLocalFile(real.isEmpty() ? path : real).toString(QUrl::FullyEncoded).replace('%', QLatin1String("%25"));
}

} // namespace

QString installSlideMacro(const QString &profile)
{
    const QDir user(profile + QStringLiteral("/user"));
    if (!QDir().mkpath(user.filePath(QStringLiteral("basic/Standard"))))
        return QStringLiteral("its profile folder couldn't be made.");
    const QList<std::pair<QString, QByteArray>> files{
        {QStringLiteral("registrymodifications.xcu"), kSettings},
        {QStringLiteral("basic/script.xlc"), kLibraries},
        {QStringLiteral("basic/Standard/script.xlb"), kLibrary},
        {QStringLiteral("basic/Standard/Visualis.xba"), macroModule()},
    };
    for (const auto &[name, content] : files) {
        QFile file(user.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.flush())
            return file.errorString();
    }
    return {};
}

QString slideMacroUrl(const QString &deck, const QString &folder, QSize size, int maxSlides)
{
    return QStringLiteral(R"(macro:///Standard.Visualis.DrawSlides("%1","%2","%3","%4","%5"))")
        .arg(encodedUrl(deck), encodedUrl(folder), QString::number(size.width()), QString::number(size.height()),
             QString::number(maxSlides));
}

SlideMacroResult readSlideMacroResult(const QString &folder)
{
    using Outcome = SlideMacroResult::Outcome;
    QFile file(QDir(folder).filePath(kResultFile));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QString line = QString::fromUtf8(file.read(4096)).trimmed();
    const QString word = line.section(' ', 0, 0);
    const QString rest = line.section(' ', 1).simplified();
    if (word == QLatin1String("not-opened"))
        return {.outcome = Outcome::NotOpened};
    if (word == QLatin1String("too-many"))
        return {.outcome = Outcome::TooMany, .slides = rest.toInt()};
    if (word != QLatin1String("drawn"))
        return {.error = rest};
    SlideMacroResult result{.outcome = Outcome::Drawn, .slides = rest.toInt()};
    for (int i = 1; i <= result.slides; ++i) {
        const QString image = QDir(folder).filePath(imageName(i));
        if (!QFileInfo(image).isFile())
            return {.error = QStringLiteral("slide %1 wasn't written.").arg(i)};
        result.images << image;
    }
    return result;
}

} // namespace visualis
