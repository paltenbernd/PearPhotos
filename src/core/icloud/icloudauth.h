#ifndef ICLOUDAUTH_H
#define ICLOUDAUTH_H

#include "network/httpsession.h"
#include <QJsonObject>
#include <QString>
#include <QUrlQuery>

// Everything needed to stay signed in to iCloud. It is stored (with the
// password) encrypted in the CredentialStore, never in plain text.
struct ICloudSession
{
    QString clientId;        // random id of this "browser"
    QString scnt;            // Apple's request counter header
    QString sessionId;       // X-Apple-ID-Session-Id
    QString sessionToken;    // X-Apple-Session-Token (dsWebAuthToken)
    QString trustToken;      // X-Apple-TwoSV-Trust-Token (saves the 2FA code for a while)
    QString accountCountry;  // X-Apple-ID-Account-Country
    QString authAttributes;  // X-Apple-Auth-Attributes
    QString dsid;            // the account's directory services id
    QString ckDatabaseUrl;   // CloudKit host ("ckdatabasews")
    QByteArray cookies;      // the iCloud web cookies

    // The session as JSON (for the CredentialStore).
    QJsonObject toJson() const;

    // A session from its JSON form.
    static ICloudSession fromJson(const QJsonObject &object);
};

// Signs in to iCloud like the iCloud web site does (idmsa.apple.com with
// SRP, two-factor code from an Apple device or by SMS, then
// setup.icloud.com) and asks for access to the Photos data ("PCS"). This is
// not an official Apple interface: Apple may change it at any time.
// (Taken over from Pear Notes; only the requested data class differs.)
class ICloudAuth
{
public:
    enum class Result { Success, NeedsCode, Failed };

    // Uses http (whose cookie jar holds the session cookies) and session.
    ICloudAuth(HttpSession &http, ICloudSession &session);

    // Signs in with Apple ID and password. NeedsCode: a two-factor code is
    // needed (see submitCode()); Apple shows it on the trusted devices.
    Result signIn(const QString &appleId, const QString &password);

    // The masked phone number an SMS code can be sent to ("" if none).
    QString smsTarget() const;

    // Asks Apple to show a new code on the trusted devices.
    bool requestDeviceCode();

    // Asks Apple to send the code by SMS instead.
    bool requestSmsCode();

    // Checks the two-factor code and finishes the sign-in.
    Result submitCode(const QString &code);

    // Makes sure the session works: checks the cookies, or logs in again with
    // the stored token, or signs in with the password (fails if a new
    // two-factor code would be needed).
    bool ensureSession(const QString &appleId, const QString &password);

    // Asks for access to the Photos data (needed with Advanced Data Protection;
    // the user then has to allow it on an Apple device).
    bool requestPhotosAccess();

    // The reason of the last failure (translated).
    QString errorString() const;

    // The query parameters iCloud web services expect.
    QUrlQuery serviceParameters() const;

    // The common headers of requests to iCloud web services.
    QHash<QByteArray, QByteArray> serviceHeaders() const;

private:
    // The headers of requests to idmsa.apple.com.
    QHash<QByteArray, QByteArray> authHeaders() const;

    // Remembers Apple's session headers of a response.
    void captureHeaders(const HttpResponse &response);

    // Logs in to setup.icloud.com with the session token; reads dsid and the CloudKit host.
    bool accountLogin();

    // Checks whether the cookies are still valid (setup.icloud.com/validate).
    bool validate();

    // Reads dsid and the CloudKit host from an accountLogin/validate answer.
    bool readAccountData(const QJsonObject &data);

    // Fetches the two-factor options (trusted phone numbers).
    void loadTwoFactorOptions();

    // Stores the cookies in the session.
    void saveCookies();

    HttpSession &m_http;
    ICloudSession &m_session;
    QString m_appleId;
    QString m_error;
    QJsonObject m_phone;      // trusted phone number for SMS ({"id": ...})
    QString m_phoneDisplay;
    bool m_smsRequested = false;
};

#endif // ICLOUDAUTH_H
