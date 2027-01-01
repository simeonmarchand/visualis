#include "scripture/apibibleclient.h"

#include <QCoreApplication>
#include <QHash>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrlQuery>

#include <utility>

using namespace visualis;

Q_LOGGING_CATEGORY(lcApiBible, "visualis.bible.api")

namespace {

// How many answers to describe in the log for each Bible while the app runs, besides the first good one.
constexpr int kDescribed = 3;

// Whether API.Bible refused a request because the key's requests are used up. It documents 429 for too many requests,
// and no status for a used-up month.
bool saysUsedUp(const QByteArray &body)
{
    const QByteArray words = body.toLower();
    return words.contains("quota") || words.contains("exceeded") || words.contains("too many");
}

ApiBibleError errorFor(int status, ApiBibleError::Kind forbidden, const QByteArray &body)
{
    const auto error = [status](ApiBibleError::Kind kind, const QString &message) {
        return ApiBibleError{kind, status, message};
    };
    if (status == 429 || (status == 403 && saysUsedUp(body)))
        return error(ApiBibleError::Busy, QStringLiteral("API.Bible isn't sending more text to this key now. Its requests for "
                                                         "this month may be used up. Visualis tries again every few hours."));
    if (status == 401 || (status == 403 && forbidden == ApiBibleError::BadKey))
        return error(ApiBibleError::BadKey, QStringLiteral("API.Bible rejected the key."));
    if (status == 403)
        return error(ApiBibleError::NotAllowed, QStringLiteral("The API.Bible key can't be used for this translation."));
    if (status == 404)
        return error(ApiBibleError::NotFound, QStringLiteral("API.Bible doesn't have this."));
    if (status == 0)
        return error(ApiBibleError::Offline, QStringLiteral("Couldn't reach API.Bible. Check the internet connection."));
    // The server may recover from a 5xx. Any other status means that it won't take this request.
    return error(status >= 500 || status == 408 ? ApiBibleError::Server : ApiBibleError::Unusable,
                 QStringLiteral("API.Bible answered with an error (HTTP %1).").arg(status));
}

// Nobody has seen API.Bible's real answers (#208), so the log says what they're made of: the first good one of each
// Bible, and a few that can't be read or have another verse count. A higher count may mean that the end is missing.
void logAnswer(const QString &bibleId, const QString &name, const ApiBibleChapter &read, const QByteArray &body)
{
    struct Logged {
        bool good = false;
        int odd = 0;
    };
    static QHash<QString, Logged> s_logged;   // by Bible
    Logged &logged = s_logged[bibleId];
    if (!read.ok()) {
        if (++logged.odd <= kDescribed)
            qCWarning(lcApiBible).noquote() << read.error << describeApiBibleAnswer(body);
        return;
    }
    const int last = read.verses.last().verseEnd;
    const QString counts = QStringLiteral("%1 has verse count %2 and last verse %3.").arg(name).arg(read.verseCount).arg(last);
    if (!std::exchange(logged.good, true))
        qCInfo(lcApiBible).noquote() << counts << describeApiBibleAnswer(body);
    else if (read.verseCount > last && ++logged.odd <= kDescribed)
        qCInfo(lcApiBible).noquote() << counts;
}

// Reads an answer with `parse` and passes the result to `done`.
template <typename T, typename Parse>
auto parsed(ApiBibleClient::Done<T> done, Parse parse)
{
    return [done = std::move(done), parse = std::move(parse)](const QByteArray &body, const ApiBibleError &error) {
        if (error)
            return done(T{}, error);
        const T value = parse(body);
        if (!value.ok())
            return done(T{}, {ApiBibleError::Unusable, 200, value.error});
        done(value, {});
    };
}

} // namespace

ApiBibleClient::ApiBibleClient(QNetworkAccessManager *network, const QUrl &baseUrl, const QByteArray &key, QObject *parent)
    : QObject(parent), m_network(network), m_baseUrl(baseUrl), m_key(key)
{
}

void ApiBibleClient::bibles(Done<ApiBibleList> done)
{
    const QUrl url = endpoint({"bibles"}, {{"language", "eng"}, {"include-full-details", "true"}});
    send({url, ApiBibleError::BadKey, parsed<ApiBibleList>(std::move(done), [](const QByteArray &body) {
        const ApiBibleList list = parseApiBibleList(body);
        if (!list.ok())
            qCWarning(lcApiBible).noquote() << list.error << describeApiBibleAnswer(body);
        else if (list.skipped > 0)
            qCInfo(lcApiBible) << "the list of Bibles has" << list.skipped << "entries that can't be used";
        return list;
    })});
}

void ApiBibleClient::chapter(const QString &bibleId, const QString &book, int chapter, Done<ApiBibleChapter> done)
{
    const QUrl url = endpoint({"bibles", bibleId, "chapters", QStringLiteral("%1.%2").arg(book).arg(chapter)},
                              {{"content-type", "json"}, {"include-notes", "false"}, {"include-titles", "false"},
                               {"include-chapter-numbers", "false"}, {"include-verse-numbers", "true"}});
    send({url, ApiBibleError::NotAllowed, parsed<ApiBibleChapter>(std::move(done), [bibleId, book, chapter](const QByteArray &body) {
        const ApiBibleChapter read = parseApiBibleChapter(body, book, chapter);
        logAnswer(bibleId, QStringLiteral("%1 %2").arg(book).arg(chapter), read, body);
        return read;
    })});
}

QUrl ApiBibleClient::endpoint(const QStringList &segments, const QList<std::pair<QString, QString>> &query) const
{
    QString path = m_baseUrl.path();
    for (const QString &s : segments)
        path += u'/' + QString::fromLatin1(QUrl::toPercentEncoding(s));
    QUrl url = m_baseUrl;
    url.setPath(path, QUrl::TolerantMode);
    QUrlQuery q;
    q.setQueryItems(query);
    url.setQuery(q);
    return url;
}

void ApiBibleClient::send(const Request &next)
{
    QNetworkRequest request(next.url);
    request.setRawHeader("api-key", m_key);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Visualis/%1").arg(QCoreApplication::applicationVersion()));
    request.setTransferTimeout(m_timeoutMs);
    // If Qt followed a redirect, it would send the key to that address.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = m_network->get(request);
    reply->setParent(this);   // destroying the client ends it
    connect(reply, &QNetworkReply::finished, this, [this, reply, next] { finished(reply, next); });
}

void ApiBibleClient::finished(QNetworkReply *reply, const Request &request)
{
    // The callback may destroy this client, but the reply must exist until its own signal returns.
    reply->setParent(nullptr);
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool failed = reply->error() != QNetworkReply::NoError;
    const QByteArray body = reply->readAll();
    ApiBibleError error;
    if (status != 200)
        error = errorFor(status, request.forbidden, body);
    else if (failed)   // the body didn't arrive whole
        error = {ApiBibleError::Offline, status,
                 QStringLiteral("The connection to API.Bible dropped. Check the internet connection.")};
    if (error)
        qCWarning(lcApiBible) << "HTTP" << status << reply->error() << request.url.path();   // never the key
    request.answered(error ? QByteArray() : body, error);
}
