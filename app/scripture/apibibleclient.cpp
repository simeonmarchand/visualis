#include "scripture/apibibleclient.h"

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrlQuery>

using namespace visualis;

Q_LOGGING_CATEGORY(lcApiBible, "visualis.bible.api")

namespace {

ApiBibleError errorFor(int status, ApiBibleError::Kind forbidden)
{
    const auto error = [status](ApiBibleError::Kind kind, const QString &message) {
        return ApiBibleError{kind, status, message};
    };
    if (status == 401 || (status == 403 && forbidden == ApiBibleError::BadKey))
        return error(ApiBibleError::BadKey, QStringLiteral("API.Bible rejected the key."));
    if (status == 403)
        return error(ApiBibleError::NotAllowed, QStringLiteral("The API.Bible key can't be used for this translation."));
    if (status == 404)
        return error(ApiBibleError::NotFound, QStringLiteral("API.Bible doesn't have this."));
    if (status == 429)
        return error(ApiBibleError::Busy, QStringLiteral("API.Bible isn't taking more requests now. The key's monthly "
                                                         "limit may be used up."));
    if (status == 0)
        return error(ApiBibleError::Offline, QStringLiteral("Couldn't reach API.Bible. Check the internet connection."));
    return error(ApiBibleError::Server, QStringLiteral("API.Bible answered with an error (HTTP %1).").arg(status));
}

// Hands an answer to `done`, read by `parse`.
template <typename T, typename Parse>
auto parsed(ApiBibleClient::Done<T> done, Parse parse)
{
    return [done = std::move(done), parse = std::move(parse)](const QByteArray &body, const ApiBibleError &error) {
        if (error)
            return done(T{}, error);
        const T value = parse(body);
        if (!value.ok()) {
            qCWarning(lcApiBible).noquote() << value.error;
            return done(T{}, {ApiBibleError::Malformed, 200, value.error});
        }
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
    send({endpoint({"bibles"}, {{"language", "eng"}, {"include-full-details", "true"}}), ApiBibleError::BadKey,
          parsed<ApiBibleList>(std::move(done), &parseApiBibleList)});
}

void ApiBibleClient::chapter(const QString &bibleId, const QString &book, int chapter, Done<ApiBibleChapter> done)
{
    const QUrl url = endpoint({"bibles", bibleId, "chapters", QStringLiteral("%1.%2").arg(book).arg(chapter)},
                              {{"content-type", "json"}, {"include-notes", "false"}, {"include-titles", "false"},
                               {"include-chapter-numbers", "false"}, {"include-verse-numbers", "true"}});
    send({url, ApiBibleError::NotAllowed, parsed<ApiBibleChapter>(std::move(done), [book, chapter](const QByteArray &body) {
        return parseApiBibleChapter(body, book, chapter);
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

void ApiBibleClient::send(Request request)
{
    m_waiting.enqueue(std::move(request));
    sendNext();
}

void ApiBibleClient::sendNext()
{
    if (m_reply || m_waiting.isEmpty())
        return;
    const Request next = m_waiting.dequeue();
    QNetworkRequest request(next.url);
    request.setRawHeader("api-key", m_key);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Visualis/%1").arg(QCoreApplication::applicationVersion()));
    request.setTransferTimeout(m_timeoutMs);
    // Qt would send the key to wherever a redirect points.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    m_reply = m_network->get(request);
    m_reply->setParent(this);   // destroying the client ends it
    connect(m_reply, &QNetworkReply::finished, this, [this, next] { finished(std::exchange(m_reply, nullptr), next); });
}

void ApiBibleClient::finished(QNetworkReply *reply, const Request &request)
{
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool failed = reply->error() != QNetworkReply::NoError;
    ApiBibleError error;
    if (status != 200)
        error = errorFor(status, request.forbidden);
    else if (failed)   // the body didn't arrive whole
        error = {ApiBibleError::Offline, status,
                 QStringLiteral("The connection to API.Bible dropped. Check the internet connection.")};
    if (error)
        qCWarning(lcApiBible) << "HTTP" << status << reply->error() << request.url.path();   // never the key
    const QPointer<ApiBibleClient> self = this;
    request.answered(error ? QByteArray() : reply->readAll(), error);
    if (self)
        sendNext();
}
