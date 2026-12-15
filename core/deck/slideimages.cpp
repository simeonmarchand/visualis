#include "deck/slideimages.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace visualis {

namespace {

bool isAsciiDigit(QChar c)
{
    return c >= u'0' && c <= u'9';
}

// The run of digits in `s` that starts at `from`.
QStringView digitsAt(const QString &s, qsizetype from)
{
    qsizetype end = from;
    while (end < s.size() && isAsciiDigit(s[end]))
        ++end;
    return QStringView(s).sliced(from, end - from);
}

QStringView withoutLeadingZeros(QStringView digits)
{
    while (digits.size() > 1 && digits.front() == u'0')
        digits = digits.sliced(1);
    return digits;
}

} // namespace

bool isSlideImageFile(const QString &fileName)
{
    static const QStringList kExtensions{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg")};
    return kExtensions.contains(QFileInfo(fileName).suffix(), Qt::CaseInsensitive);
}

bool naturalLess(const QString &a, const QString &b)
{
    qsizetype i = 0;
    qsizetype j = 0;
    while (i < a.size() && j < b.size()) {
        if (isAsciiDigit(a[i]) && isAsciiDigit(b[j])) {
            const QStringView xDigits = digitsAt(a, i);
            const QStringView yDigits = digitsAt(b, j);
            i += xDigits.size();
            j += yDigits.size();
            // Compared as text after stripping leading zeros, so a number of any length can't overflow.
            const QStringView x = withoutLeadingZeros(xDigits);
            const QStringView y = withoutLeadingZeros(yDigits);
            if (x.size() != y.size())
                return x.size() < y.size();
            if (const int c = x.compare(y); c != 0)
                return c < 0;
            continue;
        }
        const QChar x = a[i++].toCaseFolded();
        const QChar y = b[j++].toCaseFolded();
        if (x != y)
            return x < y;
    }
    if (a.size() - i != b.size() - j)
        return a.size() - i < b.size() - j;
    return a < b;   // "Slide1" and "slide01" still get one order
}

SlideImageFolder listSlideImages(const QString &folder)
{
    SlideImageFolder out;
    QList<QFileInfo> files = QDir(folder).entryInfoList(QDir::Files);
    std::sort(files.begin(), files.end(),
              [](const QFileInfo &a, const QFileInfo &b) { return naturalLess(a.fileName(), b.fileName()); });
    for (const QFileInfo &file : std::as_const(files)) {
        if (isSlideImageFile(file.fileName()))
            out.images << file.absoluteFilePath();
        else
            out.skipped << file.fileName();
    }
    return out;
}

} // namespace visualis
