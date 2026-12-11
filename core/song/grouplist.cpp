#include "grouplist.h"

#include "labels.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace visualis {

namespace {

QString normalizedColor(const QString &color)
{
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    return hex.match(color).hasMatch() ? color.toUpper() : QString();
}

} // namespace

GroupList builtInGroups()
{
    // The Elevated Slate group-tag colors (#266); Theme.group* in the UI match them.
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

const GroupPreset *findGroup(const GroupList &list, const QString &label)
{
    const SectionLabel want = parseLabel(label);
    if (want.kind.isEmpty())
        return nullptr;
    const GroupPreset *unnumbered = nullptr;
    for (const GroupPreset &p : list) {
        const SectionLabel have = parseLabel(p.name);
        if (have.kind != want.kind)
            continue;
        if (have.number == want.number)
            return &p;
        if (!have.number && !unnumbered)
            unnumbered = &p;
    }
    return unnumbered;
}

QString groupColor(const GroupList &list, const QString &label)
{
    const GroupPreset *p = findGroup(list, label);
    return p ? p->color : QString();
}

QString groupHotKey(const GroupList &list, const QString &label)
{
    if (const GroupPreset *p = findGroup(list, label))
        return p->hotKey;
    return normalizedHotKey(label.trimmed().left(1));
}

QString normalizedHotKey(const QString &key)
{
    const QString k = key.trimmed().toUpper();
    return k.size() == 1 && k[0] >= 'A' && k[0] <= 'Z' ? k : QString();
}

QString groupListToJson(const GroupList &list)
{
    QJsonArray array;
    for (const GroupPreset &p : list)
        array.append(QJsonObject{{"name", p.name}, {"color", p.color}, {"hotKey", p.hotKey}});
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

GroupList groupListFromJson(const QString &json, QStringList *warnings)
{
    auto warn = [&](const QString &w) {
        if (warnings)
            *warnings << w;
    };
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray()) {
        warn(QStringLiteral("The group list couldn't be read, so the built-in one is used."));
        return builtInGroups();
    }
    GroupList list;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        const QString name = o.value("name").toString().trimmed();
        if (name.isEmpty()) {
            warn(QStringLiteral("Skipped a group with no name."));
            continue;
        }
        GroupPreset p{name, normalizedColor(o.value("color").toString()), normalizedHotKey(o.value("hotKey").toString())};
        if (p.color.isEmpty() && !o.value("color").toString().isEmpty())
            warn(QStringLiteral("Group \"%1\": dropped the color \"%2\".").arg(name, o.value("color").toString()));
        if (p.hotKey.isEmpty() && !o.value("hotKey").toString().isEmpty())
            warn(QStringLiteral("Group \"%1\": dropped the hot key \"%2\".").arg(name, o.value("hotKey").toString()));
        list << p;
    }
    return list;
}

} // namespace visualis
