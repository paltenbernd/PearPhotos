#ifndef HTTPSESSION_H
#define HTTPSESSION_H

#include <QByteArray>
#include <QEventLoop>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <memory>

// The answer to one HTTP request.
struct HttpResponse
{
    int status = 0;                          // HTTP status; 0 = no answer (network error, timeout)
    QByteArray body;                         // empty for downloads into a file
    QHash<QByteArray, QByteArray> headers;   // names in lower case
    QString errorString;                     // Qt's description of a failure

    // Whether the server answered with 2xx.
    bool isSuccess() const;

    // A response header (name in any case), empty if missing.
    QByteArray header(const QByteArray &name) const;

    // The body parsed as JSON (null document if it is no JSON).
    QJsonDocument json() const;
};

// A cookie jar whose cookies can be saved and restored (iCloud session).
class PersistentCookieJar : public QNetworkCookieJar
{
    Q_OBJECT
public:
    // Creates an empty jar.
    explicit PersistentCookieJar(QObject *parent = nullptr);

    // All cookies in Netscape text form, one per line.
    QByteArray save() const;

    // Replaces all cookies with the saved ones.
    void restore(const QByteArray &data);

    // The value of a cookie by name (empty if missing).
    QByteArray value(const QByteArray &name) const;
};

// (Taken over from Pear Notes and extended by streaming up- and downloads.)
// Sends HTTP requests and WAITS for the answer (a local event loop keeps the
// thread responsive). The library scan and the transfers run in threads of
// their own and talk to the servers step by step, which keeps their logic
// straightforward. Large files (videos) are streamed from and to disk, so
// they never have to fit into memory.
class HttpSession : public QObject
{
    Q_OBJECT
public:
    // Creates a session with its own network access manager and cookie jar.
    explicit HttpSession(QObject *parent = nullptr);

    // Frees the network objects.
    ~HttpSession() override;

    // Sends a request and waits at most timeoutMs for the answer.
    HttpResponse send(const QByteArray &method, const QUrl &url,
                      const QHash<QByteArray, QByteArray> &headers = QHash<QByteArray, QByteArray>(),
                      const QByteArray &body = QByteArray(), int timeoutMs = 60000);

    // Sends the content of a file as request body (e.g. PUT of a video). The
    // timeout counts from the last progress, not from the start.
    HttpResponse sendFile(const QByteArray &method, const QUrl &url, const QHash<QByteArray, QByteArray> &headers,
                          const QString &filePath, int idleTimeoutMs = 120000);

    // Downloads url into filePath (written while it arrives). On failure the
    // file is removed. The timeout counts from the last progress.
    HttpResponse download(const QUrl &url, const QHash<QByteArray, QByteArray> &headers, const QString &filePath,
                          int idleTimeoutMs = 120000);

    // Adds HTTP basic authentication to every following request.
    void setBasicAuth(const QString &user, const QString &password);

    // The cookie jar (for saving and restoring a login).
    PersistentCookieJar &cookieJar();

    // The User-Agent header sent with every request.
    void setUserAgent(const QByteArray &userAgent);

signals:
    // Bytes of the running up- or download (total -1 if unknown).
    void progress(qint64 done, qint64 total);

private slots:
    // Stops waiting when the thread is asked to end (window closed during a transfer).
    void onInterruptCheck();
    // Restarts the idle timeout and reports the upload progress.
    void onUploadProgress(qint64 done, qint64 total);
    // Restarts the idle timeout and reports the download progress.
    void onDownloadProgress(qint64 done, qint64 total);
    // Writes arrived bytes of a download into the target file.
    void onReadyRead();

private:
    // Builds the request with the common headers.
    QNetworkRequest makeRequest(const QUrl &url, const QHash<QByteArray, QByteArray> &headers) const;

    // Waits for reply (with timeout) and collects the answer.
    HttpResponse finish(QNetworkReply &reply, int timeoutMs, bool idleTimeout);

    QPointer<QEventLoop> m_activeLoop;
    QPointer<QTimer> m_activeTimer;
    QPointer<QNetworkReply> m_activeReply;
    std::unique_ptr<QFile> m_downloadFile; // target of the running download() (empty otherwise)
    QByteArray m_authorization;
    QByteArray m_userAgent;
    std::unique_ptr<QNetworkAccessManager> m_network;
    std::unique_ptr<PersistentCookieJar> m_cookieJar; // not a Qt child of m_network; freed after it
};

#endif // HTTPSESSION_H
