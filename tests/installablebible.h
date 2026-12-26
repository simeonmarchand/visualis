#pragma once

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QUrl>

// A synthetic USFX Bible of two books, to install (#418). It has John 3:16-17 and Acts 8:36. The
// words are made up.
inline QByteArray installableUsfx(const QByteArray &word = "Palabra")
{
    return "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<usfx>"
           "<book id=\"JHN\"><c id=\"3\"/><p><v id=\"16\"/>" + word + " uno.<ve/><v id=\"17\"/>" + word
           + " dos.<ve/></p></book>"
           "<book id=\"ACT\"><c id=\"8\"/><p><v id=\"36\"/>" + word + " tres.<ve/></p></book></usfx>";
}

// Writes `bytes` to `path` and returns the path in the form that a file dialog gives.
inline QUrl writeInstallable(const QString &path, const QByteArray &bytes = installableUsfx())
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() ? QUrl::fromLocalFile(path) : QUrl();
}
