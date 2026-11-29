#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "chat.h"

#include <QObject>
#include <QProcess>
#include <QTimer>

QByteArray completionPayload(const Chat &chat, const QString &question, int length);

class CompletionStream {
public:
    CompletionStream();
    bool feed(const QByteArray &bytes);
    bool complete() const;
    int status() const { return httpStatus; }
    QString answer;
    QString error;
    bool truncated;

private:
    enum Phase { Headers, Identity, ChunkSize, ChunkData, ChunkEnd, Trailers, End };
    bool parseHeaders(const QByteArray &headers);
    bool feedEvents(const QByteArray &bytes);
    bool parseEvent(const QByteArray &event);
    bool fail(const QString &problem);

    Phase phase;
    int httpStatus;
    int wireSize;
    qint64 remaining;
    QByteArray wire;
    QByteArray line;
    QByteArray event;
    bool done;
    bool finish;
    bool skipLf;
    bool firstLine;
};

class CompletionRequest : public QObject {
    Q_OBJECT
public:
    explicit CompletionRequest(QObject *parent = 0);
    bool start(const QByteArray &key, const QByteArray &payload);
    void cancel();

signals:
    void progress(const QString &answer);
    void succeeded(const QString &answer, bool truncated);
    void failed(const QString &problem);

private slots:
    void started();
    void readOutput();
    void readDiagnostics();
    void finished(int code, QProcess::ExitStatus status);
    void processError(QProcess::ProcessError error);
    void timeout();

private:
    void stop(const QString &problem);

    QProcess process;
    QTimer idleTimer;
    QTimer deadline;
    CompletionStream stream;
    QByteArray request;
    bool running;
    QString failure;
    bool certificateFailed;
    bool tlsUnsupported;
};

#endif
