#include "grouplist.h"

#include "labels.h"
#include "library/hexcolor.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace visualis {

GroupList builtInGroups()
{
    // The Elevated Slate group tag colors (#266). The Theme.group* colors in the UI match them.
    static const QString verse = "#4A90E2", chorus = "#E05263", bridge = "#9B51E0", green = "#27AE60",
                         misc = "#E2A03F";
    static const GroupList list = [] {
        GroupList l;
        const QList<std::pair<QString, QString>> entries = {
            {"Verse", verse},           {"Pre-Chorus", green},     {"Chorus", chorus},
            {"Post-Chorus", chorus},    {"Bridge", bridge},        {"Refrain", green},
            {"Tag", green},             {"Vamp", green},           {"Intro", misc},
            {"Outro", misc},            {"Ending", misc},          {"Interlude", misc},
            {"Instrumental", misc},     {"Turnaround", misc},      {"Breakdown", misc},
        };
        for (const auto &[name, color] : entries)
            l << GroupPreset{name, color, name.left(1)};
        return l;
    }();
    return list;
}

QString defaultGroupColor(const QString &label)
{
    static const GroupMatcher builtIn;
    return builtIn.color(label);
}

GroupMatcher::GroupMatcher(GroupList list)
    : m_list(std::move(list))
{
    for (const GroupPreset &p : std::as_const(m_list)) {
        const SectionLabel l = parseLabel(p.name);
        m_parsed << Parsed{l.kind, l.number};
    }
}

const GroupPreset *GroupMatcher::find(const QString &label) const
{
    const SectionLabel want = parseLabel(label);
    if (want.kind.isEmpty())
        return nullptr;
    const GroupPreset *unnumbered = nullptr;
    for (qsizetype i = 0; i < m_list.size(); ++i) {
        const Parsed &have = m_parsed[i];
        if (have.kind != want.kind)
            continue;
        if (have.number == want.number)
            return &m_list[i];
        if (!have.number && !unnumbered)
            unnumbered = &m_list[i];
    }
    return unnumbered;
}

QString GroupMatcher::color(const QString &label) const
{
    const GroupPreset *p = find(label);
    return p ? p->color : QString();
}

QString GroupMatcher::hotKey(const QString &label) const
{
    if (const GroupPreset *p = find(label))
        return p->hotKey;
    return normalizedHotKey(label.trimmed().left(1));
}

qsizetype GroupMatcher::sameAs(const QString &name, qsizetype except) const
{
    const SectionLabel want = parseLabel(name);
    for (qsizetype i = 0; i < m_list.size(); ++i) {
        if (i != except && m_parsed[i].kind == want.kind && m_parsed[i].number == want.number)
            return i;
    }
    return -1;
}

QString normalizedHotKey(const QString &key)
{
    const QString k = key.trimmed().toUpper();
    return k.size() == 1 && k[0] >= 'A' && k[0] <= 'Z' ? k : QString();
}

QString groupListToJson(const GroupList &list, const QJsonArray &skipped)
{
    QJsonArray array;
    for (const GroupPreset &p : list)
        array.append(QJsonObject{{"name", p.name}, {"color", p.color}, {"hotKey", p.hotKey}});
    for (const QJsonValue &entry : skipped)
        array.append(entry);
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

SavedGroups groupListFromJson(const QString &json)
{
    SavedGroups result;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray()) {
        result.error = QStringLiteral("it's damaged");
        return result;
    }
    GroupList list;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        const QString name = o.value("name").toString().trimmed();
        if (name.isEmpty()) {
            result.warnings << QStringLiteral("Skipped a group with no name.");
            result.skipped.append(v);
            continue;
        }
        const QString color = o.value("color").toString();
        const std::optional<QString> stored = storedColor(color);
        GroupPreset p{name, stored.value_or(QString()), normalizedHotKey(o.value("hotKey").toString())};
        if (!stored)
            result.warnings << QStringLiteral("Group \"%1\": dropped the color \"%2\".").arg(name, color);
        if (p.hotKey.isEmpty() && !o.value("hotKey").toString().isEmpty())
            result.warnings << QStringLiteral("Group \"%1\": dropped the hot key \"%2\".").arg(name, o.value("hotKey").toString());
        list << p;
    }
    if (list.isEmpty() && !result.skipped.isEmpty())
        result.error = QStringLiteral("it's damaged (no group can be used)");
    else
        result.groups = list;
    return result;
}

} // namespace visualis
