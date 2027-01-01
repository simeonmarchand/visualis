#pragma once

#include "scripture/apibibletext.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>

// The open library's text from API.Bible, in memory and in its file (#208, Phase 4 spec section 8).
//
// Memory has the whole truth. Each change marks it unsaved, and a save writes all of it, one save at a time and off
// the GUI thread. So text that was removed is gone from the file with the next save that works. A save that fails
// is tried again, and close() and quitting write what is still unsaved.
class ApiBibleStore : public QObject
{
    Q_OBJECT

public:
    explicit ApiBibleStore(QObject *parent = nullptr);
    ~ApiBibleStore() override;   // as close(), and waits for the write

    // Reads the file at `path`, and says so with opened(). There may be none yet.
    void open(const QString &path);
    // Forgets the text, and writes what isn't saved yet.
    void close();
    // Whether the file was read. Until then `chapters` is empty, and keep() must not be called.
    bool isOpen() const { return m_open; }
    const visualis::FetchedChapters &chapters() const { return m_chapters; }

    void keep(const visualis::ChapterId &id, const visualis::FetchedChapter &chapter);
    // These two also work while the file is being read.
    void remove(const QString &bibleId);
    void removeAll();
    // Deletes the text that is too old to show. Returns whether there was any.
    bool deleteOld();

    // For tests: how long to wait before trying a failed save again.
    void setRetryMs(int ms) { m_saveAgain.setInterval(ms); }

signals:
    void opened();

private:
    // What is removed before the file was read.
    struct Removal {
        bool all = false;
        QSet<QString> bibles;
        // Returns whether `chapters` had any of it.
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
