#include "deck/installedfonts.h"
#include "deck/deckconvert.h"

#include <QDirIterator>

#include <CoreText/CoreText.h>
#include <Foundation/Foundation.h>

#include <cmath>
#include <iterator>
#include <utility>

namespace visualis {

namespace {

QString stringAttribute(CTFontDescriptorRef descriptor, CFStringRef attribute)
{
    const auto value = static_cast<CFStringRef>(CTFontDescriptorCopyAttribute(descriptor, attribute));
    if (!value)
        return {};
    const QString string = QString::fromCFString(value);
    CFRelease(value);
    return string;
}

// Converts CoreText's weight trait, which runs from -1 to 1, to a CSS weight. It picks the
// nearest of the weights AppKit names, such as NSFontWeightUltraLight at -0.8 and
// NSFontWeightBlack at 0.62. The result is coarse, so Open Sans ExtraBold comes out as black.
// That's acceptable because the fonts config matches a face by its style name first, and uses
// the weight only when fontconfig doesn't know that name.
int cssWeight(double trait)
{
    static constexpr std::pair<double, int> kWeights[]{
        {-0.8, 100}, {-0.6, 200}, {-0.4, 300}, {0.0, 400}, {0.23, 500}, {0.3, 600}, {0.4, 700}, {0.56, 800}, {0.62, 900},
    };
    const auto *nearest = std::begin(kWeights);
    for (const auto *w = std::begin(kWeights); w != std::end(kWeights); ++w) {
        if (std::abs(w->first - trait) < std::abs(nearest->first - trait))
            nearest = w;
    }
    return nearest->second;
}

FontFace face(CTFontDescriptorRef descriptor)
{
    FontFace face{stringAttribute(descriptor, kCTFontFamilyNameAttribute), stringAttribute(descriptor, kCTFontStyleNameAttribute)};
    const auto traits = static_cast<CFDictionaryRef>(CTFontDescriptorCopyAttribute(descriptor, kCTFontTraitsAttribute));
    if (!traits)
        return face;
    double weight = 0;
    if (const auto number = static_cast<CFNumberRef>(CFDictionaryGetValue(traits, kCTFontWeightTrait)))
        CFNumberGetValue(number, kCFNumberDoubleType, &weight);
    face.weight = cssWeight(weight);
    uint32_t symbolic = 0;
    if (const auto number = static_cast<CFNumberRef>(CFDictionaryGetValue(traits, kCTFontSymbolicTrait)))
        CFNumberGetValue(number, kCFNumberSInt32Type, &symbolic);
    face.italic = symbolic & kCTFontItalicTrait;
    CFRelease(traits);
    return face;
}

} // namespace

QList<FontFace> fontFacesIn(const QStringList &folders, const std::atomic_bool *cancel)
{
    QList<FontFace> faces;
    for (const QString &folder : folders) {
        // Fontconfig reads subfolders and follows links, so this does too.
        QDirIterator files(folder, QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (files.hasNext() && !(cancel && *cancel)) {
            @autoreleasepool {
                NSURL *url = [NSURL fileURLWithPath:files.next().toNSString()];
                // A file that isn't a font gives no faces.
                const CFArrayRef descriptors = CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)url);
                if (!descriptors)
                    continue;
                for (CFIndex i = 0; i < CFArrayGetCount(descriptors); ++i) {
                    const FontFace found = face(static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(descriptors, i)));
                    if (!found.family.isEmpty())
                        faces << found;
                }
                CFRelease(descriptors);
            }
        }
    }
    return faces;
}

QList<FontFace> installedFontFaces(const QString &soffice, const std::atomic_bool *cancel)
{
    return fontFacesIn(libreOfficeFontFolders(soffice), cancel);
}

} // namespace visualis
