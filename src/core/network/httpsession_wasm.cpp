// SPDX-License-Identifier: GPL-3.0-or-later
// HttpSession in the browser (WebAssembly). The library scan, the loaders and the transfers
// run in worker threads (web workers) and wait for every answer, as on the desktop. A web
// worker may do exactly that with a synchronous XMLHttpRequest, which needs neither a nested
// event loop nor Asyncify. The few requests of the settings page on the main thread are short
// (sign-in, folder list); there the browser waits as well.
//
// The browser adds cookies, Host, User-Agent and the like itself; these headers are not set.
// Downloads are fetched in pieces (HTTP range requests), so even a large video never has to
// be held in memory as a whole.
#include "httpsession.h"
#include "activitylog.h"
#include <QFileInfo>
#include <QCoreApplication>
#include <emscripten.h>

EM_JS_DEPS(pearphotos_http, "$UTF8ToString,$stringToUTF8,$lengthBytesUTF8");

// Sends one synchronous XMLHttpRequest and keeps the answer (status, headers, body, error)
// for the take functions below. Every thread has a JavaScript global object of its own,
// so the threads do not disturb each other. Returns the HTTP status (0: no answer).
EM_JS(int, pearphotos_xhr_send,
      (const char *method, const char *url, const char *headers, const unsigned char *body, int bodyLength,
       int timeoutMs),
      {
          var answer = {status : 0, headers : "", body : new Uint8Array(0), error : ""};
          globalThis.pearphotosAnswer = answer;
          var inWorker = typeof window === 'undefined';
          var request = new XMLHttpRequest();
          try {
              request.open(UTF8ToString(method), UTF8ToString(url), false);
              if (inWorker) {
                  request.responseType = 'arraybuffer';
                  if (timeoutMs > 0)
                      request.timeout = timeoutMs;
              } else {
                  // a synchronous request of the page itself only delivers text: one byte per character
                  request.overrideMimeType('text/plain; charset=x-user-defined');
              }
              var lines = UTF8ToString(headers).split('\n');
              for (var i = 0; i < lines.length; ++i) {
                  var colon = lines[i].indexOf(':');
                  if (colon > 0)
                      request.setRequestHeader(lines[i].substring(0, colon), lines[i].substring(colon + 1).trim());
              }
              // a copy: the memory of WebAssembly is shared between the threads and cannot be sent
              request.send(bodyLength > 0 ? HEAPU8.slice(body, body + bodyLength) : null);
          } catch (e) {
              answer.error = String(e && e.message ? e.message : e);
              console.warn('Pear Photos: ' + UTF8ToString(method) + ' failed: ' + answer.error);
              return 0;
          }
          answer.status = request.status;
          answer.headers = request.getAllResponseHeaders() || "";
          if (inWorker) {
              answer.body = new Uint8Array(request.response || new ArrayBuffer(0));
          } else {
              var text = request.responseText || "";
              var bytes = new Uint8Array(text.length);
              for (var j = 0; j < text.length; ++j)
                  bytes[j] = text.charCodeAt(j) & 0xff;
              answer.body = bytes;
          }
          if (request.status === 0)
              answer.error = 'The server cannot be reached.';
          if (request.status === 0 || request.status >= 400) {
              // for diagnosis in the console of the browser (only the path, never the login)
              var shown = new URL(UTF8ToString(url), location.href).pathname;
              console.warn('Pear Photos: ' + UTF8ToString(method) + ' ' + shown + ' -> HTTP ' + request.status);
          }
          return request.status;
      });

// The length of the body of the last answer.
EM_JS(int, pearphotos_xhr_body_length, (), { return globalThis.pearphotosAnswer.body.length; });

// Copies the body of the last answer to target (and forgets it).
EM_JS(void, pearphotos_xhr_take_body, (unsigned char *target), {
    if (target)
        HEAPU8.set(globalThis.pearphotosAnswer.body, target);
    globalThis.pearphotosAnswer.body = new Uint8Array(0);
});

// The length (UTF-8 bytes) of the headers (which 0) or the error text (which 1) of the last answer.
EM_JS(int, pearphotos_xhr_text_length, (int which), {
    var answer = globalThis.pearphotosAnswer;
    return lengthBytesUTF8(which ? answer.error : answer.headers);
});

// Copies the headers (which 0) or the error text (which 1) of the last answer to target.
EM_JS(void, pearphotos_xhr_take_text, (int which, char *target, int capacity), {
    var answer = globalThis.pearphotosAnswer;
    stringToUTF8(which ? answer.error : answer.headers, target, capacity);
});

namespace {

// Size of one piece of a download.
const qint64 kPieceBytes = 16LL * 1024 * 1024;

// Whether the browser sets a header itself (setting it would only cause an error message).
bool setByBrowser(const QByteArray &name)
{
    static const QList<QByteArray> names = {"user-agent", "content-length", "host",       "connection",
                                            "accept-encoding", "cookie",    "origin",     "referer",
                                            "keep-alive", "te",             "trailer",    "transfer-encoding"};
    return names.contains(name.toLower());
}

// A text of the last answer (0: headers, 1: error).
QString takeText(int which)
{
    const int length = pearphotos_xhr_text_length(which);
    QByteArray text(length + 1, '\0');
    pearphotos_xhr_take_text(which, text.data(), int(text.size()));
    text.truncate(length);
    return QString::fromUtf8(text);
}

// Whether a header is among the headers (name in lower case, the headers in any case).
bool hasHeader(const QHash<QByteArray, QByteArray> &headers, const QByteArray &name)
{
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        if (it.key().toLower() == name)
            return true;
    }
    return false;
}

} // namespace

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
    QByteArray lines;
    // Nextcloud then leaves out "WWW-Authenticate: Basic": the browser must not show a login window
    lines += "X-Requested-With: XMLHttpRequest\n";
    if (!m_authorization.isEmpty() && !hasHeader(headers, "authorization"))
        lines += "Authorization: " + m_authorization + '\n';
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        if (!setByBrowser(it.key()))
            lines += it.key() + ": " + it.value() + '\n';
    }
    const QByteArray address = url.toString(QUrl::FullyEncoded).toUtf8();
    HttpResponse response;
    response.status = pearphotos_xhr_send(method.constData(), address.constData(), lines.constData(),
                                          reinterpret_cast<const unsigned char *>(body.constData()),
                                          int(body.size()), timeoutMs);
    const QStringList headerLines = takeText(0).split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
    for (const QString &line : headerLines) {
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (colon > 0)
            response.headers.insert(line.left(colon).trimmed().toLower().toLatin1(),
                                    line.mid(colon + 1).trimmed().toUtf8());
    }
    if (response.status == 0)
        response.errorString = takeText(1);
    const int length = pearphotos_xhr_body_length();
    if (length > 0) {
        response.body = QByteArray(length, Qt::Uninitialized);
        pearphotos_xhr_take_body(reinterpret_cast<unsigned char *>(response.body.data()));
    } else {
        pearphotos_xhr_take_body(nullptr);
    }
    return logged(activity, response);
}

// Sends the content of a file as request body (read as a whole: the browser needs it in one piece).
HttpResponse HttpSession::sendFile(const QByteArray &method, const QUrl &url,
                                   const QHash<QByteArray, QByteArray> &headers, const QString &filePath, int)
{
    const int activity = ActivityLog::begin(ActivityLog::describe(method, url.path()));
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        HttpResponse response;
        response.errorString = tr("The file %1 cannot be read.").arg(filePath);
        return logged(activity, response);
    }
    const QByteArray data = file.readAll();
    file.close();
    emit progress(0, data.size());
    const HttpResponse response = send(method, url, headers, data, 0); // no time limit: it may be a large video
    emit progress(data.size(), data.size());
    return logged(activity, response);
}

// Downloads url into filePath, piece by piece.
HttpResponse HttpSession::download(const QUrl &url, const QHash<QByteArray, QByteArray> &headers,
                                   const QString &filePath, int idleTimeoutMs)
{
    const int activity = ActivityLog::begin(ActivityLog::describe(QByteArrayLiteral("GET"), url.path()));
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        HttpResponse response;
        response.errorString = tr("The file %1 cannot be written.").arg(filePath);
        return logged(activity, response, QFileInfo(filePath).size());
    }
    const bool inPieces = !hasHeader(headers, "range"); // otherwise the caller wants a range of its own
    qint64 offset = 0;
    HttpResponse response;
    bool written = true;
    for (;;) {
        QHash<QByteArray, QByteArray> pieceHeaders = headers;
        if (inPieces)
            pieceHeaders.insert("Range", "bytes=" + QByteArray::number(offset) + '-'
                                             + QByteArray::number(offset + kPieceBytes - 1));
        response = send("GET", url, pieceHeaders, QByteArray(), idleTimeoutMs);
        if (inPieces && offset == 0 && response.status == 416) // an empty file has no range
            response = send("GET", url, headers, QByteArray(), idleTimeoutMs);
        if (!response.isSuccess())
            break;
        written = file.write(response.body) == response.body.size();
        offset += response.body.size();
        if (!written || response.status != 206 || response.body.isEmpty())
            break; // the whole file (200), or the piece the caller asked for
        const QByteArray range = response.header("content-range"); // bytes 0-16777215/123456789
        const qint64 total = range.mid(range.indexOf('/') + 1).toLongLong();
        emit progress(offset, total > 0 ? total : -1);
        if (!inPieces || total <= 0 || offset >= total)
            break;
    }
    response.body.clear();
    const bool ok = response.isSuccess() && written && file.flush();
    file.close();
    if (!ok) {
        file.remove();
        if (response.isSuccess())
            response.errorString = tr("The file %1 cannot be written.").arg(filePath);
    }
    return logged(activity, response, QFileInfo(filePath).size());
}
