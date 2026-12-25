#pragma once

#include <QByteArray>

// A JPEG whose EXIF says to show it turned (6: rotate 90° clockwise), as a phone writes a
// photo taken sideways. Qt's writer turns the pixels instead, so the tag is added by hand.
inline QByteArray withOrientation(const QByteArray &jpg, quint16 orientation)
{
    QByteArray tiff("MM\0*\0\0\0\x08", 8);                   // big-endian, first IFD at 8
    tiff += QByteArray("\0\x01", 2);                         // one entry
    tiff += QByteArray("\x01\x12\0\x03\0\0\0\x01", 8);       // Orientation, SHORT, count 1
    tiff += char(orientation >> 8);
    tiff += char(orientation & 0xff);
    tiff += QByteArray(2, '\0');
    tiff += QByteArray(4, '\0');                             // no next IFD
    const QByteArray app1 = QByteArray("Exif\0\0", 6) + tiff;
    const int length = int(app1.size()) + 2;
    QByteArray segment("\xFF\xE1", 2);
    segment += char(length >> 8);
    segment += char(length & 0xff);
    return jpg.left(2) + segment + app1 + jpg.mid(2);
}
