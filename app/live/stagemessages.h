#pragma once

#include "live/stagemessage.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <optional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class Library;
}

// The library's saved stage messages (#373), which the right rail lists and edits. LiveState holds
// the message that's up, and livestateqml.h passes it this list. Follows the open library.
class StageMessages : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ rowCount NOTIFY messagesChanged)
    // Why the last edit failed, or why the saved list couldn't be read, for the rail to show.
    // Empty after a successful edit.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)

public:
    enum Role { IdRole = Qt::UserRole + 1, TextRole, ClearAfterRole };

    explicit StageMessages(SongLibrary *songs, QObject *parent = nullptr);
    static StageMessages *create(QQmlEngine *qml, QJSEngine *);

    const visualis::StageMessageList &messages() const { return m_saved.messages; }
    QString report() const { return m_report.isEmpty() ? m_saved.error : m_report; }
    static int maxLength() { return visualis::kMaxStageMessageLength; }

    // One row per message, in list order, with the roles messageId, text and clearAfter.
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Each edit names its message by id and is saved immediately, without waiting on another
    // program's lock. An edit that can't be made or saved changes nothing, returns false, and puts
    // the reason in `report`. So does any edit while the saved list can't be read. `clearAfter` is in seconds, 0 to stay until cleared.
    Q_INVOKABLE bool add(const QString &text, int clearAfter);
    Q_INVOKABLE bool edit(const QString &id, const QString &text, int clearAfter);
    // Moves the message up (-1) or down (1). Does nothing at either end.
    Q_INVOKABLE bool move(const QString &id, int by);
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE void clearReport() { setReport({}); }

    // A clear time as the operator reads it, such as "30 seconds" or "1 min 30 s".
    Q_INVOKABLE static QString timeText(int seconds);

signals:
    void messagesChanged();
    void reportChanged();

private:
    // Reads the list again if the library's copy isn't the one shown: another library is open, or
    // an import added messages.
    void sync();
    // The row of the message with this id, or -1 after refusing the edit.
    qsizetype find(const QString &id);
    std::optional<QString> usableText(const QString &text);
    // Saves `next` and shows it.
    bool commit(const visualis::StageMessageList &next);
    void show(const visualis::StageMessagesResult &saved);
    bool refuse(const QString &why);
    void setReport(const QString &why);
    visualis::Library *library() const;

    QPointer<SongLibrary> m_songs;
    visualis::StageMessagesResult m_saved;   // as the library has it
    QString m_report;
};
