#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <optional>

namespace visualis {

// The JSON for a list in a library export, such as the stage messages (#373), the stage timers (#372)
// the slide labels (#405) or the song usage entries (#378). The library also saves the stage messages,
// the stage timers and the slide labels in this format, each as one setting (savedliststore.h).

// The list as read.
template <typename T>
struct SavedList {
    QList<T> items;
    // The entries that couldn't be read, or that repeat an earlier entry's id, as stored.
    // savedListToJson writes them back, so an edit never loses them.
    QJsonArray skipped;
    QStringList warnings;   // what was skipped or changed
    QString error;          // set when the text isn't a JSON array; the rest is then empty
    // Whether the library has never saved the list, so `items` are its kind's built-ins, if any.
    bool unsaved = false;
    bool operator==(const SavedList &) const = default;
};

// Describes how one kind of list is stored as JSON. T has a QUuid `id`.
template <typename T>
struct JsonListKind {
    QString one;    // "stage message"
    QString many;   // "stage messages"
    QJsonObject (*toJson)(const T &);
    // Returns nothing for an entry that can't be used. `problem` says what was wrong with the entry,
    // or with a part of it that was changed.
    std::optional<T> (*fromJson)(const QJsonValue &, QString *problem);
};

// A kind of list that the library saves as one setting.
template <typename T>
struct SavedListKind : JsonListKind<T> {
    QString setting;   // the library setting that holds the list
    // The items in a library that has never saved the list (#405). None if null. Their ids are fixed,
    // so two libraries agree on them.
    QList<T> (*builtIns)() = nullptr;
};

// `text` with a capital first letter, to start a line in a report.
inline QString capitalized(const QString &text)
{
    return text.left(1).toUpper() + text.mid(1);
}

template <typename T>
QString savedListToJson(const JsonListKind<T> &kind, const QList<T> &items, const QJsonArray &skipped = {})
{
    QJsonArray array;
    for (const T &item : items)
        array.append(kind.toJson(item));
    for (const QJsonValue &v : skipped)
        array.append(v);
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

// Reads a list one entry at a time. Calls visit(index, stored, item, problem) for each entry, where
// `item` is empty if the entry can't be used or repeats an earlier entry's id, and `problem` says what
// was wrong, if anything. Returns false when `json` isn't an array.
template <typename T, typename Visit>
bool visitJsonList(const JsonListKind<T> &kind, const QByteArray &json, Visit visit)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isArray())
        return false;
    QSet<QUuid> seen;
    const QJsonArray entries = doc.array();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        QString problem;
        std::optional<T> item = kind.fromJson(entries[i], &problem);
        if (item && seen.contains(item->id)) {
            problem = QStringLiteral("its id is used twice");
            item.reset();
        }
        if (item)
            seen.insert(item->id);
        visit(i, entries[i], item, problem);
    }
    return true;
}

// The report's line for a problem with the entry at `index`.
template <typename T>
QString entryProblem(const JsonListKind<T> &kind, qsizetype index, bool skipped, const QString &problem)
{
    return QStringLiteral("%1 %2%3: %4.")
        .arg(capitalized(kind.one), QString::number(index + 1), skipped ? QStringLiteral(" was skipped") : QString(),
             problem);
}

template <typename T>
SavedList<T> savedListFromJson(const JsonListKind<T> &kind, const QString &json)
{
    SavedList<T> result;
    const bool isList = visitJsonList(kind, json.toUtf8(), [&](qsizetype i, const QJsonValue &stored,
                                                               const std::optional<T> &item, const QString &problem) {
        if (!problem.isEmpty())
            result.warnings << entryProblem(kind, i, !item, problem);
        if (item)
            result.items << *item;
        else
            result.skipped.append(stored);
    });
    if (!isList)
        result.error = QStringLiteral("The saved %1 couldn't be read.").arg(kind.many);
    return result;
}

} // namespace visualis
