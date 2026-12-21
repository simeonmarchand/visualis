#pragma once

#include "song/song.h"
#include "song/songstore.h"

#include <QFileInfoList>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <optional>

namespace visualis {

// Importing a folder of songs happens in two steps (#77): each file is read on its own,
// which needs no library and can run on a worker thread, then an ImportWriter saves what
// was read, on the thread that owns the library's only writing connection.

// One file, read for an import and not yet saved.
struct ImportFile {
    QString name;               // the file name, for the report
    std::optional<Song> song;   // set when the file is a song
    QString skipped;            // why it was passed over (not a song, too large), if it was
    QString error;              // why it couldn't be read, if it couldn't
    QStringList warnings;       // what the parser noticed: reported whatever happens to the file
};

struct SongImportReport {
    QStringList imported;                        // titles
    QList<std::pair<QString, QString>> skipped;  // file name, reason
    QList<std::pair<QString, QString>> failed;   // file name, error
    QStringList warnings;                        // "file: warning"
};

class ImportWriter
{
public:
    // What counts as already in the library.
    enum class Duplicates {
        SkipSameTitle,             // ProPresenter: files carry no ids, so the title decides
        SkipSameIdWarnSameTitle,   // Visualis exports: same id is the same song; same title may not be
    };

    ImportWriter(SongStore &store, Duplicates rule);

    // Whether startBatch reads the library's titles again. Reading them for each batch costs the
    // number of batches times the number of songs in the library (#540, #555). IfChanged reads
    // them only if anything else wrote to the library since they were read, so songs created,
    // renamed, or deleted since then count. Keep is for a caller that starts a batch per song and
    // reads the titles only for the first one (#540). The titles this writer saved count either way.
    enum class Titles { IfChanged, Reread, Keep };
    // Starts a batch of saves (see SongStore::Batch). Nothing else writes while a batch is open.
    void startBatch(Titles titles = Titles::IfChanged);
    // Saves the file's song, or records why not.
    void add(ImportFile file);
    // The batch's commit failed: the songs it saved weren't kept, and files skipped as
    // duplicates of them are reported failed too.
    void batchFailed(const QString &error);

    // Each list in file order.
    const SongImportReport &report() const { return m_report; }
    // How many times it has read the library's titles. For tests (#555).
    int titleReads() const { return m_titleReads; }

private:
    enum class Outcome { Imported, Skipped, Failed };
    struct Entry {
        QString name;
        Outcome outcome;
        QString detail;          // the title if imported, else the reason
        QStringList warnings;    // "file: warning", from the parser: always reported
        QString titleClash;      // "both are kept": reported only while imported
        qsizetype duplicateOf = -1;   // a song saved earlier in the same batch
    };
    void record(Entry entry);
    void rebuildReport();

    SongStore &m_store;
    Duplicates m_rule;
    QSet<QString> m_titles;               // lower case: the library's, as of startBatch(), and since
    // The library's change count when m_titles was read, moved on by this writer's own saves.
    std::optional<Library::ChangeCount> m_titlesAsOf;
    QHash<QString, qsizetype> m_batchTitles;   // lower-case title -> entry saved in this batch
    QHash<QUuid, qsizetype> m_batchIds;
    QList<Entry> m_entries;
    qsizetype m_batchStart = 0;
    SongImportReport m_report;
    int m_titleReads = 0;
};

} // namespace visualis
