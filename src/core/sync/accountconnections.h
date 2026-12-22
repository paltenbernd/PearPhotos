#ifndef ACCOUNTCONNECTIONS_H
#define ACCOUNTCONNECTIONS_H

#include "icloud/icloudauth.h"
#include "icloud/icloudphotos.h"
#include "model/account.h"
#include "network/httpsession.h"
#include "network/webdavclient.h"
#include "storage/credentialstore.h"
#include <QDateTime>
#include <map>
#include <memory>

// The network connections of one thread to the online accounts: a WebDAV
// client per Nextcloud account and a signed-in iCloud session per iCloud
// account (renewed with the stored password when it expires; the renewed
// session is stored encrypted again). Local folders need no connection.
// All threads share one iCloud session per account: Apple renews the session
// tokens at every sign-in, so separate sign-ins of several threads would make
// each other's sessions invalid. Only one thread signs in at a time; the
// others take over its session.
class AccountConnections
{
public:
    // Reads secrets from credentials.
    explicit AccountConnections(CredentialStore &credentials);

    // Frees the connections.
    ~AccountConnections();

    // The WebDAV client of a Nextcloud account.
    WebDavClient &dav(const Account &account);

    // Makes sure the iCloud session of an account works (signs in again if
    // needed). Returns false with error if not (e.g. a new code is needed).
    bool ensureICloud(const Account &account, QString &error);

    // The photo library of an iCloud account (call ensureICloud() first).
    ICloudPhotos &photos(const Account &account);

    // Forgets the iCloud session of an account (after "session expired"); the next
    // ensureICloud() of any thread signs in again (once).
    void invalidate(const QString &accountId);

    // Forgets the shared iCloud session of an account in all threads (e.g. after it was
    // signed in again in the settings); it is read from the credential store again.
    static void resetSharedSession(const QString &accountId);

    // Stores the (possibly renewed) iCloud session of an account.
    void saveICloudSession(const Account &account);

    // Tests: iCloud requests go to this CloudKit host without signing in.
    static void setICloudDatabaseUrlForTesting(const QString &url);

private:
    // One Nextcloud connection.
    struct NextcloudConnection
    {
        std::unique_ptr<HttpSession> http;
        std::unique_ptr<WebDavClient> dav;
    };

    // One iCloud connection.
    struct ICloudConnection
    {
        std::unique_ptr<HttpSession> http;
        ICloudSession session;
        QString password;
        std::unique_ptr<ICloudAuth> auth;
        std::unique_ptr<ICloudPhotos> photos;
        QDateTime checked;       // last successful check of the session (tests only)
        quint64 generation = 0;  // the shared session this connection uses
    };

    // Takes over the shared session (tokens and cookies).
    static void adopt(ICloudConnection &connection, const ICloudSession &session, const QString &password,
                      quint64 generation);

    CredentialStore &m_credentials;
    std::map<QString, std::unique_ptr<NextcloudConnection>> m_nextcloud;
    std::map<QString, std::unique_ptr<ICloudConnection>> m_icloud;
};

#endif // ACCOUNTCONNECTIONS_H
