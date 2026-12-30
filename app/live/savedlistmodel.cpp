#include "live/savedlistmodel.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSavedLists, "visualis.savedlists")

SavedListModel::SavedListModel(SongLibrary *songs, QObject *parent)
    : QAbstractListModel(parent)
    , m_songs(songs)
{
    // This is connected before any binding, so a binding reads the new revision.
    connect(this, &SavedListModel::listChanged, this, [this] { ++m_revision; });
    if (!m_songs)
        return;
    connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
        sync();
        setReport({});   // a reason belongs to the library it happened in
    });
    connect(m_songs, &SongLibrary::itemsImported, this, [this] { sync(); });
}

QVariantMap SavedListModel::fields(const QString &id) const
{
    QVariantMap fields;
    const qsizetype row = rowOf(id);
    if (row < 0)
        return fields;
    const QHash<int, QByteArray> names = roleNames();
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        fields.insert(QString::fromUtf8(it.value()), data(index(int(row)), it.key()));
    return fields;
}

void SavedListModel::setReport(const QString &why)
{
    if (m_report != why) {
        m_report = why;
        emit reportChanged();
    }
}

bool SavedListModel::refuse(const QString &why)
{
    logProblem(why);
    setReport(why);
    return false;
}

void SavedListModel::logProblem(const QString &problem)
{
    qCWarning(lcSavedLists).noquote() << problem;
}
