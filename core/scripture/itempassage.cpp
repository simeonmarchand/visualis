#include "scripture/itempassage.h"

#include "scripture/reference.h"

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
const QString kFor = QStringLiteral("for");
const QString kEarlierReference = QStringLiteral("an earlier reference");   // never reads as verses
const QString kBreaks = QStringLiteral("breaks");
const QString kReferenceTemplate = QStringLiteral("referenceTemplate");

constexpr std::array<std::pair<PassageLayout, const char *>, 3> kLayouts{{
    {PassageLayout::Single, "single"},
    {PassageLayout::SideBySide, "side_by_side"},
    {PassageLayout::Alternating, "alternating"},
}};

const QString kBefore = QStringLiteral("before");
const QString kNotBefore = QStringLiteral("not_before");

// The stored key of `abbrev`'s pasted entry, whatever case it was written in; empty for none.
QString pastedKey(const QJsonObject &pasted, const QString &abbrev)
{
    for (auto it = pasted.begin(); it != pasted.end(); ++it) {
        if (it.key().compare(abbrev, Qt::CaseInsensitive) == 0)
            return it.key();
    }
    return {};
}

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

// Text pasted before #210 didn't record which reference it was for. It was for `before`,
// the reference the reading had. With no `before`, nothing records its verses, so it fits
// none from now on.
void recordPastedBefore210(QJsonObject &passage, const QString &before)
{
    if (!passage.value(kPasted).isObject())
        return;
    const QString pastedWith = before.trimmed().isEmpty() ? kEarlierReference : before.trimmed();
    QJsonObject pasted = passage.value(kPasted).toObject();
    for (auto it = pasted.begin(); it != pasted.end(); ++it) {
        QJsonObject entry = it.value().toObject();
        if (it.value().isObject() && !entry.value(kText).toString().isEmpty() && entry.value(kFor).toString().isEmpty()) {
            entry.insert(kFor, pastedWith);
            it.value() = entry;
        }
    }
    passage.insert(kPasted, pasted);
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

QUuid referenceTemplate(const QJsonObject &passage)
{
    return QUuid::fromString(passage.value(kReferenceTemplate).toString());
}

void setReferenceTemplate(QJsonObject &passage, const QUuid &templateId)
{
    setOrRemove(passage, kReferenceTemplate,
                templateId.isNull() ? QJsonValue() : QJsonValue(templateId.toString(QUuid::WithoutBraces)));
}

QStringList pastedTranslations(const QJsonObject &passage)
{
    QStringList out;
    const QJsonObject pasted = passage.value(kPasted).toObject();
    for (auto it = pasted.begin(); it != pasted.end(); ++it) {
        if (it.value().isObject() && !it.value().toObject().value(kText).toString().isEmpty())
            out << it.key().toUpper();
    }
    std::sort(out.begin(), out.end());
    out.removeDuplicates();   // "nlt" and "NLT" from a hand-edited file are one translation
    return out;
}

QString pastedText(const QJsonObject &passage, const QString &abbrev)
{
    const QJsonObject pasted = passage.value(kPasted).toObject();
    const QString key = pastedKey(pasted, abbrev);
    return key.isEmpty() ? QString() : pasted.value(key).toObject().value(kText).toString();
}

QString setPastedText(QJsonObject &passage, const QString &abbrev, const QString &text, const QString &reference)
{
    QJsonObject pasted = passage.value(kPasted).toObject();
    const QString old = pastedKey(pasted, abbrev);
    if (text.size() > kMaxPastedLength)
        return QStringLiteral("The pasted %1 is %2 characters long; a reading keeps at most %3.")
            .arg(abbrev.toUpper())
            .arg(text.size())
            .arg(kMaxPastedLength);
    if (!text.isEmpty() && old.isEmpty() && pastedTranslations(passage).size() >= kMaxPastedTranslations)
        return QStringLiteral("A reading keeps pasted text for at most %1 translations.").arg(kMaxPastedTranslations);
    QJsonObject entry = old.isEmpty() ? QJsonObject() : pasted.value(old).toObject();   // keeps keys this version doesn't know
    // The text the reading already keeps stays for the reference it was pasted for. Its
    // repeated verses are parsed against that reference (#444).
    const bool keepsFor = text == entry.value(kText).toString() && !entry.value(kFor).toString().isEmpty()
                          && pastedFits(passage, abbrev, reference);
    if (!old.isEmpty())
        pasted.remove(old);
    if (!text.isEmpty()) {
        entry.insert(kText, text);
        if (!keepsFor)
            entry.insert(kFor, reference.trimmed());
        pasted.insert(abbrev.toUpper(), entry);
    }
    setOrRemove(passage, kPasted, pasted);
    return {};
}

bool showsPasted(const QJsonObject &passage, const QString &abbrev)
{
    return !pastedText(passage, abbrev).isEmpty();
}

QString pastedFor(const QJsonObject &passage, const QString &abbrev)
{
    const QJsonObject pasted = passage.value(kPasted).toObject();
    const QString key = pastedKey(pasted, abbrev);
    return key.isEmpty() ? QString() : pasted.value(key).toObject().value(kFor).toString();
}

bool pastedFits(const QJsonObject &passage, const QString &abbrev, const QString &reference)
{
    if (pastedText(passage, abbrev).isEmpty())
        return false;
    const QString pastedWith = pastedFor(passage, abbrev);
    return pastedWith.isEmpty() || sameVerses(pastedWith, reference);
}

QString pastedAgainst(const QJsonObject &passage, const QString &abbrev, const QString &reference)
{
    if (!pastedFits(passage, abbrev, reference))
        return {};
    const QString pastedWith = pastedFor(passage, abbrev);
    return pastedWith.isEmpty() ? reference : pastedWith;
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

bool setBreak(QJsonObject &passage, const QString &verseId, std::optional<SlideBreak> slideBreak)
{
    QJsonObject stored = passage.value(kBreaks).toObject();
    if (!slideBreak) {
        stored.remove(verseId);
    } else {
        if (!stored.contains(verseId) && stored.size() >= kMaxBreaks)
            return false;
        stored.insert(verseId, *slideBreak == SlideBreak::Before ? kBefore : kNotBefore);
    }
    setOrRemove(passage, kBreaks, stored);
    return true;
}

void clearBreaks(QJsonObject &passage)
{
    passage.remove(kBreaks);
}

ReferenceChange referenceChanged(QJsonObject &passage, const QString &before, const QString &after)
{
    ReferenceChange change;
    // Record `before` even when `after` names the same verses. The repeats of an overlapping
    // reference then still match after the reference merges (#447).
    recordPastedBefore210(passage, before);
    if (sameVerses(before, after))
        return change;
    for (const QString &abbrev : pastedTranslations(passage)) {
        if (!pastedFits(passage, abbrev, after))
            change.pastedForOtherVerses << abbrev;
    }
    change.breaksReset = !breaks(passage).isEmpty();
    clearBreaks(passage);
    return change;
}

QStringList trimToLimits(QJsonObject &passage)
{
    QStringList warnings;
    if (passage.contains(kPasted)) {
        QJsonObject pasted = passage.value(kPasted).toObject();
        // Keys are stored upper-case; one in another case ("nlt", from a hand-edited file)
        // takes that form, or goes when the upper-case one is already there.
        QStringList sameTranslation;
        for (const QString &key : pasted.keys()) {
            const QString upper = key.toUpper();
            if (key == upper)
                continue;
            if (pasted.contains(upper))
                sameTranslation << key;
            else
                pasted.insert(upper, pasted.value(key));
            pasted.remove(key);
        }
        if (!sameTranslation.isEmpty())
            warnings << QStringLiteral("Pasted text under %1 was left out: the reading has it under the same name "
                                       "in capitals.")
                            .arg(sameTranslation.join(QStringLiteral(", ")));
        QStringList tooLong;
        for (const QString &key : pasted.keys()) {
            if (pasted.value(key).toObject().value(kText).toString().size() > kMaxPastedLength) {
                pasted.remove(key);
                tooLong << key;
            }
        }
        if (!tooLong.isEmpty())
            warnings << QStringLiteral("The pasted %1 was over %2 characters long, so it was left out.")
                            .arg(tooLong.join(QStringLiteral(", ")))
                            .arg(kMaxPastedLength);
        const QStringList kept = pasted.keys();   // sorted
        if (kept.size() > kMaxPastedTranslations) {
            const QStringList dropped = kept.mid(kMaxPastedTranslations);
            for (const QString &key : dropped)
                pasted.remove(key);
            warnings << QStringLiteral("Pasted text for %1 was left out: a reading keeps at most %2 translations.")
                            .arg(dropped.join(QStringLiteral(", ")))
                            .arg(kMaxPastedTranslations);
        }
        setOrRemove(passage, kPasted, pasted);
    }
    QJsonObject stored = passage.value(kBreaks).toObject();
    if (stored.size() > kMaxBreaks) {
        const QStringList ids = stored.keys();
        for (const QString &id : ids.mid(kMaxBreaks))
            stored.remove(id);
        passage.insert(kBreaks, stored);
        warnings << QStringLiteral("%1 moved slide breaks were left out: a reading keeps at most %2.")
                        .arg(ids.size() - kMaxBreaks)
                        .arg(kMaxBreaks);
    }
    return warnings;
}

} // namespace visualis::itempassage
