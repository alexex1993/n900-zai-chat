#ifndef CHAT_H
#define CHAT_H

#include <QByteArray>
#include <QList>
#include <QString>

class QDir;

enum { DraftLimit = 2048, PairLimit = 128, HistoryLimit = 180000,
       AnswerLimit = 32000, ContextLimit = 16000 };

struct Turn {
    QString question;
    QString answer;
    bool truncated;
};

struct Chat {
    QString id;
    QString draft;
    QList<Turn> turns;
    qint64 modified;
    Chat();
    QString title() const;
    int historySize() const;
};

QDir dataDirectory();
QString chatPath(const QString &id);
bool loadChat(const QString &path, Chat &chat);
bool saveChat(const Chat &chat);
bool writePrivateFile(const QString &path, const QByteArray &bytes);
QByteArray readSmallFile(const QString &path, int limit);
bool validKey(const QByteArray &key);
bool validText(const QString &text);
QString exportChat(const Chat &chat, const QString &location);
void recordStage(const char *stage);

#endif
