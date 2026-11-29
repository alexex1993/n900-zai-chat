#include "chat.h"

#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegExp>
#include <QTemporaryFile>
#include <QTextCodec>
#include <QUuid>

#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
const quint32 Magic = 0x4e434831;
const int FileLimit = 4 * (HistoryLimit + DraftLimit) + 8192;

bool writeSnapshot(const QString &path, const QByteArray &bytes, bool publishNew)
{
    QTemporaryFile temp(QFileInfo(path).absolutePath() + "/.writing-XXXXXX");
    if (!temp.open() || temp.write(bytes) != bytes.size()
            || !temp.flush() || ::fsync(temp.handle()) != 0)
        return false;
    temp.close();

    const QByteArray source = QFile::encodeName(temp.fileName());
    const QByteArray destination = QFile::encodeName(path);
    if (publishNew && !QFileInfo(path).absoluteDir().mkdir(
            QFileInfo(path).fileName() + ".lock"))
        return false;

    const bool written = (!publishNew || (!QFileInfo(path).exists()
                         && !QFileInfo(path).isSymLink()))
                         && ::rename(source.constData(), destination.constData()) == 0;
    if (publishNew)
        QFileInfo(path).absoluteDir().rmdir(QFileInfo(path).fileName() + ".lock");
    return written;
}

}

bool validText(const QString &text)
{
    for (int i = 0; i < text.size(); ++i) {
        const ushort unit = text.at(i).unicode();
        if (unit >= 0xd800 && unit <= 0xdbff) {
            ++i;
            if (i >= text.size() || text.at(i).unicode() < 0xdc00
                    || text.at(i).unicode() > 0xdfff)
                return false;
        } else if (unit >= 0xdc00 && unit <= 0xdfff) {
            return false;
        }
    }
    return true;
}

namespace {
bool readText(QDataStream &stream, QString &text, int limit)
{
    quint32 length = 0;
    stream >> length;
    if (stream.status() != QDataStream::Ok || length > quint32(4 * limit)
            || qint64(length) > stream.device()->bytesAvailable())
        return false;
    QByteArray bytes(length, '\0');
    if (stream.readRawData(bytes.data(), length) != int(length))
        return false;
    QTextCodec::ConverterState state(QTextCodec::IgnoreHeader);
    text = QTextCodec::codecForName("UTF-8")->toUnicode(bytes.constData(), bytes.size(), &state);
    return state.invalidChars == 0 && state.remainingChars == 0
            && text.size() <= limit && validText(text);
}

void writeText(QDataStream &stream, const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    stream << quint32(bytes.size());
    stream.writeRawData(bytes.constData(), bytes.size());
}
}

Chat::Chat() : id(QUuid::createUuid().toString().mid(1, 36)), modified(0)
{
}

QString Chat::title() const
{
    const QString text = (turns.isEmpty() ? draft : turns.first().question).simplified();
    if (text.isEmpty())
        return "Untitled chat";
    if (text.size() <= 64)
        return text;
    int end = 61;
    if (text.at(end - 1).unicode() >= 0xd800 && text.at(end - 1).unicode() <= 0xdbff)
        --end;
    return text.left(end) + QString::fromUtf8("…");
}

int Chat::historySize() const
{
    int size = 0;
    foreach (const Turn &turn, turns)
        size += turn.question.size() + turn.answer.size();
    return size;
}

QDir dataDirectory()
{
    const QString path = QDir::home().filePath(".n900-chat");
    ::mkdir(QFile::encodeName(path).constData(), 0700);
    return QDir(path);
}

QString chatPath(const QString &id)
{
    return dataDirectory().filePath(id + ".chat");
}

QByteArray readSmallFile(const QString &path, int limit)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit)
        return QByteArray();
    const QByteArray bytes = file.read(limit + 1);
    return file.error() == QFile::NoError && bytes.size() <= limit ? bytes : QByteArray();
}

bool writePrivateFile(const QString &path, const QByteArray &bytes)
{
    return writeSnapshot(path, bytes, false);
}

bool loadChat(const QString &path, Chat &chat)
{
    const QByteArray bytes = readSmallFile(path, FileLimit);
    QDataStream stream(bytes);
    stream.setVersion(QDataStream::Qt_4_6);
    quint32 magic = 0;
    quint16 count = 0;
    Chat next;
    next.id = QFileInfo(path).completeBaseName();
    if (!QRegExp("[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}").exactMatch(next.id))
        return false;
    stream >> magic >> next.modified >> count;
    if (magic != Magic || next.modified < 1 || count > PairLimit
            || !readText(stream, next.draft, DraftLimit))
        return false;

    for (int i = 0; i < count; ++i) {
        Turn turn;
        quint8 truncated = 0;
        if (!readText(stream, turn.question, DraftLimit) || turn.question.trimmed().isEmpty()
                || !readText(stream, turn.answer, AnswerLimit) || turn.answer.trimmed().isEmpty())
            return false;
        stream >> truncated;
        if (truncated > 1)
            return false;
        turn.truncated = truncated;
        next.turns.append(turn);
    }
    if (!stream.atEnd() || stream.status() != QDataStream::Ok || next.historySize() > HistoryLimit)
        return false;
    chat = next;
    return true;
}

bool saveChat(const Chat &chat)
{
    if (chat.draft.size() > DraftLimit || !validText(chat.draft) || chat.modified < 1
            || chat.turns.size() > PairLimit || chat.historySize() > HistoryLimit)
        return false;
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_4_6);
    stream << Magic << chat.modified << quint16(chat.turns.size());
    writeText(stream, chat.draft);
    foreach (const Turn &turn, chat.turns) {
        if (turn.question.size() > DraftLimit || turn.answer.size() > AnswerLimit
                || !validText(turn.question) || !validText(turn.answer)
                || turn.question.trimmed().isEmpty() || turn.answer.trimmed().isEmpty())
            return false;
        writeText(stream, turn.question);
        writeText(stream, turn.answer);
        stream << quint8(turn.truncated);
    }
    return stream.status() == QDataStream::Ok && writePrivateFile(chatPath(chat.id), bytes);
}

bool validKey(const QByteArray &key)
{
    if (key.size() < 12 || key.size() > 512)
        return false;
    for (int i = 0; i < key.size(); ++i) {
        const char c = key.at(i);
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
            return false;
    }
    return true;
}

QString exportChat(const Chat &chat, const QString &location)
{
    QDir directory(location);
    if (!directory.exists() || !directory.mkpath("N900 Chat") || !directory.cd("N900 Chat"))
        return QString();

    QString transcript;
    foreach (const Turn &turn, chat.turns) {
        transcript += "You\n" + turn.question + "\n\nAssistant\n" + turn.answer + "\n";
        if (turn.truncated)
            transcript += "[Answer reached its output limit.]\n";
        transcript += "\n";
    }
    transcript.replace("\r\n", "\n").replace('\r', '\n').replace("\n", "\r\n");
    const QByteArray bytes = "\xef\xbb\xbf" + transcript.toUtf8();
    const QString prefix = "chat-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")
            + "-" + chat.id.left(8);
    for (int i = 0; i < 100; ++i) {
        const QString suffix = i ? "-" + QString::number(i) : QString();
        const QString path = directory.filePath(prefix + suffix + ".txt");
        if (QFileInfo(path).exists() || QFileInfo(path).isSymLink())
            continue;
        if (writeSnapshot(path, bytes, true))
            return path;
        if (!QFileInfo(path).exists() && !QFileInfo(path + ".lock").exists())
            return QString();
    }
    return QString();
}

void recordStage(const char *stage)
{
    writePrivateFile(dataDirectory().filePath("last-stage"), QByteArray(stage) + '\n');
}
