#pragma once

#include <QImage>
#include <QList>
#include <QRect>

// How pixelRows groups the rows of pixels that it finds.
enum class GroupRows {
    Touching,    // one rect for each block of rows, such as a line of letters
    SameWidth,   // a new rect where the left or right end changes too, such as at the next bar
};

// Returns the bounds of what is drawn over black in `shot`, from the top down. A pixel counts when any of its
// channels is over `threshold`.
inline QList<QRect> pixelRows(const QImage &shot, GroupRows group, int threshold)
{
    const QImage image = shot.convertToFormat(QImage::Format_RGB32);
    const auto drawn = [threshold](QRgb p) { return qMax(qRed(p), qMax(qGreen(p), qBlue(p))) > threshold; };
    QList<QRect> rows;
    for (int y = 0; y < image.height(); ++y) {
        const auto *pixel = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        int left = 0, right = image.width() - 1;
        while (left <= right && !drawn(pixel[left]))
            ++left;
        while (right > left && !drawn(pixel[right]))
            --right;
        if (left > right)
            continue;
        const QRect row(QPoint(left, y), QPoint(right, y));
        const bool joins = !rows.isEmpty() && rows.last().bottom() == y - 1
            && (group == GroupRows::Touching || (rows.last().left() == left && rows.last().right() == right));
        if (joins)
            rows.last() |= row;
        else
            rows << row;
    }
    return rows;
}
