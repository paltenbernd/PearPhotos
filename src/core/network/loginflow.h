#ifndef LOGINFLOW_H
#define LOGINFLOW_H

#include "httpsession.h"
#include <QString>
#include <QUrl>

// Nextcloud Login Flow v2: the user logs in in the web browser (also with
// two-factor authentication) and Nextcloud hands Pear Photos an app password.
// The user's real password never passes through Pear Photos.
class LoginFlow
{
public:
    // The result of one poll.
    enum class PollResult { Pending, Done, Failed };

    // Uses http for the requests.
    explicit LoginFlow(HttpSession &http);

    // Starts the flow at serverUrl; loginUrl is the page to open in the browser.
    bool start(const QString &serverUrl, QUrl &loginUrl, QString &error);

    // Asks whether the user has finished the login; on Done the credentials are filled.
    PollResult poll(QString &server, QString &loginName, QString &appPassword);

    // The poll address of the server (endpoint), moved to the address the server was reached on
    // (base) if the host differs: behind a proxy (web version) the server names its own address.
    static QString rebased(const QString &endpoint, const QString &base);

private:
    HttpSession &m_http;
    QString m_endpoint;
    QString m_token;
};

#endif // LOGINFLOW_H
