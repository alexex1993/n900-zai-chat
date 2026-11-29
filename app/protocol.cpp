#include "protocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QRegExp>
#include <QScriptEngine>
#include <QSet>
#include <QTextCodec>

namespace {
const char Host[] = "api.z.ai";
const char Endpoint[] = "/api/coding/paas/v4/chat/completions";
const int WireLimit = 4 * 1024 * 1024;
const int LineLimit = 128 * 1024;

const char Policy[] =
    "You are a helpful assistant in a compact text-only mobile chat. Reply in the user's language. "
    "Always answer only in plain text that this chat can display. Use short paragraphs, blank lines, "
    "and simple numbered or hyphen lists. Do not use Markdown headings or emphasis, backticks or "
    "code fences, tables, HTML, LaTeX, Mermaid, SVG, image links, drawings, diagrams, flowcharts, "
    "ASCII art, box-drawing characters, emoji, or decorative symbols. When asked for an image, "
    "drawing, diagram, or table, explain it in words or a simple list. Write formulas as simple "
    "linear text. If code is needed, use plain indented text without formatting markers. "
    "Use letters of the user's language, digits, common punctuation, spaces, and line breaks.";

QByteArray quote(const QString &text)
{
    QByteArray out("\"");
    const QByteArray utf8 = text.toUtf8();
    for (int i = 0; i < utf8.size(); ++i) {
        const unsigned char c = utf8.at(i);
        if (c == '"' || c == '\\')
            out += QByteArray("\\") + char(c);
        else if (c < 32)
            out += "\\u00" + QByteArray::number(c, 16).rightJustified(2, '0');
        else
            out += char(c);
    }
    return out + '"';
}

QByteArray message(const char *role, const QString &content)
{
    return QByteArray("{\"role\":\"") + role + "\",\"content\":" + quote(content) + "}";
}
}

QByteArray completionPayload(const Chat &chat, const QString &question, int length)
{
    const char *instructions[] = {
        "Aim for about 80 words, usually two to four sentences.",
        "Usually stay within 250 words.",
        "Give explanations and examples as useful, aiming for up to 800 words."
    };
    QByteArray json = "{\"model\":\"glm-5.3-flash\",\"stream\":true,\"reasoning_effort\":\"low\","
                      "\"thinking\":{\"type\":\"enabled\",\"clear_thinking\":true},\"max_tokens\":";
    json += length == 2 ? "8192" : "4096";
    json += ",\"messages\":[" + message("system", QString(Policy) + "\n" + instructions[length]);

    int first = chat.turns.size();
    int available = ContextLimit - question.size();
    while (first > 0 && chat.turns.size() - first < 8) {
        const Turn &turn = chat.turns.at(first - 1);
        available -= turn.question.size() + turn.answer.size();
        if (available < 0)
            break;
        --first;
    }
    for (int i = first; i < chat.turns.size(); ++i) {
        const Turn &turn = chat.turns.at(i);
        json += "," + message("user", turn.question) + "," + message("assistant", turn.answer);
    }
    return json + "," + message("user", question) + "]}";
}

CompletionStream::CompletionStream()
    : truncated(false), phase(Headers), httpStatus(0), wireSize(0), remaining(-1),
      done(false), finish(false), skipLf(false), firstLine(true)
{
}

bool CompletionStream::fail(const QString &problem)
{
    error = problem;
    return false;
}

bool CompletionStream::parseHeaders(const QByteArray &headers)
{
    const QList<QByteArray> fields = headers.split('\n');
    const QByteArray statusLine = fields.first().trimmed();
    if (!QRegExp("HTTP/1\\.[01] [0-9]{3}( .*)?").exactMatch(QString::fromLatin1(statusLine)))
        return fail("Invalid HTTP response.");
    httpStatus = statusLine.mid(9, 3).toInt();
    if (httpStatus != 200) {
        const QString code = QString::number(httpStatus);
        if (httpStatus == 401 || httpStatus == 403)
            return fail("Z.AI refused access (" + code + "). Check the API key and Coding Plan.");
        if (httpStatus == 429)
            return fail("Z.AI rate limit reached (429). Try sending again later.");
        if (httpStatus == 408 || httpStatus == 504)
            return fail("Z.AI timed out (" + code + ").");
        if (httpStatus == 400 || httpStatus == 404)
            return fail("Z.AI rejected the request (" + code + "). Check model and Coding Plan access.");
        return fail("Z.AI returned HTTP " + code + ".");
    }

    QByteArray type;
    bool chunked = false;
    QSet<QByteArray> seen;
    for (int i = 1; i < fields.size(); ++i) {
        const QByteArray field = fields.at(i).trimmed();
        const int colon = field.indexOf(':');
        if (colon < 1)
            return fail("Invalid HTTP header.");
        const QByteArray name = field.left(colon).toLower();
        const QByteArray value = field.mid(colon + 1).trimmed().toLower();
        if (name != "content-type" && name != "content-length"
                && name != "transfer-encoding" && name != "content-encoding")
            continue;
        if (seen.contains(name))
            return fail("Ambiguous HTTP response headers.");
        seen.insert(name);
        if (name == "content-type")
            type = value.split(';').first().trimmed();
        if (name == "content-encoding" && value != "identity")
            return fail("Unsupported HTTP content encoding.");
        if (name == "transfer-encoding") {
            if (value != "chunked")
                return fail("Unsupported HTTP transfer encoding.");
            chunked = true;
        }
        if (name == "content-length") {
            bool ok = false;
            remaining = value.toLongLong(&ok);
            if (!ok || remaining < 0 || !QRegExp("[0-9]+").exactMatch(QString::fromLatin1(value)))
                return fail("Invalid HTTP content length.");
            if (remaining > WireLimit)
                return fail("Response exceeded its size limit.");
        }
    }
    if (type != "text/event-stream" || (chunked && remaining >= 0))
        return fail("Z.AI returned an invalid event stream.");
    phase = chunked ? ChunkSize : Identity;
    return true;
}

bool CompletionStream::feed(const QByteArray &bytes)
{
    if (!error.isEmpty())
        return false;
    if (bytes.size() > WireLimit - wireSize)
        return fail("Response exceeded its size limit.");
    wireSize += bytes.size();
    wire += bytes;

    while (!wire.isEmpty()) {
        if (phase == Headers) {
            const int boundary = wire.indexOf("\r\n\r\n");
            if (boundary == -1 && wire.size() <= 16384)
                return true;
            if (boundary == -1 || boundary > 16384)
                return fail("HTTP headers exceeded their size limit.");
            if (!parseHeaders(wire.left(boundary)))
                return false;
            wire.remove(0, boundary + 4);
        } else if (phase == Identity || phase == ChunkData) {
            const int count = remaining < 0 ? wire.size() : int(qMin(qint64(wire.size()), remaining));
            if (!feedEvents(wire.left(count)))
                return false;
            wire.remove(0, count);
            if (remaining >= 0) {
                remaining -= count;
                if (!remaining)
                    phase = phase == Identity ? End : ChunkEnd;
            }
        } else if (phase == ChunkEnd) {
            if (wire.size() < 2)
                return true;
            if (!wire.startsWith("\r\n"))
                return fail("Invalid HTTP chunk ending.");
            wire.remove(0, 2);
            phase = ChunkSize;
        } else if (phase == ChunkSize || phase == Trailers) {
            const int boundary = wire.indexOf("\r\n");
            if (boundary == -1 && wire.size() <= 8192)
                return true;
            if (boundary == -1 || boundary > 8192)
                return fail("Invalid HTTP chunk framing.");
            const QByteArray line = wire.left(boundary);
            wire.remove(0, boundary + 2);
            if (phase == Trailers) {
                if (line.isEmpty())
                    phase = End;
                else if (line.indexOf(':') < 1)
                    return fail("Invalid HTTP trailer.");
                continue;
            }
            const QByteArray size = line.split(';').first();
            bool ok = false;
            remaining = size.toLongLong(&ok, 16);
            if (!ok || !QRegExp("[0-9a-fA-F]+").exactMatch(QString::fromLatin1(size)))
                return fail("Invalid HTTP chunk size.");
            if (remaining > WireLimit)
                return fail("Response exceeded its size limit.");
            phase = remaining ? ChunkData : Trailers;
        } else {
            return fail("Unexpected data after the HTTP response.");
        }
    }
    return true;
}

bool CompletionStream::feedEvents(const QByteArray &bytes)
{
    for (int i = 0; i < bytes.size(); ++i) {
        const char c = bytes.at(i);
        if (skipLf) {
            skipLf = false;
            if (c == '\n')
                continue;
        }
        if (c != '\n' && c != '\r') {
            line += c;
            if (line.size() > LineLimit)
                return fail("Event exceeded its size limit.");
            continue;
        }
        skipLf = c == '\r';
        if (firstLine) {
            firstLine = false;
            if (line.startsWith("\xef\xbb\xbf"))
                line.remove(0, 3);
        }
        if (line.isEmpty()) {
            if (!event.isEmpty() && !parseEvent(event))
                return false;
            event.clear();
        } else if (line == "data" || line.startsWith("data:")) {
            line = line.mid(5);
            if (line.startsWith(' '))
                line.remove(0, 1);
            event += line + '\n';
            if (event.size() > LineLimit)
                return fail("Event exceeded its size limit.");
        }
        line.clear();
    }
    return true;
}

bool CompletionStream::parseEvent(const QByteArray &data)
{
    if (done)
        return fail("Unexpected event after the stream ended.");
    if (data.trimmed() == "[DONE]") {
        done = true;
        return finish || fail("The stream ended without a completion reason.");
    }

    QTextCodec::ConverterState state(QTextCodec::IgnoreHeader);
    const QString json = QTextCodec::codecForName("UTF-8")->toUnicode(data.constData(), data.size(), &state);
    if (state.invalidChars || state.remainingChars)
        return fail("Invalid UTF-8 in the event stream.");

    // Parse with the built-in JSON parser. Event data is never evaluated as JavaScript.
    static QScriptEngine engine;
    const QScriptValue parser = engine.globalObject().property("JSON").property("parse");
    const QScriptValue object = QScriptValue(parser).call(QScriptValue(), QScriptValueList() << QScriptValue(json));
    if (!object.isObject() || engine.hasUncaughtException()) {
        engine.clearExceptions();
        return fail("Invalid JSON in the event stream.");
    }
    if (object.property("error").isObject())
        return fail("Z.AI reported an error during generation.");
    const QScriptValue choices = object.property("choices");
    if (!choices.isArray())
        return fail("Invalid completion event.");
    const int count = choices.property("length").toInt32();
    if (!count)
        return true; // A final usage event may carry an empty choices array.
    const QScriptValue choice = choices.property(0);
    if (count != 1 || finish || !choice.isObject())
        return fail("Unexpected completion choice.");
    const QScriptValue content = choice.property("delta").property("content");
    if (content.isString()) {
        const QString addition = content.toString();
        if (!validText(addition))
            return fail("Invalid Unicode in the completion content.");
        if (addition.size() > AnswerLimit - answer.size())
            return fail("Answer exceeded its size limit.");
        answer += addition;
    } else if (content.isValid() && !content.isNull() && !content.isUndefined()) {
        return fail("Invalid completion content.");
    }

    const QScriptValue reason = choice.property("finish_reason");
    if (reason.isString() && !reason.toString().isEmpty()) {
        truncated = reason.toString() == "length";
        if (!truncated && reason.toString() != "stop")
            return fail("Z.AI ended the response without completing the answer.");
        finish = true;
    }
    return true;
}

bool CompletionStream::complete() const
{
    return error.isEmpty() && httpStatus == 200 && (phase == End || (phase == Identity && remaining < 0))
            && wire.isEmpty() && line.isEmpty() && event.isEmpty() && done && finish
            && !answer.trimmed().isEmpty();
}

CompletionRequest::CompletionRequest(QObject *parent)
    : QObject(parent), running(false), certificateFailed(false), tlsUnsupported(false)
{
    idleTimer.setInterval(45000);
    idleTimer.setSingleShot(true);
    deadline.setInterval(240000);
    deadline.setSingleShot(true);
    connect(&idleTimer, SIGNAL(timeout()), this, SLOT(timeout()));
    connect(&deadline, SIGNAL(timeout()), this, SLOT(timeout()));
    connect(&process, SIGNAL(started()), this, SLOT(started()));
    connect(&process, SIGNAL(readyReadStandardOutput()), this, SLOT(readOutput()));
    connect(&process, SIGNAL(readyReadStandardError()), this, SLOT(readDiagnostics()));
    connect(&process, SIGNAL(finished(int,QProcess::ExitStatus)),
            this, SLOT(finished(int,QProcess::ExitStatus)));
    connect(&process, SIGNAL(error(QProcess::ProcessError)), this, SLOT(processError(QProcess::ProcessError)));
}

bool CompletionRequest::start(const QByteArray &key, const QByteArray &payload)
{
    if (running || !validKey(key))
        return false;

    const QDir app(QCoreApplication::applicationDirPath());
    const QString bundled = app.filePath("tls/openssl");
    const QString configured = QString::fromLocal8Bit(qgetenv("N900_CHAT_OPENSSL"));
    QString program = configured.isEmpty() ? "/usr/bin/openssl" : configured;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    if (configured.isEmpty() && QFile::exists(bundled)) {
        program = bundled;
        environment.insert("LD_LIBRARY_PATH", app.filePath("tls"));
    }
    environment.insert("LC_ALL", "C");
    process.setProcessEnvironment(environment);
    const QString bundle = app.filePath("certs.pem");
    const QString caFile = QFile::exists(bundle) ? bundle : "/etc/ssl/certs/ca-certificates.crt";
    const QString host = QString::fromLatin1(Host);
    request = QByteArray("POST ") + Endpoint + " HTTP/1.1\r\nHost: " + Host
            + "\r\nAuthorization: Bearer " + key
            + "\r\nAccept: text/event-stream\r\nAccept-Encoding: identity\r\n"
              "Content-Type: application/json\r\nConnection: close\r\nContent-Length: "
            + QByteArray::number(payload.size()) + "\r\n\r\n" + payload;

    stream = CompletionStream();
    failure.clear();
    running = true;
    certificateFailed = false;
    tlsUnsupported = false;
    idleTimer.start();
    deadline.start();
    recordStage("connecting");
    process.start(program, QStringList() << "s_client" << "-quiet" << "-ign_eof" << "-tls1_2"
                  << "-connect" << (host + ":443") << "-servername" << host
                  << "-verify" << "12" << "-verify_return_error"
                  << "-verify_hostname" << host << "-CAfile" << caFile);
    return true;
}

void CompletionRequest::started()
{
    const qint64 written = process.write(request);
    const bool ok = written == request.size();
    request.fill('\0');
    request.clear();
    process.closeWriteChannel();
    if (!ok)
        stop("Unable to send the request to the HTTPS transport.");
}

void CompletionRequest::readOutput()
{
    const QByteArray bytes = process.readAllStandardOutput();
    if (!running || !failure.isEmpty() || bytes.isEmpty())
        return;
    idleTimer.start();
    const int previous = stream.answer.size();
    const bool ok = stream.feed(bytes);
    if (!ok)
        stop(stream.error);
    else if (stream.answer.size() > previous) {
        if (!previous)
            recordStage("receiving");
        emit progress(stream.answer);
    }
}

void CompletionRequest::readDiagnostics()
{
    const QByteArray text = process.readAllStandardError().toLower();
    certificateFailed = certificateFailed || text.contains("verify error")
            || text.contains("certificate verify failed") || text.contains("error loading");
    tlsUnsupported = tlsUnsupported || text.contains("unknown option")
            || text.contains("unrecognized option") || text.contains("symbol lookup error");
}

void CompletionRequest::finished(int code, QProcess::ExitStatus status)
{
    if (!running)
        return;
    readDiagnostics();
    readOutput();
    running = false;
    idleTimer.stop();
    deadline.stop();
    request.fill('\0');
    request.clear();

    if (!failure.isEmpty()) {
        recordStage("request-stopped");
        emit failed(failure);
    } else if (code == 0 && status == QProcess::NormalExit && stream.complete()) {
        recordStage("response-complete");
        emit succeeded(stream.answer, stream.truncated);
    } else {
        recordStage("request-failed");
        if (certificateFailed)
            emit failed("HTTPS certificate validation failed. Check the phone clock and CA bundle.");
        else if (tlsUnsupported)
            emit failed("The HTTPS transport needs OpenSSL with TLS 1.2 and hostname verification.");
        else if (stream.status() == 200)
            emit failed("The response stream ended before a complete answer arrived.");
        else
            emit failed("Could not connect to Z.AI over HTTPS. Check the network and TLS runtime.");
    }
}

void CompletionRequest::processError(QProcess::ProcessError error)
{
    if (running && error == QProcess::FailedToStart) {
        failure = "Could not start OpenSSL. Check the HTTPS runtime.";
        finished(1, QProcess::CrashExit);
    }
}

void CompletionRequest::stop(const QString &problem)
{
    if (!running || !failure.isEmpty())
        return;
    failure = problem;
    if (process.state() != QProcess::NotRunning)
        process.kill();
}

void CompletionRequest::cancel()
{
    stop("Request cancelled. Draft kept.");
}

void CompletionRequest::timeout()
{
    stop("The request timed out. Send again when the network is available.");
}
