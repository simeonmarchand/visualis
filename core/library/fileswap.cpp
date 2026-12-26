#include "library/fileswap.h"

#include "media/mediafiles.h"

#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>

#include <filesystem>

namespace visualis {

namespace {

Q_LOGGING_CATEGORY(lcLibrary, "visualis.library")

std::filesystem::path native(const QString &path)
{
    return QFileInfo(path).filesystemFilePath();
}

QString renameOver(const QString &from, const QString &to)
{
    std::error_code error;
    std::filesystem::rename(native(from), native(to), error);
    return error ? QString::fromStdString(error.message()) : QString();
}

} // namespace

FileSwap::FileSwap(const QString &path)
    : m_path(path)
    , m_new(path + QStringLiteral(".partial"))
    , m_previous(path + QStringLiteral(".previous"))
{
    // SQLite would apply a journal left by a crash to the new file.
    for (const QString &left : {m_new, m_new + QStringLiteral("-journal"), m_previous})
        QFile::remove(left);
}

FileSwap::~FileSwap()
{
    if (m_swapped && m_hadOld) {
        if (const QString error = renameOver(m_previous, m_path); !error.isEmpty()) {
            qCWarning(lcLibrary).noquote() << "couldn't put back" << m_path << ":" << error;
            keepOld(QStringLiteral(".unrestored"));
        }
    } else {
        if (m_swapped)
            QFile::remove(m_path);
        QFile::remove(m_previous);
    }
    QFile::remove(m_new);
}

QString FileSwap::prepare()
{
    if (QFile f(m_new); !f.open(QIODevice::ReadWrite) || !syncToDisk(f))
        return f.errorString();
    m_hadOld = QFileInfo::exists(m_path);
    if (!m_hadOld)
        return {};
    std::error_code error;
    std::filesystem::create_hard_link(native(m_path), native(m_previous), error);
    if (error)
        std::filesystem::copy_file(native(m_path), native(m_previous), error);
    return error ? QString::fromStdString(error.message()) : QString();
}

QString FileSwap::swapIn()
{
    const QString error = renameOver(m_new, m_path);
    m_swapped = error.isEmpty();
    return error;
}

void FileSwap::finish(const QString &keepOldAs)
{
    m_swapped = false;   // nothing to put back
    if (!keepOldAs.isEmpty() && m_hadOld)
        keepOld(keepOldAs);
}

void FileSwap::keepOld(const QString &suffix)
{
    QString kept = m_path + suffix;
    for (int n = 2; QFileInfo::exists(kept); ++n)
        kept = m_path + suffix + QLatin1Char('-') + QString::number(n);
    renameOver(m_previous, kept);
}

} // namespace visualis
