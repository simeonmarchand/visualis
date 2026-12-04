#include "scripture/itempassage.h"

#include <QJsonArray>

#include <algorithm>
#include <array>
#include <utility>

namespace visualis::itempassage {

namespace {

const QString kTranslations = QStringLiteral("translations");
const QString kLayout = QStringLiteral("layout");
const QString kPasted = QStringLiteral("pasted");
const QString kText = QStringLiteral("text");
const QString kBreaks = QStringLiteral("breaks");

constexpr std::array<std::pair<PassageLayout, const char *>, 3> kLayouts{{
    {PassageLayout::Single, "single"},
    {PassageLayout::SideBySide, "side_by_side"},
    {PassageLayout::Alternating, "alternating"},
}};

const QString kBefore = QStringLiteral("before");
const QString kNotBefore = QStringLiteral("not_before");

// Sets `key` to `value`, or takes it out when `value` is empty, so the defaults store as {}.
void setOrRemove(QJsonObject &o, const QString &key, const QJsonValue &value)
{
    const bool empty = (value.isArray() && value.toArray().isEmpty()) || (value.isObject() && value.toObject().isEmpty())
                       || value.isNull() || value.isUndefined();
    if (empty)
        o.remove(key);
    else
        o.insert(key, value);
}

} // namespace

QString layoutName(PassageLayout layout)
{
    for (const auto &[l, name] : kLayouts) {
        if (l == layout)
            return QString::fromLatin1(name);
    }
    return QStringLiteral("single");
}

std::optional<PassageLayout> layoutFromName(const QString &name)
{
    for (const auto &[l, n] : kLayouts) {
        if (name == QLatin1String(n))
            return l;
    }
    return std::nullopt;
}

QStringList translations(const QJsonObject &passage)
{
    QStringList out;
    for (const QJsonValue &v : passage.value(kTranslations).toArray()) {
        const QString abbrev = v.toString().trimmed();
        if (!abbrev.isEmpty() && !out.contains(abbrev, Qt::CaseInsensitive))
            out << abbrev;
    }
    return out;
}

void setTranslations(QJsonObject &passage, const QStringList &abbrevs)
{
    QJsonObject read{{kTranslations, QJsonArray::fromStringList(abbrevs)}};
    setOrRemove(passage, kTranslations, QJsonArray::fromStringList(translations(read)));
}

void chooseTranslation(QJsonObject &passage, const QString &abbrev, bool chosen, const QString &churchDefault)
{
    if (abbrev.trimmed().isEmpty())
        return;
    QStringList own = translations(passage);
    if (layout(passage) == PassageLayout::Single) {
        if (chosen)
            setTranslations(passage, {abbrev});
        return;
    }
    if (chosen) {
        if (own.isEmpty() && !churchDefault.isEmpty())
            own << churchDefault;   // the default it showed stays, and this one joins it
        own << abbrev;              // a second copy is dropped by setTranslations
    } else {
        own.removeIf([&](const QString &a) { return a.compare(abbrev, Qt::CaseInsensitive) == 0; });
    }
    setTranslations(passage, own);
}

PassageLayout layout(const QJsonObject &passage)
{
    return layoutFromName(passage.value(kLayout).toString()).value_or(PassageLayout::Single);
}

void setLayout(QJsonObject &passage, PassageLayout layout)
{
    setOrRemove(passage, kLayout, layout == PassageLayout::Single ? QJsonValue() : QJsonValue(layoutName(layout)));
}

QStringList pastedTranslations(const QJsonObject &passage)
{
    QStringList out;
    const QJsonObject pasted = passage.value(kPasted).toObject();
    for (auto it = pasted.begin(); it != pasted.end(); ++it) {
        if (it.value().isObject() && !it.value().toObject().value(kText).toString().isEmpty())
            out << it.key();
    }
    std::sort(out.begin(), out.end());
    return out;
}

QString pastedText(const QJsonObject &passage, const QString &abbrev)
{
    return passage.value(kPasted).toObject().value(abbrev).toObject().value(kText).toString();
}

void setPastedText(QJsonObject &passage, const QString &abbrev, const QString &text)
{
    QJsonObject pasted = passage.value(kPasted).toObject();
    if (text.isEmpty()) {
        pasted.remove(abbrev);
    } else {
        QJsonObject entry = pasted.value(abbrev).toObject();   // keeps keys this version doesn't know
        entry.insert(kText, text);
        pasted.insert(abbrev, entry);
    }
    setOrRemove(passage, kPasted, pasted);
}

QHash<QString, SlideBreak> breaks(const QJsonObject &passage)
{
    QHash<QString, SlideBreak> out;
    const QJsonObject stored = passage.value(kBreaks).toObject();
    for (auto it = stored.begin(); it != stored.end(); ++it) {
        const QString value = it.value().toString();
        if (value == kBefore)
            out.insert(it.key(), SlideBreak::Before);
        else if (value == kNotBefore)
            out.insert(it.key(), SlideBreak::NotBefore);
    }
    return out;
}

void setBreak(QJsonObject &passage, const QString &verseId, std::optional<SlideBreak> slideBreak)
{
    QJsonObject stored = passage.value(kBreaks).toObject();
    if (!slideBreak)
        stored.remove(verseId);
    else
        stored.insert(verseId, *slideBreak == SlideBreak::Before ? kBefore : kNotBefore);
    setOrRemove(passage, kBreaks, stored);
}

void clearBreaks(QJsonObject &passage)
{
    passage.remove(kBreaks);
}

} // namespace visualis::itempassage
