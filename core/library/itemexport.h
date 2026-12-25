#pragma once

#include <QDate>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace visualis {

class Library;

// The one item that a single export (#430) is for. The export has the same format as a library export
// (libraryexport.h), but holds only the item and what it uses.
struct ExportItem {
    Q_GADGET

public:
    enum class Kind { Service, Song, Presentation, Template };
    Q_ENUM(Kind)

    Kind kind = Kind::Service;
    QUuid id;
    QString title;   // as the operator saw it, to name the item in an error if it's gone
};
// "service", "song", "presentation" or "template".
QString kindName(ExportItem::Kind kind);

// The ids of an item and everything it uses, directly or through another item.
struct ItemNeeds {
    QString error;        // the item isn't in the library or can't be read; empty otherwise
    QString folderName;   // for the export's folder, such as "Visualis Song Amazing Grace"
    QSet<QUuid> services;
    QSet<QUuid> songs;
    QSet<QUuid> presentations;
    QSet<QUuid> templates;   // never a built-in one, because every library has those
    QSet<QUuid> media;       // media assets. A presentation's slides are files, not assets.
    // What the item refers to that is no longer in the library, one line each, for the operator to read.
    QStringList problems;
};
ItemNeeds itemNeeds(Library &library, const ExportItem &item);

// The name an export gives a service. Most services share a title, so the date comes first.
QString serviceFileTitle(const QDate &date, const QString &title);

} // namespace visualis
