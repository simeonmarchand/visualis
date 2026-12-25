#pragma once

#include "print/printsheet.h"

#include <QFont>
#include <QLocale>
#include <QPageSize>
#include <QString>

#include <atomic>
#include <memory>

class QPagedPaintDevice;
class QTextDocument;

// The page size is Letter where the system uses US measures, and A4 elsewhere.
QPageSize paperFor(QLocale::MeasurementSystem system);

// Lays out `sheet` for the pages of `device`, which must outlive the document (#432). A song's group and
// its label stay on one page when they fit on one. A title is never the last line of a page. All text is
// inserted as plain text.
std::unique_ptr<QTextDocument> layOutSheet(const visualis::PrintSheet &sheet, QPagedPaintDevice &device,
                                           const QFont &font);

// Writes `sheet` to a new PDF at `path`, with page numbers. Returns the reason it couldn't, or "". It
// leaves no file if it fails, or if `stop` is set before it finishes. Any thread can call it.
QString writeSheetPdf(const visualis::PrintSheet &sheet, const QString &path, const QPageSize &paper,
                      const QFont &font, const std::atomic_bool &stop);
