#pragma once

#include "pco/pcotypes.h"
#include "service/service.h"

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QStringList>

namespace visualis {

// Turns a Planning Center plan into a Visualis service (#54, plan 5.3). Pure, so it's
// tested without a network; the app's importer fetches the plan and saves the result.
//
//  - Items keep Planning Center's order and their pre / during / post position.
//  - Headers stay headers. Media items become media placeholders (no file yet).
//  - Songs are placeholders until song matching (#55) links them to library songs. The
//    order to sing them in is kept as `customSequence`: the item's own order if it has
//    one, else the arrangement's, with every lyric-less section (Intro, Ending) kept.
//  - A plain item whose title holds a scripture reference ("Scripture Reading: Acts 2:38")
//    becomes a scripture item with the reference as its body, which follows the church's
//    default translation. A reference that can't be read is kept as written, and never
//    fails the import (unreadReferenceNotes says so).
//  - Other plain items (Welcome, Sermon) are placeholders with their title.
//  - Every item keeps its `pcoItemId` and a snapshot of what Planning Center said, with its
//    place in the plan as `order`, for re-import (#56).
struct PlanImport {
    Service service;
    QStringList notes;     // what the operator should know: records that couldn't be read
    PcoUnreadable unreadable;   // from PcoPlanItems, for re-import
};

PlanImport serviceFromPlan(const PcoServiceType &type, const PcoPlan &plan, const PcoPlanItems &items,
                           const QDateTime &importedAt);

// A line for the operator per reading of `service` whose reference can't be read (Phase 4
// spec, section 9): after an import, its service; after a re-import, the merged one, so a
// reference they've fixed isn't reported again.
QStringList unreadReferenceNotes(const Service &service);

// What's kept of an item in `ServiceItem::importSnapshot`. Only the plan's content (titles,
// order, songs, keys); never people or notes (plan 7.2).
QJsonObject importSnapshot(const PcoItem &item);

// The item an import makes from a snapshot: what Planning Center's fields alone give. A
// re-import compares it with the operator's item to see what the operator changed (#56).
ServiceItem importedItem(const QString &pcoItemId, const QJsonObject &snapshot);

// Whether `item`'s snapshot says what Planning Center had. Items imported from a file, or before
// snapshots existed, have no snapshot. In those items, the operator's edits can't be told apart from Planning
// Center's.
bool hasImportBase(const ServiceItem &item);

// Plans for the picker: upcoming ones first, soonest first, then past ones, latest first.
// A plan counts as upcoming through the whole of its day (`today` is the operator's date).
QList<PcoPlan> plansForPicker(QList<PcoPlan> plans, const QDate &today);

} // namespace visualis
