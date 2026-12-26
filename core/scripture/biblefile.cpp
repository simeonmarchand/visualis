#include "scripture/biblefile.h"

#include "deck/zipreader.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QXmlStreamReader>

namespace visualis {

namespace {

constexpr qint64 kMaxNoticeBytes = 256 * 1024;
constexpr qsizetype kMaxNoticeLength = 4000;

QString baseName(const QString &entry)
{
    return entry.mid(entry.lastIndexOf(QLatin1Char('/')) + 1);
}

// Where `name` ends in `</name>` after `from`, or the end of `html`.
qsizetype afterElement(const QString &html, const QString &name, qsizetype from)
{
    const qsizetype close = html.indexOf(QStringLiteral("</") + name, from, Qt::CaseInsensitive);
    const qsizetype end = close < 0 ? -1 : html.indexOf(QLatin1Char('>'), close);
    return end < 0 ? html.size() : end + 1;
}

// The character `entity` stands for: "amp", "copy", "#233", "#x2014". Empty when it's unknown.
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

// The words of an HTML page, a line for each paragraph. eBible.org's links to other pages (its
// lists) are left out. Written by hand so that it takes one pass over any input.
QString plainTextOf(const QString &html)
{
    static const QSet<QString> dropped = {"head", "script", "style", "ul"};
    static const QSet<QString> inlined = {"a", "b", "i", "em", "strong", "span", "sup", "sub", "u", "small", "font"};
    QString out;
    qsizetype at = 0;
    while (at < html.size()) {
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
            const qsizetype end = html.indexOf(QLatin1Char(';'), at);
            if (const QString text = end > at && end - at < 12 ? entityText(html.mid(at + 1, end - at - 1)) : QString();
                !text.isEmpty()) {
                out += text;
                at = end + 1;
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
    const QString text = lines.join(QLatin1Char('\n'));
    return text.size() > kMaxNoticeLength ? text.left(kMaxNoticeLength) + QStringLiteral("…") : text;
}

// The XML of the one Bible in the zip at `path`, and the zip's notice, into `out`.
QByteArray fromZip(const QString &path, const std::atomic_bool *stop, const BibleFileLimits &limits, BibleFile &out)
{
    ZipReader zip(path);
    QStringList bibles;
    QString notice;
    for (const QString &name : zip.names()) {
        const QString base = baseName(name);
        if (name.startsWith(QLatin1String("__MACOSX/")) || base.startsWith(QLatin1String("._")))
            continue;   // what Finder adds beside each file
        if (base.endsWith(QLatin1String("_usfx.xml"), Qt::CaseInsensitive))
            bibles << name;
        else if (base.compare(QLatin1String("copr.htm"), Qt::CaseInsensitive) == 0)
            notice = name;
    }
    const QString zipName = QFileInfo(path).fileName();
    if (bibles.size() != 1) {
        out.error = bibles.isEmpty()
            ? QStringLiteral("\"%1\" has no \"_usfx.xml\" file in it. On eBible.org, choose the USFX download.").arg(zipName)
            : QStringLiteral("\"%1\" has more than one Bible in it. Install them one at a time.").arg(zipName);
        return {};
    }
    out.source = baseName(bibles.first());
    const QByteArray xml = zip.read(bibles.first(), limits.maxBytes, stop);
    if (xml.isEmpty()) {
        // Read again up to the limit to say which it was.
        const bool tooLarge = zip.readStart(bibles.first(), limits.maxBytes + 1, stop).size() > limits.maxBytes;
        out.error = tooLarge ? QStringLiteral("\"%1\" is too large to be a Bible.").arg(out.source)
                             : QStringLiteral("\"%1\" is damaged. Download it again.").arg(zipName);
        return {};
    }
    if (!notice.isEmpty())
        out.notice = plainTextOf(QString::fromUtf8(zip.read(notice, kMaxNoticeBytes, stop)).remove(QChar(0xfeff)));
    return xml;
}

QByteArray fromXml(QFile &file, const BibleFileLimits &limits, BibleFile &out)
{
    out.source = QFileInfo(file).fileName();
    const QByteArray xml = file.read(limits.maxBytes + 1);
    if (xml.size() <= limits.maxBytes)
        return xml;
    out.error = QStringLiteral("\"%1\" is too large to be a Bible.").arg(out.source);
    return {};
}

} // namespace

BibleFile readBibleFile(const QString &path, const std::atomic_bool *stop, const BibleFileLimits &limits)
{
    BibleFile out;
    const auto refused = [&out](const QString &error) {
        out.text = {};
        out.books = out.verses = 0;
        out.error = error;
        return out;
    };
    const auto stopped = [stop] { return stop && *stop; };
    const QString name = QFileInfo(path).fileName();

    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly))
        return refused(QStringLiteral("\"%1\" can't be read.").arg(name));
    QByteArray xml = file.peek(4) == QByteArrayView("PK\3\4") ? fromZip(path, stop, limits, out) : fromXml(file, limits, out);
    if (!stopped() && !out.error.isEmpty())
        return refused(out.error);

    if (!stopped()) {
        // A USFX file with letters that aren't UTF-8 can fail before its first element. The import says so.
        QXmlStreamReader start(xml);
        const bool isUsfx = start.readNextStartElement() ? start.name() == QLatin1String("usfx")
                                                         : xml.first(qMin<qsizetype>(xml.size(), 1024)).contains("<usfx");
        if (!isUsfx)
            return refused(QStringLiteral("\"%1\" isn't a USFX Bible. On eBible.org, choose the USFX download.").arg(name));
        QBuffer buffer(&xml);
        buffer.open(QIODevice::ReadOnly);
        out.text = importUsfx(buffer, {true, limits.maxVerses, limits.maxVerseLength, stop});
    }
    if (stopped()) {
        out = {};
        out.cancelled = true;
        return out;
    }
    if (!out.text.ok())
        return refused(QStringLiteral("\"%1\" can't be installed: %2.").arg(name, out.text.error));

    QSet<QString> books;
    for (const UsfxVerse &v : std::as_const(out.text.verses)) {
        if (v.verse == 0 || v.text.isEmpty())
            continue;
        books.insert(v.book);
        out.verses += v.verseEnd - v.verse + 1;
    }
    out.books = int(books.size());
    if (out.books == 0)
        return refused(QStringLiteral("\"%1\" has none of the Bible's 66 books.").arg(name));
    return out;
}

} // namespace visualis
