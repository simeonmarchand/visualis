#pragma once

#include "scripture/apibibletext.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>

// The open library's text from API.Bible, in memory and in its file (#208, Phase 4 spec section 8).
//
// The copy in memory is always complete and current. Each change marks it unsaved. A save writes all of it, off the
// GUI thread, and only one save runs at a time. Removed text is therefore gone from the file after the next
// successful save. A failed save is retried. close() and quitting write whatever is still unsaved.
class ApiBibleStore : public QObject
{
    Q_OBJECT

public:
    explicit ApiBibleStore(QObject *parent = nullptr);
    ~ApiBibleStore() override;   // as close(), and waits for the write

    // Reads the file at `path`, then emits opened(). The file may not exist yet.
    void open(const QString &path);
    // Writes any unsaved changes and clears the text from memory.
    void close();
    // Whether the file has been read. Until then `chapters` is empty, and keep() must not be called.
    bool isOpen() const { return m_open; }
    const visualis::FetchedChapters &chapters() const { return m_chapters; }

    void keep(const visualis::ChapterId &id, const visualis::FetchedChapter &chapter);
    // These two functions also work while the file is being read.
    void remove(const QString &bibleId);
    void removeAll();
    // Deletes the text that is too old to show. Returns whether there was any.
    bool deleteOld();

    // For tests. Sets how long to wait before retrying a failed save.
    void setRetryMs(int ms) { m_saveAgain.setInterval(ms); }

signals:
    void opened();

private:
    // What was removed before the file had been read.
    struct Removal {
        bool all = false;
        QSet<QString> bibles;
        // Returns whether `chapters` had any of the removed text.
        bool applyTo(visualis::FetchedChapters &chapters) const;
    };

    void read();
    void wasRead(const visualis::ApiBiblesFile &file);
    void changed();
    void save();

    QString m_path;   // empty while closed
    int m_opening = 0;   // changes with each open() and close(), so an answer for the file before is dropped
    bool m_open = false;
    int m_reads = 0;
    Removal m_removal;
    visualis::FetchedChapters m_chapters;
    bool m_unsaved = false;
    bool m_saving = false;
    bool m_readOnly = false;   // a newer Visualis wrote the file
    QTimer m_saveAgain;
    QThreadPool m_files;   // one thread, so that reads and writes stay in order; destroying it waits for them
};
