#include "text/htmltext.h"

#include <QHash>
#include <QSet>
#include <QStringList>

namespace visualis {

namespace {

// Where the element `name` ends with `</name>` after `from`, or the end of `html`.
qsizetype afterElement(const QString &html, const QString &name, qsizetype from)
{
    const qsizetype close = html.indexOf(QStringLiteral("</") + name, from, Qt::CaseInsensitive);
    const qsizetype end = close < 0 ? -1 : html.indexOf(QLatin1Char('>'), close);
    return end < 0 ? html.size() : end + 1;
}

// The character that `entity` represents, for example "amp", "copy", "#233" or "#x2014". Empty when it's unknown.
QString entityText(const QString &entity)
{
    static const QHash<QString, QString> named = {
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", " "},
        {"copy", QStringLiteral("©")}, {"reg", QStringLiteral("®")},
    };
    if (!entity.startsWith(QLatin1Char('#')))
        return named.value(entity);
    const bool hex = entity.size() > 1 && entity[1].toLower() == QLatin1Char('x');
    bool ok = false;
    const uint code = entity.mid(hex ? 2 : 1).toUInt(&ok, hex ? 16 : 10);
    if (!ok || code < 0x20 || code > 0x10ffff || QChar::isSurrogate(code))
        return {};
    return QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1);
}

} // namespace

QString plainTextOfHtml(const QString &html, const std::atomic_bool *stop)
{
    static const QSet<QString> dropped = {"head", "script", "style", "ul"};
    static const QSet<QString> inlined = {"a", "b", "i", "em", "strong", "span", "sup", "sub", "u", "small", "font"};
    QString out;
    qsizetype at = html.startsWith(QChar(0xfeff)) ? 1 : 0;
    while (at < html.size()) {
        if (stop && *stop)
            return {};
        const QChar c = html[at];
        if (c == QLatin1Char('<')) {
            const qsizetype end = html.indexOf(QLatin1Char('>'), at);
            if (end < 0)
                break;
            qsizetype nameEnd = at + 1;
            while (nameEnd < end && (html[nameEnd].isLetterOrNumber() || (nameEnd == at + 1 && html[nameEnd] == QLatin1Char('/'))))
                ++nameEnd;
            const QString tag = html.mid(at + 1, nameEnd - at - 1).toLower();
            if (dropped.contains(tag)) {
                at = afterElement(html, tag, end);
            } else {
                if (!inlined.contains(tag.startsWith(QLatin1Char('/')) ? tag.mid(1) : tag))
                    out += QLatin1Char('\n');
                at = end + 1;
            }
            continue;
        }
        if (c == QLatin1Char('&')) {
            // No entity is longer. Searching to the end from each & would take minutes on a crafted page.
            const qsizetype length = QStringView(html).sliced(at).first(qMin<qsizetype>(12, html.size() - at)).indexOf(u';');
            if (const QString text = length > 0 ? entityText(html.mid(at + 1, length - 1)) : QString(); !text.isEmpty()) {
                out += text;
                at += length + 1;
                continue;
            }
        }
        out += c.isSpace() ? QLatin1Char(' ') : c;
        ++at;
    }
    QStringList lines;
    for (const QString &line : out.split(QLatin1Char('\n'))) {
        if (const QString words = line.simplified(); !words.isEmpty())
            lines << words;
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace visualis
