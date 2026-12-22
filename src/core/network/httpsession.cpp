#include "httpsession.h"
#include "activitylog.h"
#include <QFileInfo>
#include <QNetworkCookie>
#include <QNetworkRequest>
#include <QThread>

#ifndef Q_OS_WASM

namespace {

// Deletes a network reply safely (it may still be referenced by Qt's event queue).
struct ReplyDeleter
{
    // Schedules the reply for deletion.
    void operator()(QNetworkReply *reply) const
    {
        if (reply)
            reply->deleteLater();
    }
};

using ReplyPointer = std::unique_ptr<QNetworkReply, ReplyDeleter>;

} // namespace
#endif

// Whether the server answered with 2xx.
bool HttpResponse::isSuccess() const
{
    return status >= 200 && status < 300;
}

// A response header.
QByteArray HttpResponse::header(const QByteArray &name) const
{
    return headers.value(name.toLower());
}

// The body parsed as JSON.
QJsonDocument HttpResponse::json() const
{
    return QJsonDocument::fromJson(body);
}

// Creates an empty jar.
PersistentCookieJar::PersistentCookieJar(QObject *parent)
    : QNetworkCookieJar(parent)
{
}

// All cookies, one per line.
QByteArray PersistentCookieJar::save() const
{
    QByteArray out;
    const QList<QNetworkCookie> cookies = allCookies();
    for (const QNetworkCookie &cookie : cookies) {
        out += cookie.toRawForm(QNetworkCookie::Full);
        out += '\n';
    }
    return out;
}

// Replaces all cookies with the saved ones.
void PersistentCookieJar::restore(const QByteArray &data)
{
    QList<QNetworkCookie> cookies;
    const QList<QByteArray> lines = data.split('\n');
    for (const QByteArray &line : lines) {
        if (!line.trimmed().isEmpty())
            cookies.append(QNetworkCookie::parseCookies(line));
    }
    setAllCookies(cookies);
}

// The value of a cookie by name.
QByteArray PersistentCookieJar::value(const QByteArray &name) const
{
    const QList<QNetworkCookie> cookies = allCookies();
    for (const QNetworkCookie &cookie : cookies) {
        if (cookie.name() == name)
            return cookie.value();
    }
    return QByteArray();
}

// Creates a session with its own network access manager and cookie jar.
HttpSession::HttpSession(QObject *parent)
    : QObject(parent)
    , m_userAgent("PearPhotos/" APP_VERSION " (Linux; Qt)")
    , m_network(std::make_unique<QNetworkAccessManager>())
    , m_cookieJar(std::make_unique<PersistentCookieJar>())
{
    m_network->setCookieJar(m_cookieJar.get());
    m_cookieJar->setParent(nullptr); // owned by m_cookieJar, not by the manager
}

// Frees the network objects (the manager first: it still refers to the jar).
HttpSession::~HttpSession()
{
    m_network.reset();
    m_cookieJar.reset();
}

#ifndef Q_OS_WASM // in the browser: httpsession_wasm.cpp

// Builds the request with the common headers.
QNetworkRequest HttpSession::makeRequest(const QUrl &url, const QHash<QByteArray, QByteArray> &headers) const
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", m_userAgent);
    if (!m_authorization.isEmpty())
        request.setRawHeader("Authorization", m_authorization);
    for (auto it = headers.cbegin(); it != headers.cend(); ++it)
        request.setRawHeader(it.key(), it.value());
    return request;
}

namespace {

// Notes the result of a request in the activity log and hands the response on.
HttpResponse logged(int activity, const HttpResponse &response, qint64 bytes = -1)
{
    QString result = response.status == 0 ? response.errorString : QString::number(response.status);
    const qint64 size = bytes >= 0 ? bytes : response.body.size();
    if (response.status != 0 && size > 0)
        result += QStringLiteral(" · ") + ActivityLog::size(size);
    ActivityLog::end(activity, result);
    return response;
}

} // namespace

// Sends a request and waits for the answer.
HttpResponse HttpSession::send(const QByteArray &method, const QUrl &url, const QHash<QByteArray, QByteArray> &headers,
                               const QByteArray &body, int timeoutMs)
{
    const int activity = ActivityLog::begin(ActivityLog::describe(method, url.path()));
    ReplyPointer reply(m_network->sendCustomRequest(makeRequest(url, headers), method, body));
    HttpResponse response = finish(*reply, timeoutMs, false);
    if (response.status == 0 && reply->error() == QNetworkReply::RemoteHostClosedError
        && !QThread::currentThread()->isInterruptionRequested()) {
        // The server closed a kept-alive connection just as it was reused: one new attempt.
        reply.reset(m_network->sendCustomRequest(makeRequest(url, headers), method, body));
        response = finish(*reply, timeoutMs, false);
    }
    response.body = reply->readAll();
    return logged(activity, response);
}

// Sends the content of a file as request body.
HttpResponse HttpSession::sendFile(const QByteArray &method, const QUrl &url,
                                   const QHash<QByteArray, QByteArray> &headers, const QString &filePath,
                                   int idleTimeoutMs)
{
    const int activity = ActivityLog::begin(ActivityLog::describe(method, url.path()));
    auto file = std::make_unique<QFile>(filePath);
    if (!file->open(QIODevice::ReadOnly)) {
        HttpResponse response;
        response.errorString = tr("The file %1 cannot be read.").arg(filePath);
        return logged(activity, response);
    }
    QNetworkRequest request = makeRequest(url, headers);
    request.setHeader(QNetworkRequest::ContentLengthHeader, file->size());
    ReplyPointer reply(m_network->sendCustomRequest(request, method, file.get()));
    connect(reply.get(), &QNetworkReply::uploadProgress, this, &HttpSession::onUploadProgress);
    HttpResponse response = finish(*reply, idleTimeoutMs, true);
    response.body = reply->readAll();
    reply.reset();
    return logged(activity, response);
}

// Downloads url into filePath.
HttpResponse HttpSession::download(const QUrl &url, const QHash<QByteArray, QByteArray> &headers,
                                   const QString &filePath, int idleTimeoutMs)
{
    const int activity = ActivityLog::begin(ActivityLog::describe(QByteArrayLiteral("GET"), url.path()));
    m_downloadFile = std::make_unique<QFile>(filePath);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_downloadFile.reset();
        HttpResponse response;
        response.errorString = tr("The file %1 cannot be written.").arg(filePath);
        return logged(activity, response, QFileInfo(filePath).size());
    }
    ReplyPointer reply(m_network->sendCustomRequest(makeRequest(url, headers), "GET"));
    connect(reply.get(), &QNetworkReply::readyRead, this, &HttpSession::onReadyRead);
    connect(reply.get(), &QNetworkReply::downloadProgress, this, &HttpSession::onDownloadProgress);
    HttpResponse response = finish(*reply, idleTimeoutMs, true);
    if (response.isSuccess())
        m_downloadFile->write(reply->readAll());
    const bool ok = response.isSuccess() && m_downloadFile->flush();
    m_downloadFile->close();
    if (!ok) {
        m_downloadFile->remove();
        if (response.isSuccess())
            response.errorString = tr("The file %1 cannot be written.").arg(filePath);
    }
    m_downloadFile.reset();
    return logged(activity, response, QFileInfo(filePath).size());
}

// Waits for the reply (with timeout) and collects status and headers.
HttpResponse HttpSession::finish(QNetworkReply &reply, int timeoutMs, bool idleTimeout)
{
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QTimer interruptCheck;
    interruptCheck.setInterval(200);
    connect(&reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(&interruptCheck, &QTimer::timeout, this, &HttpSession::onInterruptCheck);
    timer.start(timeoutMs);
    interruptCheck.start();
    m_activeLoop = &loop;
    m_activeTimer = idleTimeout ? &timer : nullptr;
    m_activeReply = &reply;
    if (!reply.isFinished() && !QThread::currentThread()->isInterruptionRequested())
        loop.exec();
    m_activeLoop.clear();
    m_activeTimer.clear();
    m_activeReply.clear();

    HttpResponse response;
    if (!reply.isFinished()) {
        disconnect(&reply, nullptr, &loop, nullptr);
        reply.abort();
        response.errorString = QThread::currentThread()->isInterruptionRequested()
            ? tr("The transfer was stopped.")
            : tr("The server did not answer in time.");
        return response;
    }
    response.status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QList<QNetworkReply::RawHeaderPair> pairs = reply.rawHeaderPairs();
    for (const QNetworkReply::RawHeaderPair &pair : pairs)
        response.headers.insert(pair.first.toLower(), pair.second);
    if (reply.error() != QNetworkReply::NoError && response.status == 0)
        response.errorString = reply.errorString();
    return response;
}

#endif // Q_OS_WASM

// Stops waiting when the thread is asked to end.
void HttpSession::onInterruptCheck()
{
    if (m_activeLoop && QThread::currentThread()->isInterruptionRequested())
        m_activeLoop->quit();
}

// Restarts the idle timeout and reports the upload progress.
void HttpSession::onUploadProgress(qint64 done, qint64 total)
{
    if (m_activeTimer)
        m_activeTimer->start();
    emit progress(done, total);
}

// Restarts the idle timeout and reports the download progress.
void HttpSession::onDownloadProgress(qint64 done, qint64 total)
{
    if (m_activeTimer)
        m_activeTimer->start();
    emit progress(done, total);
}

// Writes arrived bytes of a download into the target file (only for 2xx answers).
void HttpSession::onReadyRead()
{
    if (!m_activeReply || !m_downloadFile)
        return;
    const int status = m_activeReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 200 && status < 300)
        m_downloadFile->write(m_activeReply->readAll());
}

// Adds HTTP basic authentication to every following request.
void HttpSession::setBasicAuth(const QString &user, const QString &password)
{
    m_authorization = "Basic " + (user + QLatin1Char(':') + password).toUtf8().toBase64();
}

// The cookie jar.
PersistentCookieJar &HttpSession::cookieJar()
{
    return *m_cookieJar;
}

// The User-Agent header sent with every request.
void HttpSession::setUserAgent(const QByteArray &userAgent)
{
    m_userAgent = userAgent;
}
