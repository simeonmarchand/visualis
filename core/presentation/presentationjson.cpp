#include "presentation/presentationjson.h"
#include "media/mediafiles.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace visualis {

namespace {

constexpr int kVersion = 1;
const char *kFormat = "visualis-presentation";

QString timeText(const QDateTime &t)
{
    return t.isValid() ? t.toUTC().toString(Qt::ISODateWithMs) : QString();
}

QDateTime timeFrom(const QJsonValue &v)
{
    return QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
}

} // namespace

QByteArray presentationToJson(const Presentation &p)
{
    QJsonArray slides;
    for (const PresentationSlide &s : p.slides) {
        slides.append(QJsonObject{{"hash", s.contentHash}, {"file", s.file}, {"width", s.size.width()},
                                  {"height", s.size.height()}, {"notes", s.notes}});
    }
    QJsonObject o{{"format", kFormat},
                  {"version", kVersion},
                  {"id", p.id.toString(QUuid::WithoutBraces)},
                  {"title", p.title},
                  {"sourcePath", p.sourcePath},
                  {"slides", slides},
                  {"created", timeText(p.created)},
                  {"updated", timeText(p.updated)}};
    if (!p.sourceStamp.isNull()) {
        o.insert("sourceSize", p.sourceStamp.size);
        o.insert("sourceModified", timeText(p.sourceStamp.modified));
    }
    return QJsonDocument(o).toJson();
}

PresentationJsonResult presentationFromJson(const QByteArray &json)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject())
        return {{}, QStringLiteral("not JSON: %1").arg(parseError.errorString())};
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != QLatin1String(kFormat))
        return {{}, QStringLiteral("not a Visualis presentation file")};
    if (o.value("version").toInt() > kVersion)
        return {{}, QStringLiteral("made by a newer Visualis")};

    Presentation p;
    p.id = QUuid::fromString(o.value("id").toString());
    p.title = o.value("title").toString();
    p.sourcePath = o.value("sourcePath").toString();
    if (o.contains("sourceSize"))
        p.sourceStamp = DeckStamp{o.value("sourceSize").toInteger(-1), timeFrom(o.value("sourceModified"))};
    const QJsonArray slides = o.value("slides").toArray();
    for (qsizetype i = 0; i < slides.size(); ++i) {
        const QJsonObject s = slides.at(i).toObject();
        PresentationSlide slide{s.value("hash").toString(), s.value("file").toString(),
                                QSize(s.value("width").toInt(), s.value("height").toInt()), s.value("notes").toString()};
        if (!isValidMediaFile(slide.file, slide.contentHash))
            return {{}, QStringLiteral("slide %1 doesn't name a file in the media folder by its hash").arg(i + 1)};
        p.slides << slide;
    }
    p.created = timeFrom(o.value("created"));
    p.updated = timeFrom(o.value("updated"));
    return {p, {}};
}

} // namespace visualis
