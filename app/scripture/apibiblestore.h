#pragma once

#include "scripture/apibibletext.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>

// The open library's text from API.Bible, in memory and in its file (#208, Phase 4 spec section 8).
//
// The copy in memory is what readings show. Each change marks it unsaved. A save writes all of it, off the GUI thread,
// and only one save runs at a time. Removed text is therefore gone from the file after the next successful save. A
// failed save is retried. close() and quitting write whatever is still unsaved.
//
// When another program has the file at launch, the store opens without its text, so that chapters can be fetched. It
// keeps trying to read the file, and saves nothing until it has, or the text in the file would be lost.
class ApiBibleStore : public QObject
{
    Q_OBJECT

public:
    explicit ApiBibleStore(QObject *parent = nullptr);
    ~ApiBibleStore() override;   // as close(), and waits for the write

    // Reads the file at `path`, then emits opened(). The file may not exist yet. Emits it again when the file could be
    // read only later.
    void open(const QString &path);
    // Writes any unsaved changes and clears the text from memory.
    void close();
    // Whether opened() was emitted. Until then `chapters` is empty, and keep() must not be called.
    bool isOpen() const { return m_open; }
    const visualis::FetchedChapters &chapters() const { return m_chapters; }

    void keep(const visualis::ChapterId &id, const visualis::FetchedChapter &chapter);
    // These two functions also work while the file is being read.
    void remove(const QString &bibleId);
    void removeAll();
    // Deletes the text that is too old to show. Returns whether there was any.
    bool deleteOld();

    // For tests. Sets how long to wait before trying again to save, or to read a file that was locked at launch.
    void setRetryMs(int ms) { m_tryAgain.setInterval(ms); }

signals:
    void opened();

private:
    // What was removed before the file had been read.
    struct Removal {
        bool all = false;
        QSet<QString> bibles;
        bool isEmpty() const { return !all && bibles.isEmpty(); }
        // Returns whether `chapters` had any of the removed text.
        bool applyTo(visualis::FetchedChapters &chapters) const;
    };

    void read();
    void wasRead(const visualis::ApiBiblesFile &file);
    void remove(const Removal &removal);
    void changed();
    void save();

    QString m_path;      // empty while closed
    int m_opening = 0;   // changes with each open() and close(), so an answer for the file before is dropped
    bool m_open = false;
    bool m_read = false;       // the file's text is in m_chapters
    int m_reads = 0;           // that failed
    Removal m_removal;         // since open(), for the text in a file that wasn't read yet
    visualis::FetchedChapters m_chapters;
    bool m_unsaved = false;
    bool m_saving = false;
    bool m_readOnly = false;   // a newer Visualis wrote the file
    bool m_damaged = false;    // the file may still hold text that nobody can read
    QTimer m_tryAgain;         // to save, or to read the file
    QThreadPool m_files;   // one thread, so that reads and writes stay in order; destroying it waits for them
};
