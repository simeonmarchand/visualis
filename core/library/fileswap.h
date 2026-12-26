#pragma once

#include <QString>

namespace visualis {

// Replaces a file with one written beside it, so that a crash leaves one or the other whole. The slow
// part is prepare(). After it, swapIn(), finish() and the destructor only rename and remove files, so they can run on
// the GUI thread. Until finish(), destroying it puts everything back.
//   <path>.partial    the new file while it's written
//   <path>.previous   the old file until finish()
class FileSwap
{
public:
    // Removes what a crash left under the two names, and SQLite's journal for the new file.
    explicit FileSwap(const QString &path);
    ~FileSwap();
    FileSwap(const FileSwap &) = delete;
    FileSwap &operator=(const FileSwap &) = delete;

    // Where to write the new file.
    QString newFile() const { return m_new; }
    // Waits until the new file is on the disk, and keeps the old one under its second name. That's a copy on
    // a disk without hard links, such as exFAT. Returns an error, or empty.
    QString prepare();
    // Puts the new file in place. Returns an error, or empty.
    QString swapIn();
    // Keeps the new file. The old one is removed, or renamed to `path` + `keepOldAs` when that isn't empty.
    void finish(const QString &keepOldAs = {});

private:
    const QString m_path;
    const QString m_new;
    const QString m_previous;
    bool m_hadOld = false;
    bool m_swapped = false;
};

} // namespace visualis
