// Linked into every test binary that links the UI, by visualis_add_test (#616). The offscreen
// platform's default font, "Sans Serif", isn't on the Mac. Looking for a missing font makes Qt list
// every font's aliases, which took 18 s on a loaded Mac, inside whichever test drew text first (#615).

#include <QFont>
#include <QGuiApplication>

namespace {

// Runs in QGuiApplication's constructor, before any test code.
void useAFontThatExists()
{
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() != QLatin1String("offscreen"))
        return;
    // The font Qt falls back to for "Sans Serif", at the same size. Latin, Cyrillic, Greek, Chinese and
    // Japanese lay out as they did with the fallback. Korean, Hebrew and Arabic can differ slightly, as
    // they do in the app.
    QFont font = QGuiApplication::font();
    font.setFamily(QStringLiteral(".AppleSystemUIFont"));
    QGuiApplication::setFont(font);
#endif
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(useAFontThatExists)
