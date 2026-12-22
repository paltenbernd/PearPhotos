#include "accountconnections.h"
#include "icloud/icloudsecret.h"
#include <QCoreApplication>
#include <QMutexLocker>
#include <QRecursiveMutex>

namespace {

QString g_testDatabaseUrl;

// Minutes an iCloud session is trusted without checking it again.
const int kSessionCheckMinutes = 15;

// The iCloud session of an account as all threads share it.
struct SharedICloud
{
    ICloudSession session;
    QString password;
    QDateTime checked;       // last successful check (sign-in or validation)
    quint64 generation = 0;  // changes with every new session
};

// Guards the shared sessions; held during a sign-in so that only one thread signs in.
// Recursive: a nested event loop of the signing-in thread must not block itself.
QRecursiveMutex g_sharedMutex;
std::map<QString, SharedICloud> g_shared;
quint64 g_nextGeneration = 1;

} // namespace

// Reads secrets from credentials.
AccountConnections::AccountConnections(CredentialStore &credentials)
    : m_credentials(credentials)
{
}

// Frees the connections.
AccountConnections::~AccountConnections() = default;

// Tests: iCloud requests go to this CloudKit host without signing in.
void AccountConnections::setICloudDatabaseUrlForTesting(const QString &url)
{
    g_testDatabaseUrl = url;
}

// The WebDAV client of a Nextcloud account.
WebDavClient &AccountConnections::dav(const Account &account)
{
    std::unique_ptr<NextcloudConnection> &slot = m_nextcloud[account.id];
    if (!slot) {
        slot = std::make_unique<NextcloudConnection>();
        slot->http = std::make_unique<HttpSession>();
        slot->dav = std::make_unique<WebDavClient>(*slot->http, account.serverUrl, account.userId, account.loginName,
                                                   m_credentials.loadPassword(account.id));
    }
    return *slot->dav;
}

// Makes sure the iCloud session of an account works.
bool AccountConnections::ensureICloud(const Account &account, QString &error)
{
    std::unique_ptr<ICloudConnection> &slot = m_icloud[account.id];
    if (!slot) {
        slot = std::make_unique<ICloudConnection>();
        slot->http = std::make_unique<HttpSession>();
        slot->auth = std::make_unique<ICloudAuth>(*slot->http, slot->session);
    }
    if (!g_testDatabaseUrl.isEmpty()) { // tests: no sign-in
        slot->session.dsid = QStringLiteral("1");
        slot->session.ckDatabaseUrl = g_testDatabaseUrl;
        if (!slot->photos)
            slot->photos = std::make_unique<ICloudPhotos>(*slot->http, *slot->auth, slot->session.ckDatabaseUrl);
        slot->checked = QDateTime::currentDateTimeUtc();
        return true;
    }

    const QMutexLocker<QRecursiveMutex> locker(&g_sharedMutex); // one sign-in at a time; the others reuse it
    SharedICloud &shared = g_shared[account.id];
    if (shared.generation == 0) {
        const ICloudSecret secret = ICloudSecret::load(m_credentials, account.id);
        shared.session = secret.session;
        shared.password = secret.password;
        shared.generation = g_nextGeneration++;
    }
    const bool fresh = shared.checked.isValid()
        && shared.checked.secsTo(QDateTime::currentDateTimeUtc()) < kSessionCheckMinutes * 60;
    if (fresh && slot->photos && slot->generation == shared.generation)
        return true;
    adopt(*slot, shared.session, shared.password, shared.generation);
    if (fresh) // another thread signed in a moment ago: use its session
        return true;

    if (slot->password.isEmpty()) {
        error = QCoreApplication::translate("AccountConnections",
                                            "The iCloud password is missing. Please add the account again.");
        return false;
    }
    const bool ok = slot->auth->ensureSession(account.loginName, slot->password) && slot->auth->requestPhotosAccess();
    shared.session = slot->session; // also after a failure: the cookies may have changed
    if (!ok) {
        error = slot->auth->errorString();
        saveICloudSession(account);
        return false;
    }
    shared.checked = QDateTime::currentDateTimeUtc();
    shared.generation = g_nextGeneration++;
    adopt(*slot, shared.session, shared.password, shared.generation);
    saveICloudSession(account);
    return true;
}

// Takes over the shared session.
void AccountConnections::adopt(ICloudConnection &connection, const ICloudSession &session, const QString &password,
                               quint64 generation)
{
    connection.session = session; // ICloudAuth refers to this object
    connection.password = password;
    connection.http->cookieJar().restore(session.cookies);
    if (!connection.photos) // kept otherwise: callers may still hold a reference to it
        connection.photos = std::make_unique<ICloudPhotos>(*connection.http, *connection.auth, session.ckDatabaseUrl);
    connection.generation = generation;
}

// Forgets the shared iCloud session of an account in all threads.
void AccountConnections::resetSharedSession(const QString &accountId)
{
    const QMutexLocker<QRecursiveMutex> locker(&g_sharedMutex);
    g_shared.erase(accountId);
}

// The photo library of an iCloud account.
ICloudPhotos &AccountConnections::photos(const Account &account)
{
    std::unique_ptr<ICloudConnection> &slot = m_icloud[account.id];
    if (!slot || !slot->photos) {
        QString error;
        ensureICloud(account, error);
    }
    if (!slot->photos) // still not signed in: a library object whose requests fail with "session expired"
        slot->photos = std::make_unique<ICloudPhotos>(*slot->http, *slot->auth, slot->session.ckDatabaseUrl);
    return *slot->photos;
}

// Forgets the iCloud session check of an account.
void AccountConnections::invalidate(const QString &accountId)
{
    const auto it = m_icloud.find(accountId);
    if (it == m_icloud.end() || !it->second)
        return;
    it->second->checked = QDateTime();
    const QMutexLocker<QRecursiveMutex> locker(&g_sharedMutex);
    const auto shared = g_shared.find(accountId);
    // only if no other thread has signed in since: then its newer session is used instead
    if (shared != g_shared.end() && shared->second.generation == it->second->generation)
        shared->second.checked = QDateTime();
    it->second->generation = 0;
}

// Stores the (possibly renewed) iCloud session of an account.
void AccountConnections::saveICloudSession(const Account &account)
{
    const auto it = m_icloud.find(account.id);
    if (it == m_icloud.end() || !it->second || !g_testDatabaseUrl.isEmpty())
        return;
    ICloudSecret secret;
    secret.password = it->second->password;
    secret.session = it->second->session;
    secret.save(m_credentials, account.id);
}
