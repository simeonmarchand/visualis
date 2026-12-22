#pragma once

#include "live/savedlistmodel.h"
#include "live/stagemessage.h"

#include <optional>

class QJSEngine;
class QQmlEngine;

// The library's saved stage messages (#373). LiveState holds the message that's up, and
// livestateqml.h passes it this list.
class StageMessages
#ifdef Q_MOC_RUN
    : public SavedListModel   // see SavedListModelOf
#else
    : public SavedListModelOf<visualis::StageMessage>
#endif
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)

public:
    enum Role { IdRole = Qt::UserRole + 1, TextRole, ClearAfterRole };

    explicit StageMessages(SongLibrary *songs, QObject *parent = nullptr);
    static StageMessages *create(QQmlEngine *qml, QJSEngine *);

    const visualis::StageMessageList &messages() const { return items(); }
    static int maxLength() { return visualis::kMaxStageMessageLength; }

    // The roles are messageId, text and clearAfter.
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // `clearAfter` is in seconds, and 0 means the message stays until cleared.
    Q_INVOKABLE bool add(const QString &text, int clearAfter);
    Q_INVOKABLE bool edit(const QString &id, const QString &text, int clearAfter);

    // A clear time as the operator reads it, such as "30 seconds" or "1 min 30 s".
    Q_INVOKABLE static QString timeText(int seconds);

    // Calls fillInStageMessage, for QML.
    Q_INVOKABLE static QString fillIn(const QString &text, const QString &clock, const QString &timer)
    {
        return visualis::fillInStageMessage(text, clock, timer);
    }

signals:
    // The operator edited `message` here, and `newClearTime` says whether that changed its clear
    // time. Another library's version of it isn't an edit.
    void messageEdited(const visualis::StageMessage &message, bool newClearTime);

private:
    std::optional<QString> usableText(const QString &text);
};
