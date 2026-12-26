#pragma once

#include <QString>

namespace visualis {

// Replaces a file with one written beside it, so that a crash leaves either the old file or the new one whole.
// The slow part is prepare(). After it, swapIn(), finish() and the destructor only rename and remove files, so
// they can run on the GUI thread. Destroying the object before finish() puts everything back.
//   <path>.partial    the new file while it's written
//   <path>.previous   the old file until finish()
// If the old file can't be put back, it's kept as <path>.unrestored.
class FileSwap
{
public:
    // Removes the files that a crash left under the two names, and SQLite's journal for the new file.
    explicit FileSwap(const QString &path);
    ~FileSwap();
    FileSwap(const FileSwap &) = delete;
    FileSwap &operator=(const FileSwap &) = delete;

    // Where to write the new file.
    QString newFile() const { return m_new; }
    // Waits until the new file is on the disk, and keeps the old one under its second name. On a disk without
    // hard links, such as exFAT, this copies the old file. Returns an error, or empty.
    QString prepare();
    // Puts the new file in place. Returns an error, or empty.
    QString swapIn();
    // Keeps the new file. Removes the old one, or renames it to `path` + `keepOldAs` when that isn't empty.
    void finish(const QString &keepOldAs = {});

private:
    // Renames the old file to `path` + `suffix`, or to one with a number after it when that name is taken.
    void keepOld(const QString &suffix);

    const QString m_path;
    const QString m_new;
    const QString m_previous;
    bool m_hadOld = false;
    bool m_swapped = false;
};

} // namespace visualis
