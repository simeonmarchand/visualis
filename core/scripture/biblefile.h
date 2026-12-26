#pragma once

#include "scripture/usfx.h"

#include <QString>

#include <atomic>

namespace visualis {

// The limits for a Bible file from outside (#418). eBible.org's largest files are about 30 MB and
// 38,000 verses, and the defaults are well above that.
struct BibleFileLimits {
    qint64 maxBytes = 100 * 1024 * 1024;   // the XML, unpacked
    int maxVerses = 60'000;
    int maxVerseLength = 20'000;
};

// A translation the church downloaded from eBible.org, read and ready to install (#418).
struct BibleFile {
    UsfxImport text;   // the 66 books' verses; a file may have only some of the books
    int books = 0;
    int verses = 0;    // without psalm titles and verses the translation leaves out
    QString notice;    // the copyright page in the zip as plain text; empty when there's none
    QString source;    // the XML file's name: "spaRV1909_usfx.xml"
    QString error;     // why it can't be installed, for the operator; empty when it can
    bool cancelled = false;

    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Reads `path`, which is eBible.org's "<id>_usfx.zip" or the "<id>_usfx.xml" inside it. Nothing is
// unpacked to the disk. The file isn't trusted. It's refused when it passes a limit, isn't whole, or
// declares a DTD, whose entities could expand to gigabytes. Safe to call from any thread.
BibleFile readBibleFile(const QString &path, const std::atomic_bool *stop = nullptr, const BibleFileLimits &limits = {});

} // namespace visualis
