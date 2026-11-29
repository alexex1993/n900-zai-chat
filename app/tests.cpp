#include "chat.h"
#include "protocol.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScriptEngine>

#include <cstdlib>
#include <cstdio>

void check(bool condition, const char *description)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

QByteArray response(const QByteArray &body)
{
    return "HTTP/1.1 200 OK\r\ncontent-type: text/event-stream; charset=UTF-8\r\n"
            "content-length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
}

QByteArray chunked(const QByteArray &body)
{
    QByteArray wire = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                      "Transfer-Encoding: chunked\r\n\r\n";
    for (int offset = 0; offset < body.size(); offset += 7) {
        const QByteArray chunk = body.mid(offset, 7);
        wire += QByteArray::number(chunk.size(), 16) + ";test=1\r\n" + chunk + "\r\n";
    }
    return wire + "0\r\nX-Test: OK\r\n\r\n";
}

void testStream()
{
    const QByteArray parts = ": hello\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"INTERNAL\"}}]}\r\n\r\n"
        "data: {\"choices\":[\r\n"
        "data: {\"delta\":{\"content\":\"Привет \\ud83d\\ude42\"}}]}\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\r\n\r\n"
        "data: {\"choices\":[],\"usage\":{}}\r\n\r\n"
        "data: [DONE]\r\n\r\n";
    const QByteArray wire = chunked(parts);
    CompletionStream stream;
    for (int i = 0; i < wire.size(); ++i)
        check(stream.feed(wire.mid(i, 1)), qPrintable(stream.error));
    check(stream.complete(), "valid chunked stream");
    check(stream.answer == QString::fromUtf8("Привет 🙂") && stream.truncated,
          "Unicode, hidden reasoning and token limit");

    CompletionStream incomplete;
    check(incomplete.feed(wire.left(wire.size() - 2)), "partial HTTP body is acceptable in flight");
    check(!incomplete.complete(), "incomplete HTTP body is rejected");

    CompletionStream length;
    check(length.feed(response(parts)) && length.complete(), "content-length transport");

    QByteArray cr = parts;
    cr.replace("\r\n", "\r");
    CompletionStream carriageReturns;
    check(carriageReturns.feed(response("\xef\xbb\xbf" + cr)) && carriageReturns.complete(),
          "SSE accepts an initial BOM and carriage return line endings");

    CompletionStream malformed;
    check(!malformed.feed(response("data: ({\"choices\":[]})\n\n")) && !malformed.complete(),
          "JSON parser rejects expressions");
    CompletionStream invalidUtf8;
    check(!invalidUtf8.feed(response("data: {\"x\":\"\xc0\xaf\"}\n\n")),
          "invalid UTF-8 is rejected");
    CompletionStream missingFinish;
    check(!missingFinish.feed(response("data: [DONE]\n\n")), "termination requires a finish reason");
    CompletionStream auth;
    check(!auth.feed("HTTP/1.1 401 Unauthorized\r\ncontent-length: 0\r\n\r\n")
          && auth.status() == 401, "unauthorized response");
    CompletionStream throttle;
    check(!throttle.feed("HTTP/1.1 429 Too Many Requests\r\ncontent-length: 0\r\n\r\n")
          && throttle.status() == 429, "rate limit response");
    CompletionStream oversized;
    check(!oversized.feed("HTTP/1.1 200 OK\r\ncontent-type: text/event-stream\r\n"
                          "content-length: 5000000\r\n\r\n"), "wire size limit");
}

void testStorage()
{
    Chat chat;
    chat.draft = QString::fromUtf8("Новый\nчерновик");
    chat.modified = QDateTime::currentMSecsSinceEpoch();
    for (int i = 0; i < 10; ++i) {
        Turn turn = { QString::fromUtf8("Вопрос %1").arg(i),
                      QString::fromUtf8("Ответ\n🙂"), i == 9 };
        chat.turns.append(turn);
    }

    const QByteArray payload = completionPayload(chat, QString::fromUtf8("Новый \"вопрос\""), 2);
    QScriptEngine engine;
    QScriptValue parser = engine.globalObject().property("JSON").property("parse");
    const QScriptValue json = parser.call(QScriptValue(), QScriptValueList() << QScriptValue(QString::fromUtf8(payload)));
    check(json.property("model").toString() == "glm-5.3-flash"
          && json.property("max_tokens").toInt32() == 8192, "model and answer settings");
    const QScriptValue messages = json.property("messages");
    check(messages.property("length").toInt32() == 18
          && messages.property(1).property("content").toString() == chat.turns.at(2).question,
          "recent context contains eight complete pairs");

    check(saveChat(chat), "write a complete snapshot");
    Chat reopened;
    const QString path = chatPath(chat.id);
    check(loadChat(path, reopened), "load a complete snapshot");
    check(reopened.draft == chat.draft && reopened.turns.size() == 10
          && reopened.turns.last().truncated && reopened.turns.last().answer == chat.turns.last().answer,
          "restore history and draft");
    chat.draft = QString(DraftLimit + 1, 'a');
    check(!saveChat(chat) && loadChat(path, reopened) && reopened.draft != chat.draft,
          "failed save preserves the prior snapshot");

    const QString first = exportChat(reopened, QDir::homePath());
    const QString second = exportChat(reopened, QDir::homePath());
    check(!first.isEmpty() && !second.isEmpty() && first != second, "exports never overwrite a prior export");
    const QByteArray exported = readSmallFile(first, 65536);
    check(exported.startsWith("\xef\xbb\xbf" "You\r\n") && exported.contains("Assistant\r\n")
          && !exported.contains(reopened.draft.toUtf8()), "TXT format excludes drafts");
    QFile::remove(first);
    QFile::remove(second);
    QDir::home().rmdir("N900 Chat");
    check(writePrivateFile(path, "bogus") && !loadChat(path, reopened), "malformed records are rejected");
    QFile::remove(path);
    check(validKey("dummy12345678.dummy") && !validKey("dummy12345678\r\nHeader"),
          "key validation blocks header injection");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testStream();
    testStorage();
    std::puts("Chat protocol and storage tests passed.");
    return 0;
}
