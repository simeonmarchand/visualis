#include "media/mediajson.h"
#include "media/mediafiles.h"
#include "media/medialimits.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace visualis {

namespace {

constexpr int kVersion = 1;
const char *kFormat = "visualis-media";

} // namespace

QByteArray mediaAssetsToJson(const QList<MediaAsset> &assets)
{
    QJsonArray list;
    for (const MediaAsset &a : assets) {
        list.append(QJsonObject{{"id", a.id.toString(QUuid::WithoutBraces)},
                                {"hash", a.contentHash},
                                {"file", a.file},
                                {"originalName", a.originalName},
                                {"kind", kindName(a.kind)},
                                {"width", a.width},
                                {"height", a.height},
                                {"durationMs", a.durationMs},
                                {"frameRate", a.frameRate},
                                {"codec", a.codec},
                                {"endAction", atEndName(a.atEnd)},
                                {"scaling", scalingName(a.scaling)},
                                {"stillMs", a.stillMs},
                                {"created", a.created.isValid() ? a.created.toUTC().toString(Qt::ISODateWithMs) : QString()}});
    }
    return QJsonDocument(QJsonObject{{"format", kFormat}, {"version", kVersion}, {"assets", list}}).toJson();
}

MediaJsonResult mediaAssetsFromJson(const QByteArray &json)
{
    MediaJsonResult r;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject()) {
        r.error = QStringLiteral("not JSON: %1").arg(parseError.errorString());
        return r;
    }
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != QLatin1String(kFormat)) {
        r.error = QStringLiteral("not a Visualis media list");
        return r;
    }
    if (o.value("version").toInt() > kVersion) {
        r.error = QStringLiteral("made by a newer Visualis");
        return r;
    }
    for (const QJsonValue &v : o.value("assets").toArray()) {
        const QJsonObject x = v.toObject();
        MediaAsset a;
        a.id = QUuid::fromString(x.value("id").toString());
        a.contentHash = x.value("hash").toString();
        a.file = x.value("file").toString();
        a.originalName = x.value("originalName").toString();
        const QString kind = x.value("kind").toString();
        if (!isValidMediaFile(a.file, a.contentHash) || (kind != u"image" && kind != u"video")) {
            r.warnings << QStringLiteral("\"%1\" was skipped: its file or kind isn't one Visualis stores").arg(a.originalName);
            continue;
        }
        a.kind = kind == u"video" ? MediaAsset::Kind::Video : MediaAsset::Kind::Image;
        a.width = x.value("width").toInt();
        a.height = x.value("height").toInt();
        a.durationMs = x.value("durationMs").toInteger();
        a.frameRate = x.value("frameRate").toDouble();
        a.codec = x.value("codec").toString();
        // A later Visualis may add an end action that this version doesn't know. This version then
        // uses the default.
        a.atEnd = atEndFromName(x.value("endAction").toString()).value_or(MediaAsset::AtEnd::Loop);
        // An export made before #420 doesn't have this.
        a.scaling = scalingFromName(x.value("scaling").toString()).value_or(MediaAsset::Scaling::Default);
        // An export made before #574 doesn't have this key either.
        const qint64 stillMs = x.value("stillMs").toInteger();
        a.stillMs = a.kind == MediaAsset::Kind::Image && medialimits::isStillLength(stillMs) ? stillMs : 0;
        a.created = QDateTime::fromString(x.value("created").toString(), Qt::ISODateWithMs);
        r.assets << a;
    }
    return r;
}

} // namespace visualis
