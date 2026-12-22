#include "icloudauth.h"
#include "applesrp.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QThread>
#include <QUuid>

namespace {

const char kWidgetKey[] = "d39ba9916b7251055b22c7f910e2ea796ee65e98b2ddecea8f5dde8d9d1a815d";
const char kUserAgent[] = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
                         "(KHTML, like Gecko) Version/18.3.1 Safari/605.1.15";

// The base URL of Apple's sign-in service.
QString authBase()
{
    return QStringLiteral("https://idmsa.apple.com/appleauth/auth");
}

// The base URL of the iCloud setup service.
QString setupBase()
{
    return QStringLiteral("https://setup.icloud.com/setup/ws/1");
}

// A JSON object as compact bytes.
QByteArray toJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// Sets target to the value of a response header if the header is present.
void assignIfPresent(const HttpResponse &response, const QByteArray &name, QString &target)
{
    const QByteArray value = response.header(name);
    if (!value.isEmpty())
        target = QString::fromUtf8(value);
}

// The trusted phone number of Apple's two-factor options (several shapes exist).
QJsonObject findPhone(const QJsonObject &options, QString &display)
{
    QList<QJsonObject> candidates;
    const QJsonObject twoSV = options.value(QStringLiteral("direct")).toObject().value(QStringLiteral("twoSV")).toObject();
    for (const QJsonObject &holder : {options, twoSV,
                                      twoSV.value(QStringLiteral("bridgeInitiateData")).toObject()}) {
        const QJsonObject verification = holder.value(QStringLiteral("phoneNumberVerification")).toObject();
        candidates.append(verification.value(QStringLiteral("trustedPhoneNumber")).toObject());
        const QJsonArray list = verification.value(QStringLiteral("trustedPhoneNumbers")).toArray();
        if (!list.isEmpty())
            candidates.append(list.first().toObject());
        candidates.append(holder.value(QStringLiteral("trustedPhoneNumber")).toObject());
        const QJsonArray direct = holder.value(QStringLiteral("trustedPhoneNumbers")).toArray();
        if (!direct.isEmpty())
            candidates.append(direct.first().toObject());
    }
    for (const QJsonObject &phone : candidates) {
        if (!phone.contains(QStringLiteral("id")))
            continue;
        display = phone.value(QStringLiteral("numberWithDialCode")).toString();
        if (display.isEmpty())
            display = phone.value(QStringLiteral("obfuscatedNumber")).toString();
        QJsonObject result;
        result.insert(QStringLiteral("id"), phone.value(QStringLiteral("id")));
        if (phone.value(QStringLiteral("nonFTEU")).isBool())
            result.insert(QStringLiteral("nonFTEU"), phone.value(QStringLiteral("nonFTEU")));
        return result;
    }
    return QJsonObject();
}

// Waits seconds; false if the thread was asked to end meanwhile.
bool waitSeconds(int seconds)
{
    for (int i = 0; i < seconds * 5; ++i) {
        if (QThread::currentThread()->isInterruptionRequested())
            return false;
        QThread::msleep(200);
    }
    return !QThread::currentThread()->isInterruptionRequested();
}

// The message for a request that got no answer from Apple at all.
QString connectionError(const HttpResponse &response)
{
    return QCoreApplication::translate("ICloudAuth", "No connection to Apple (%1). Please check the internet connection "
                                                     "and try again.").arg(response.errorString);
}

} // namespace

// The session as JSON.
QJsonObject ICloudSession::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("clientId"), clientId);
    object.insert(QStringLiteral("scnt"), scnt);
    object.insert(QStringLiteral("sessionId"), sessionId);
    object.insert(QStringLiteral("sessionToken"), sessionToken);
    object.insert(QStringLiteral("trustToken"), trustToken);
    object.insert(QStringLiteral("accountCountry"), accountCountry);
    object.insert(QStringLiteral("authAttributes"), authAttributes);
    object.insert(QStringLiteral("dsid"), dsid);
    object.insert(QStringLiteral("ckDatabaseUrl"), ckDatabaseUrl);
    object.insert(QStringLiteral("cookies"), QString::fromLatin1(cookies.toBase64()));
    return object;
}

// A session from its JSON form.
ICloudSession ICloudSession::fromJson(const QJsonObject &object)
{
    ICloudSession session;
    session.clientId = object.value(QStringLiteral("clientId")).toString();
    session.scnt = object.value(QStringLiteral("scnt")).toString();
    session.sessionId = object.value(QStringLiteral("sessionId")).toString();
    session.sessionToken = object.value(QStringLiteral("sessionToken")).toString();
    session.trustToken = object.value(QStringLiteral("trustToken")).toString();
    session.accountCountry = object.value(QStringLiteral("accountCountry")).toString();
    session.authAttributes = object.value(QStringLiteral("authAttributes")).toString();
    session.dsid = object.value(QStringLiteral("dsid")).toString();
    session.ckDatabaseUrl = object.value(QStringLiteral("ckDatabaseUrl")).toString();
    session.cookies = QByteArray::fromBase64(object.value(QStringLiteral("cookies")).toString().toLatin1());
    return session;
}

// Uses http and session.
ICloudAuth::ICloudAuth(HttpSession &http, ICloudSession &session)
    : m_http(http)
    , m_session(session)
{
    if (m_session.clientId.isEmpty())
        m_session.clientId = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
    m_http.setUserAgent(kUserAgent);
    if (!m_session.cookies.isEmpty())
        m_http.cookieJar().restore(m_session.cookies);
}

// The headers of requests to idmsa.apple.com.
QHash<QByteArray, QByteArray> ICloudAuth::authHeaders() const
{
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Accept", "application/json, text/javascript");
    headers.insert("Content-Type", "application/json");
    headers.insert("Origin", "https://www.icloud.com");
    headers.insert("Referer", "https://idmsa.apple.com");
    headers.insert("X-Apple-OAuth-Client-Id", kWidgetKey);
    headers.insert("X-Apple-OAuth-Client-Type", "firstPartyAuth");
    headers.insert("X-Apple-OAuth-Redirect-URI", "https://www.icloud.com");
    headers.insert("X-Apple-OAuth-Require-Grant-Code", "true");
    headers.insert("X-Apple-OAuth-Response-Mode", "web_message");
    headers.insert("X-Apple-OAuth-Response-Type", "code");
    headers.insert("X-Apple-OAuth-State", m_session.clientId.toUtf8());
    headers.insert("X-Apple-Frame-Id", m_session.clientId.toUtf8());
    headers.insert("X-Apple-Widget-Key", kWidgetKey);
    QJsonObject clientInfo;
    clientInfo.insert(QStringLiteral("U"), QString::fromLatin1(kUserAgent));
    clientInfo.insert(QStringLiteral("L"), QStringLiteral("en-US"));
    clientInfo.insert(QStringLiteral("Z"), QStringLiteral("GMT+00:00"));
    clientInfo.insert(QStringLiteral("V"), QStringLiteral("1.1"));
    clientInfo.insert(QStringLiteral("F"), QString());
    headers.insert("X-Apple-FD-Client-Info", toJson(clientInfo));
    if (!m_session.scnt.isEmpty())
        headers.insert("scnt", m_session.scnt.toUtf8());
    if (!m_session.sessionId.isEmpty())
        headers.insert("X-Apple-ID-Session-Id", m_session.sessionId.toUtf8());
    if (!m_session.authAttributes.isEmpty())
        headers.insert("X-Apple-Auth-Attributes", m_session.authAttributes.toUtf8());
    return headers;
}

// The common headers of requests to iCloud web services.
QHash<QByteArray, QByteArray> ICloudAuth::serviceHeaders() const
{
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Accept", "*/*");
    headers.insert("Content-Type", "application/json");
    headers.insert("Origin", "https://www.icloud.com");
    headers.insert("Referer", "https://www.icloud.com/");
    return headers;
}

// The query parameters iCloud web services expect.
QUrlQuery ICloudAuth::serviceParameters() const
{
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("clientBuildNumber"), QStringLiteral("2534Project66"));
    query.addQueryItem(QStringLiteral("clientMasteringNumber"), QStringLiteral("2534B22"));
    query.addQueryItem(QStringLiteral("clientId"), m_session.clientId);
    if (!m_session.dsid.isEmpty())
        query.addQueryItem(QStringLiteral("dsid"), m_session.dsid);
    return query;
}

// Remembers Apple's session headers of a response.
void ICloudAuth::captureHeaders(const HttpResponse &response)
{
    assignIfPresent(response, "x-apple-id-account-country", m_session.accountCountry);
    assignIfPresent(response, "x-apple-id-session-id", m_session.sessionId);
    assignIfPresent(response, "x-apple-auth-attributes", m_session.authAttributes);
    assignIfPresent(response, "x-apple-session-token", m_session.sessionToken);
    assignIfPresent(response, "x-apple-twosv-trust-token", m_session.trustToken);
    assignIfPresent(response, "scnt", m_session.scnt);
    saveCookies();
}

// Stores the cookies in the session.
void ICloudAuth::saveCookies()
{
    m_session.cookies = m_http.cookieJar().save();
}

// Signs in with Apple ID and password.
ICloudAuth::Result ICloudAuth::signIn(const QString &appleId, const QString &password)
{
    m_appleId = appleId;
    m_error.clear();
    m_smsRequested = false;

    QUrlQuery query;
    query.addQueryItem(QStringLiteral("frame_id"), m_session.clientId);
    query.addQueryItem(QStringLiteral("skVersion"), QStringLiteral("7"));
    query.addQueryItem(QStringLiteral("iframeid"), m_session.clientId);
    query.addQueryItem(QStringLiteral("client_id"), QString::fromLatin1(kWidgetKey));
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("redirect_uri"), QStringLiteral("https://www.icloud.com"));
    query.addQueryItem(QStringLiteral("response_mode"), QStringLiteral("web_message"));
    query.addQueryItem(QStringLiteral("state"), m_session.clientId);
    query.addQueryItem(QStringLiteral("authVersion"), QStringLiteral("latest"));
    QUrl authorize(authBase() + QStringLiteral("/authorize/signin"));
    authorize.setQuery(query);
    const HttpResponse start = m_http.send("GET", authorize, authHeaders());
    if (start.status == 0) {
        m_error = connectionError(start);
        return Result::Failed;
    }
    captureHeaders(start);

    AppleSrp srp;
    QJsonObject init;
    init.insert(QStringLiteral("a"), QString::fromLatin1(srp.publicA().toBase64()));
    init.insert(QStringLiteral("accountName"), appleId);
    init.insert(QStringLiteral("protocols"), QJsonArray{QStringLiteral("s2k"), QStringLiteral("s2k_fo")});
    const HttpResponse initResponse = m_http.send("POST", QUrl(authBase() + QStringLiteral("/signin/init")),
                                                  authHeaders(), toJson(init));
    captureHeaders(initResponse);
    const QJsonObject challenge = initResponse.json().object();
    if (!initResponse.isSuccess() || !challenge.contains(QStringLiteral("salt"))) {
        m_error = initResponse.status == 0 ? connectionError(initResponse)
                                           : QCoreApplication::translate("ICloudAuth", "Apple did not accept this Apple ID (HTTP %1).").arg(initResponse.status);
        return Result::Failed;
    }
    const QByteArray salt = QByteArray::fromBase64(challenge.value(QStringLiteral("salt")).toString().toLatin1());
    const QByteArray serverB = QByteArray::fromBase64(challenge.value(QStringLiteral("b")).toString().toLatin1());
    const int iterations = challenge.value(QStringLiteral("iteration")).toInt();
    const QString protocol = challenge.value(QStringLiteral("protocol")).toString();
    const QByteArray key = AppleSrp::passwordKey(password, salt, iterations, protocol);
    if (!srp.processChallenge(appleId, key, salt, serverB)) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple sent an invalid sign-in challenge.");
        return Result::Failed;
    }

    QJsonObject complete;
    complete.insert(QStringLiteral("accountName"), appleId);
    complete.insert(QStringLiteral("c"), challenge.value(QStringLiteral("c")));
    complete.insert(QStringLiteral("m1"), QString::fromLatin1(srp.m1().toBase64()));
    complete.insert(QStringLiteral("m2"), QString::fromLatin1(srp.m2().toBase64()));
    complete.insert(QStringLiteral("rememberMe"), true);
    QJsonArray trustTokens;
    if (!m_session.trustToken.isEmpty())
        trustTokens.append(m_session.trustToken);
    complete.insert(QStringLiteral("trustTokens"), trustTokens);
    const HttpResponse done = m_http.send(
        "POST", QUrl(authBase() + QStringLiteral("/signin/complete?isRememberMeEnabled=true")), authHeaders(),
        toJson(complete));
    captureHeaders(done);
    if (done.status == 409) {
        loadTwoFactorOptions();
        return Result::NeedsCode;
    }
    if (done.status == 401 || done.status == 403) {
        m_error = QCoreApplication::translate("ICloudAuth", "The Apple ID or the password is wrong.");
        return Result::Failed;
    }
    if (done.status == 412) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple asks for an action on appleid.apple.com (e.g. new terms). Please sign in there once.");
        return Result::Failed;
    }
    if (!done.isSuccess()) {
        m_error = done.status == 0 ? connectionError(done) : QCoreApplication::translate("ICloudAuth", "Apple refused the sign-in (HTTP %1).").arg(done.status);
        return Result::Failed;
    }
    return accountLogin() ? Result::Success : Result::Failed;
}

// Fetches the two-factor options (trusted phone numbers).
void ICloudAuth::loadTwoFactorOptions()
{
    QHash<QByteArray, QByteArray> headers = authHeaders();
    headers.insert("Accept", "application/json");
    const HttpResponse response = m_http.send("GET", QUrl(authBase()), headers);
    captureHeaders(response);
    QJsonObject options = response.json().object();
    if (options.isEmpty()) {
        static const QRegularExpression bootArgs(
            QStringLiteral(R"(<script[^>]*class="[^"]*boot_args[^"]*"[^>]*>(.*?)</script>)"),
            QRegularExpression::DotMatchesEverythingOption);
        const QRegularExpressionMatch match = bootArgs.match(QString::fromUtf8(response.body));
        if (match.hasMatch())
            options = QJsonDocument::fromJson(match.captured(1).trimmed().toUtf8()).object();
    }
    m_phone = findPhone(options, m_phoneDisplay);
}

// The masked phone number an SMS code can be sent to.
QString ICloudAuth::smsTarget() const
{
    return m_phone.isEmpty() ? QString() : (m_phoneDisplay.isEmpty() ? QCoreApplication::translate("ICloudAuth", "your phone") : m_phoneDisplay);
}

// Asks Apple to send the code by SMS.
bool ICloudAuth::requestSmsCode()
{
    if (m_phone.isEmpty()) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple offers no phone number for an SMS code.");
        return false;
    }
    QJsonObject body;
    body.insert(QStringLiteral("phoneNumber"), m_phone);
    body.insert(QStringLiteral("mode"), QStringLiteral("sms"));
    QHash<QByteArray, QByteArray> headers = authHeaders();
    headers.insert("Accept", "application/json");
    const HttpResponse response = m_http.send("PUT", QUrl(authBase() + QStringLiteral("/verify/phone")), headers,
                                              toJson(body));
    captureHeaders(response);
    if (!response.isSuccess()) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple could not send an SMS (HTTP %1).").arg(response.status);
        return false;
    }
    m_smsRequested = true;
    return true;
}

// Asks Apple to show a new code on the trusted devices.
bool ICloudAuth::requestDeviceCode()
{
    QHash<QByteArray, QByteArray> headers = authHeaders();
    headers.insert("Accept", "application/json");
    const HttpResponse response =
        m_http.send("PUT", QUrl(authBase() + QStringLiteral("/verify/trusteddevice/securitycode")), headers);
    captureHeaders(response);
    if (!response.isSuccess()) {
        m_error = response.status == 0
            ? connectionError(response)
            : QCoreApplication::translate("ICloudAuth", "Apple could not send a new code (HTTP %1).").arg(response.status);
        return false;
    }
    m_smsRequested = false;
    return true;
}

// Checks the two-factor code and finishes the sign-in.
ICloudAuth::Result ICloudAuth::submitCode(const QString &code)
{
    m_error.clear();
    QJsonObject securityCode;
    securityCode.insert(QStringLiteral("code"), code.trimmed());
    QJsonObject body;
    body.insert(QStringLiteral("securityCode"), securityCode);
    QHash<QByteArray, QByteArray> headers = authHeaders();
    QString path;
    if (m_smsRequested) {
        body.insert(QStringLiteral("phoneNumber"), m_phone);
        body.insert(QStringLiteral("mode"), QStringLiteral("sms"));
        headers.insert("Accept", "application/json, plain/text");
        path = QStringLiteral("/verify/phone/securitycode");
    } else {
        headers.insert("Accept", "application/json");
        path = QStringLiteral("/verify/trusteddevice/securitycode");
    }
    const HttpResponse response = m_http.send("POST", QUrl(authBase() + path), headers, toJson(body));
    captureHeaders(response);
    const bool acceptedConflict = response.status == 409
        && response.json().object().value(QStringLiteral("securityCode")).toObject().value(QStringLiteral("valid")).toBool();
    if (!response.isSuccess() && !acceptedConflict) {
        m_error = response.status == 0 ? connectionError(response) : QCoreApplication::translate("ICloudAuth", "The code is wrong or has expired.");
        return Result::Failed;
    }
    const HttpResponse trust = m_http.send("GET", QUrl(authBase() + QStringLiteral("/2sv/trust")), authHeaders());
    captureHeaders(trust);
    return accountLogin() ? Result::Success : Result::Failed;
}

// Reads dsid and the CloudKit host.
bool ICloudAuth::readAccountData(const QJsonObject &data)
{
    const QJsonValue dsid = data.value(QStringLiteral("dsInfo")).toObject().value(QStringLiteral("dsid"));
    m_session.dsid = dsid.isString() ? dsid.toString() : QString::number(qint64(dsid.toDouble()));
    m_session.ckDatabaseUrl = data.value(QStringLiteral("webservices")).toObject()
                                  .value(QStringLiteral("ckdatabasews")).toObject()
                                  .value(QStringLiteral("url")).toString();
    if (data.value(QStringLiteral("hsaChallengeRequired")).toBool()
        && !data.value(QStringLiteral("hsaTrustedBrowser")).toBool(true)) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple requires a new two-factor code. Please sign in again in the settings.");
        return false;
    }
    if (m_session.dsid.isEmpty() || m_session.dsid == QLatin1String("0") || m_session.ckDatabaseUrl.isEmpty()) {
        m_error = QCoreApplication::translate("ICloudAuth", "iCloud did not offer access to the photos.");
        return false;
    }
    return true;
}

// Logs in to setup.icloud.com with the session token.
bool ICloudAuth::accountLogin()
{
    if (m_session.sessionToken.isEmpty()) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple did not hand out a session.");
        return false;
    }
    QJsonObject body;
    body.insert(QStringLiteral("accountCountryCode"), m_session.accountCountry);
    body.insert(QStringLiteral("dsWebAuthToken"), m_session.sessionToken);
    body.insert(QStringLiteral("extended_login"), true);
    body.insert(QStringLiteral("trustToken"), m_session.trustToken);
    QUrl url(setupBase() + QStringLiteral("/accountLogin"));
    QUrlQuery query = serviceParameters();
    query.removeAllQueryItems(QStringLiteral("dsid"));
    url.setQuery(query);
    const HttpResponse response = m_http.send("POST", url, serviceHeaders(), toJson(body));
    saveCookies();
    if (!response.isSuccess()) {
        m_error = response.status == 0 ? connectionError(response) : QCoreApplication::translate("ICloudAuth", "iCloud refused the login (HTTP %1).").arg(response.status);
        return false;
    }
    return readAccountData(response.json().object());
}

// Checks whether the cookies are still valid.
bool ICloudAuth::validate()
{
    if (m_http.cookieJar().value("X-APPLE-WEBAUTH-TOKEN").isEmpty())
        return false;
    QUrl url(setupBase() + QStringLiteral("/validate"));
    url.setQuery(serviceParameters());
    const HttpResponse response = m_http.send("POST", url, serviceHeaders(), "null");
    saveCookies();
    return response.isSuccess() && readAccountData(response.json().object());
}

// Makes sure the session works.
bool ICloudAuth::ensureSession(const QString &appleId, const QString &password)
{
    if (validate())
        return true;
    if (!m_session.sessionToken.isEmpty() && accountLogin())
        return true;
    const Result result = signIn(appleId, password);
    if (result == Result::NeedsCode) {
        m_error = QCoreApplication::translate("ICloudAuth", "Apple requires a new two-factor code. Please sign in again in the settings.");
        return false;
    }
    return result == Result::Success;
}

// Asks for access to the Photos data.
bool ICloudAuth::requestPhotosAccess()
{
    QUrl stateUrl(setupBase() + QStringLiteral("/requestWebAccessState"));
    stateUrl.setQuery(serviceParameters());
    HttpResponse state = m_http.send("POST", stateUrl, serviceHeaders());
    QJsonObject stateData = state.json().object();
    if (!stateData.value(QStringLiteral("isICDRSDisabled")).toBool(false))
        return true; // standard data protection: the web has access anyway

    if (!stateData.value(QStringLiteral("isDeviceConsentedForPCS")).toBool(true)) {
        QUrl consentUrl(setupBase() + QStringLiteral("/enableDeviceConsentForPCS"));
        consentUrl.setQuery(serviceParameters());
        const HttpResponse consent = m_http.send("POST", consentUrl, serviceHeaders());
        if (!consent.json().object().value(QStringLiteral("isDeviceConsentNotificationSent")).toBool()) {
            m_error = QCoreApplication::translate("ICloudAuth", "Advanced Data Protection is on. Allow \"Access iCloud Data on the Web\" on your iPhone.");
            return false;
        }
        for (int attempt = 0; attempt < 12; ++attempt) {
            if (!waitSeconds(5))
                break;
            state = m_http.send("POST", stateUrl, serviceHeaders());
            stateData = state.json().object();
            if (stateData.value(QStringLiteral("isDeviceConsentedForPCS")).toBool())
                break;
        }
        if (!stateData.value(QStringLiteral("isDeviceConsentedForPCS")).toBool()) {
            m_error = QCoreApplication::translate("ICloudAuth", "Please confirm the access request on your Apple device and sync again.");
            return false;
        }
    }
    QUrl pcsUrl(setupBase() + QStringLiteral("/requestPCS"));
    pcsUrl.setQuery(serviceParameters());
    for (int attempt = 0; attempt < 10; ++attempt) {
        QJsonObject body;
        body.insert(QStringLiteral("appName"), QStringLiteral("photos"));
        body.insert(QStringLiteral("derivedFromUserAction"), attempt == 0);
        const HttpResponse response = m_http.send("POST", pcsUrl, serviceHeaders(), toJson(body));
        saveCookies();
        const QJsonObject data = response.json().object();
        if (data.value(QStringLiteral("status")).toString() == QLatin1String("success"))
            return true;
        const QString message = data.value(QStringLiteral("message")).toString();
        if (message != QLatin1String("Requested the device to upload cookies.")
            && message != QLatin1String("Cookies not available yet on server.")) {
            break;
        }
        if (!waitSeconds(5))
            break;
    }
    m_error = QCoreApplication::translate("ICloudAuth", "Apple did not grant access to the photos (Advanced Data Protection). Please try again later.");
    return false;
}

// The reason of the last failure.
QString ICloudAuth::errorString() const
{
    return m_error;
}
