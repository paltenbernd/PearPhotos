#include "loginflow.h"
#include <QCoreApplication>
#include <QJsonObject>

// The poll address of the server, but on the address the server was reached on: behind a
// proxy (web version) the server names its own address, which the browser may not use.
QString LoginFlow::rebased(const QString &endpoint, const QString &base)
{
    const QUrl url(endpoint);
    const QUrl reached(base);
    if (endpoint.isEmpty() || url.host() == reached.host())
        return endpoint;
    const QString path = url.path();
    qsizetype at = path.indexOf(QLatin1String("/index.php/login/"));
    if (at < 0)
        at = path.indexOf(QLatin1String("/login/"));
    return at < 0 ? endpoint : base + path.mid(at);
}

// Uses http for the requests.
LoginFlow::LoginFlow(HttpSession &http)
    : m_http(http)
{
}

// Starts the flow (POST /index.php/login/v2).
bool LoginFlow::start(const QString &serverUrl, QUrl &loginUrl, QString &error)
{
    QString base = serverUrl.trimmed();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    if (!base.contains(QLatin1String("://")))
        base.prepend(QStringLiteral("https://"));
    const HttpResponse response = m_http.send("POST", QUrl(base + QStringLiteral("/index.php/login/v2")));
    const QJsonObject object = response.json().object();
    const QJsonObject poll = object.value(QStringLiteral("poll")).toObject();
    m_endpoint = rebased(poll.value(QStringLiteral("endpoint")).toString(), base);
    m_token = poll.value(QStringLiteral("token")).toString();
    loginUrl = QUrl(object.value(QStringLiteral("login")).toString());
    if (!response.isSuccess() || m_endpoint.isEmpty() || m_token.isEmpty() || !loginUrl.isValid()) {
        error = response.status == 0
            ? response.errorString
            : QCoreApplication::translate("LoginFlow", "This does not look like a Nextcloud server (HTTP %1).")
                  .arg(response.status);
        return false;
    }
    return true;
}

// Asks whether the user has finished the login.
LoginFlow::PollResult LoginFlow::poll(QString &server, QString &loginName, QString &appPassword)
{
    if (m_endpoint.isEmpty())
        return PollResult::Failed;
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Content-Type", "application/x-www-form-urlencoded");
    const HttpResponse response = m_http.send("POST", QUrl(m_endpoint), headers,
                                              "token=" + QUrl::toPercentEncoding(m_token), 15000);
    if (response.status == 404 || response.status == 0)
        return PollResult::Pending;
    if (!response.isSuccess())
        return PollResult::Failed;
    const QJsonObject object = response.json().object();
    server = object.value(QStringLiteral("server")).toString();
    loginName = object.value(QStringLiteral("loginName")).toString();
    appPassword = object.value(QStringLiteral("appPassword")).toString();
    return appPassword.isEmpty() ? PollResult::Failed : PollResult::Done;
}
