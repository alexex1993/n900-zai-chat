#include "chat.h"
#include "protocol.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegExp>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextCursor>
#include <QTextCodec>
#include <QTimer>
#include <QVBoxLayout>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
const char AppName[] = "Zai Chat";
const char *const Languages[] = { "Phone default", "English", "Russian" };
const char InputPath[] = "/apps/osso/inputmethod/hildon-im-languages/";

struct Entry {
    QString path;
    Chat chat;
    bool invalid;
    bool unsaved;
};

bool newestFirst(const Entry &a, const Entry &b)
{
    if (a.chat.modified == b.chat.modified)
        return a.path < b.path;
    return a.chat.modified > b.chat.modified;
}

QByteArray inputSetting(const QStringList &arguments, bool *ok = 0)
{
    QProcess tool;
    tool.start("/usr/bin/gconftool-2", arguments);
    const bool success = tool.waitForFinished(250) && tool.exitStatus() == QProcess::NormalExit
            && tool.exitCode() == 0;
    if (ok)
        *ok = success;
    return success ? tool.readAllStandardOutput().trimmed() : QByteArray();
}

QString shortened(const QString &text, int size)
{
    if (text.size() <= size)
        return text;
    if (text.at(size - 1).unicode() >= 0xd800 && text.at(size - 1).unicode() <= 0xdbff)
        --size;
    return text.left(size);
}

QAbstractSlider::SliderAction transcriptScrollAction(const QKeyEvent &key)
{
#ifdef Q_WS_MAEMO_5
    // The Russian XKB layout repurposes some physical arrow keys as text keys.
    enum { UpArrow = 111, LeftArrow = 113, DownArrow = 116 };
    switch (key.nativeScanCode()) {
    case UpArrow:
    case LeftArrow:
        return QAbstractSlider::SliderSingleStepSub;
    case DownArrow:
        return QAbstractSlider::SliderSingleStepAdd;
    }
#endif
    switch (key.key()) {
    case Qt::Key_Up:
    case Qt::Key_Left:
        return QAbstractSlider::SliderSingleStepSub;
    case Qt::Key_Down:
    case Qt::Key_Right:
        return QAbstractSlider::SliderSingleStepAdd;
    case Qt::Key_PageUp:
        return QAbstractSlider::SliderPageStepSub;
    case Qt::Key_PageDown:
        return QAbstractSlider::SliderPageStepAdd;
    default:
        return QAbstractSlider::SliderNoAction;
    }
}

class ChatWindow : public QWidget {
    Q_OBJECT
public:
    ChatWindow();

protected:
    void closeEvent(QCloseEvent *event);
    bool eventFilter(QObject *object, QEvent *event);
    void resizeEvent(QResizeEvent *event);

private slots:
    void listMenu();
    void chatMenu();
    void inputMenu();
    void showHelp();
    void showChats();
    void newChat();
    void openSelected();
    void saveNow();
    void draftChanged();
    void sendOrCancel();
    void previewReady(const QString &answer);
    void paintPreview();
    void requestSucceeded(const QString &answer, bool truncated);
    void requestFailed(const QString &problem);
    void requestSetupKey();
    void chooseKey();
    void exportSelected();
    void exportCurrent();
    void changeFont(QAction *action);
    void changeTheme(QAction *action);
    void changeLength(QAction *action);
    void changeInput(QAction *action);
    void refreshInput();

private:
    QMenu *choices(QMenu *menu, const QString &title, const QStringList &values,
                   int selected, const char *slot);
    void addSettings(QMenu &menu);
    void applyTheme();
    void applyFont();
    void readPreferences();
    void savePreferences();
    void refreshChats();
    void enterChat(const Chat &chat);
    bool saveCurrent(bool force = false);
    void syncDraft();
    void renderChat(bool bottom);
    void insertTurn(QTextCursor &cursor, const Turn &turn);
    void label(QTextCursor &cursor, const QString &text, const QColor &color);
    void body(QTextCursor &cursor, const QString &text);
    void updateTitle();
    void setBusy(bool active);
    void setNotice(const QString &message, bool warning = false);
    QByteArray apiKey() const;
    bool enterKey();
    void exportToStorage(const Chat &chat);
    void restoreInput();

    QStackedWidget *pages;
    QWidget *listPage;
    QWidget *chatPage;
    QListWidget *chatList;
    QLabel *emptyList;
    QPushButton *openButton;
    QPushButton *listOptions;
    QLabel *chatTitle;
    QPushButton *backButton;
    QPushButton *chatOptions;
    QPlainTextEdit *transcript;
    QPlainTextEdit *editor;
    QPushButton *inputButton;
    QPushButton *sendButton;
    QLabel *notice;
    QColor ink;
    QColor accent;
    Chat current;
    QList<Entry> entries;
    QMap<QString, Chat> pending;
    CompletionRequest completion;
    QTimer redraw;
    QString preview;
    int displayed;
    int fontChoice;
    int themeChoice;
    int lengthChoice;
    int inputChoice;
    bool busy;
    bool loading;
    QByteArray originalInput;
    QByteArray appliedInput;
};

ChatWindow::ChatWindow()
    : pages(new QStackedWidget(this)), listPage(new QWidget), chatPage(new QWidget),
      chatList(new QListWidget), emptyList(new QLabel("No saved chats")),
      openButton(new QPushButton("Open")), listOptions(new QPushButton("Menu")),
      chatTitle(new QLabel), backButton(new QPushButton("‹  Chats")),
      chatOptions(new QPushButton("Menu")), transcript(new QPlainTextEdit),
      editor(new QPlainTextEdit), inputButton(new QPushButton),
      sendButton(new QPushButton("Send")), notice(new QLabel),
      displayed(0), fontChoice(0), themeChoice(0), lengthChoice(1), inputChoice(0),
      busy(false), loading(false)
{
    setWindowTitle(AppName);
    setWindowIcon(QIcon(QApplication::applicationDirPath() + "/zai-chat.png"));
    setObjectName("ChatWindow");
    setMinimumSize(530, 285);
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->addWidget(pages);

    pages->addWidget(listPage);
    pages->addWidget(chatPage);
    listPage->setObjectName("ListPage");
    chatPage->setObjectName("ChatPage");

    QVBoxLayout *listLayout = new QVBoxLayout(listPage);
    QHBoxLayout *listTools = new QHBoxLayout;
    listLayout->setContentsMargins(16, 12, 16, 14);
    listLayout->setSpacing(10);
    QLabel *heading = new QLabel("Chats");
    heading->setObjectName("Heading");
    QPushButton *create = new QPushButton("New chat");
    create->setObjectName("Primary");
    listTools->addWidget(heading, 1);
    listTools->addWidget(create);
    listTools->addWidget(openButton);
    listTools->addWidget(listOptions);
    listLayout->addLayout(listTools);

    chatList->setObjectName("ChatList");
    chatList->setTextElideMode(Qt::ElideRight);
    chatList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    chatList->setAlternatingRowColors(true);
    listLayout->addWidget(chatList, 1);
    emptyList->setObjectName("Empty");
    emptyList->setAlignment(Qt::AlignCenter);
    listLayout->addWidget(emptyList, 1);

    QVBoxLayout *chatLayout = new QVBoxLayout(chatPage);
    chatLayout->setContentsMargins(12, 8, 12, 8);
    chatLayout->setSpacing(7);
    QHBoxLayout *chatTools = new QHBoxLayout;
    chatTools->addWidget(backButton);
    chatTitle->setObjectName("ChatTitle");
    chatTitle->setTextFormat(Qt::PlainText);
    chatTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    chatTools->addWidget(chatTitle, 1);
    chatTools->addWidget(chatOptions);
    chatLayout->addLayout(chatTools);

    transcript->setObjectName("Transcript");
    transcript->setAccessibleName("Conversation");
    transcript->setReadOnly(true);
    transcript->setFocusPolicy(Qt::StrongFocus);
    transcript->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    transcript->document()->setDocumentMargin(12);
    chatLayout->addWidget(transcript, 1);

    QHBoxLayout *composer = new QHBoxLayout;
    editor->setObjectName("Editor");
    editor->setAccessibleName("Message");
    editor->setTabChangesFocus(true);
    editor->setFixedHeight(67);
    editor->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    QFont inputFont = font();
    inputFont.setPixelSize(17);
    editor->setFont(inputFont);
    composer->addWidget(editor, 1);
    sendButton->setObjectName("Primary");
    sendButton->setFixedSize(105, 67);
    composer->addWidget(sendButton);
    chatLayout->addLayout(composer);

    QHBoxLayout *foot = new QHBoxLayout;
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);
    notice->setObjectName("Notice");
    inputButton->setObjectName("Input");
    inputButton->setMinimumWidth(112);
    foot->addWidget(notice, 1);
    foot->addWidget(inputButton);
    chatLayout->addLayout(foot);

    editor->installEventFilter(this);
    transcript->installEventFilter(this);
    transcript->viewport()->installEventFilter(this);
    redraw.setInterval(200);
    redraw.setSingleShot(true);
    connect(&redraw, SIGNAL(timeout()), this, SLOT(paintPreview()));
    connect(&completion, SIGNAL(progress(QString)), this, SLOT(previewReady(QString)));
    connect(&completion, SIGNAL(succeeded(QString,bool)), this, SLOT(requestSucceeded(QString,bool)));
    connect(&completion, SIGNAL(failed(QString)), this, SLOT(requestFailed(QString)));
    connect(create, SIGNAL(clicked()), this, SLOT(newChat()));
    connect(openButton, SIGNAL(clicked()), this, SLOT(openSelected()));
    connect(listOptions, SIGNAL(clicked()), this, SLOT(listMenu()));
    connect(chatList, SIGNAL(itemActivated(QListWidgetItem*)), this, SLOT(openSelected()));
    connect(backButton, SIGNAL(clicked()), this, SLOT(showChats()));
    connect(chatOptions, SIGNAL(clicked()), this, SLOT(chatMenu()));
    connect(inputButton, SIGNAL(clicked()), this, SLOT(inputMenu()));
    connect(editor, SIGNAL(textChanged()), this, SLOT(draftChanged()));
    connect(sendButton, SIGNAL(clicked()), this, SLOT(sendOrCancel()));
    connect(qApp, SIGNAL(focusChanged(QWidget*,QWidget*)), this, SLOT(refreshInput()));

    readPreferences();
    applyTheme();
    applyFont();
    refreshChats();
    chatList->setFocus();
    recordStage("chat-list");
    QTimer::singleShot(0, this, SLOT(requestSetupKey()));
}

void ChatWindow::applyTheme()
{
    const bool dark = themeChoice == 1;
    const QString base = dark ? "#151e24" : "#f1ece3";
    const QString panel = dark ? "#1d2931" : "#fffdf7";
    const QString alternate = dark ? "#25353e" : "#f7f3eb";
    const QString line = dark ? "#48565d" : "#d4cbbd";
    const QString text = dark ? "#f2efe6" : "#202c31";
    const QString selected = dark ? "#315153" : "#d6ece4";
    const QString soft = dark ? "#b7c3c5" : "#5c676b";
    const QString primary = dark ? "#f4ae7a" : "#a84125";
    const QString primaryInk = dark ? "#1f2628" : "#ffffff";
    accent = QColor(dark ? "#91d1bb" : "#246655");
    ink = QColor(text);

    const QString theme = QString(
        "QWidget#ListPage,QWidget#ChatPage {background:%1;color:%2;}"
        "QLabel {color:%2;}"
        "QLabel#Heading {font-size:30px;font-weight:bold;padding-left:3px;}"
        "QLabel#ChatTitle {font-size:18px;font-weight:bold;padding-left:7px;}"
        "QLabel#Empty {background:%3;border:1px solid %4;border-radius:7px;color:%8;font-size:19px;}"
        "QLabel#Notice {color:%8;font-size:15px;padding-left:4px;}"
        "QPushButton {min-height:39px;min-width:72px;border:1px solid %4;border-radius:6px;"
          "padding:0 13px;background:%3;color:%2;font-size:17px;}"
        "QPushButton:pressed,QPushButton:focus {border-color:%9;background:%6;}"
        "QPushButton:disabled {color:%8;background:%5;}"
        "QPushButton#Primary {background:%7;color:%10;border-color:%7;font-weight:bold;}"
        "QPushButton#Primary:pressed,QPushButton#Primary:focus {border:2px solid %9;}"
        "QPushButton#Input {min-height:28px;font-size:14px;padding:0 6px;}"
        "QPlainTextEdit,QListWidget {color:%2;background:%3;alternate-background-color:%5;"
          "border:1px solid %4;border-radius:6px;selection-background-color:%6;selection-color:%2;}"
        "QListWidget::item {color:%2;background:%3;border-bottom:1px solid %4;padding:6px 12px;}"
        "QListWidget::item:alternate {background:%5;}"
        "QListWidget::item:selected {color:%2;background:%6;}"
        "QPlainTextEdit#Editor:focus,QPlainTextEdit#Transcript:focus {border-color:%9;}"
        "QScrollBar:vertical {width:16px;background:%5;margin:0;}"
        "QScrollBar::handle:vertical {min-height:30px;background:%9;border-radius:4px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0px;}"
    ).arg(base, text, panel, line, alternate, selected, primary, soft, accent.name()).arg(primaryInk);
    listPage->setStyleSheet(theme);
    chatPage->setStyleSheet(theme);
}

void ChatWindow::applyFont()
{
    const int sizes[] = { 17, 20, 24 };
    QFont reading = font();
    reading.setPixelSize(sizes[fontChoice]);
    chatList->setFont(reading);
    transcript->setFont(reading);
    for (int i = 0; i < chatList->count(); ++i)
        chatList->item(i)->setSizeHint(QSize(0, 3 * sizes[fontChoice] + 8));
}

void ChatWindow::readPreferences()
{
    const QByteArray bytes = readSmallFile(dataDirectory().filePath("preferences"), 64);
    QRegExp format("1 ([0-2]) ([01]) ([0-2]) ([0-2])");
    if (!format.exactMatch(QString::fromLatin1(bytes.trimmed())))
        return;
    fontChoice = format.cap(1).toInt();
    themeChoice = format.cap(2).toInt();
    lengthChoice = format.cap(3).toInt();
    inputChoice = format.cap(4).toInt();
}

void ChatWindow::savePreferences()
{
    const QByteArray bytes = QByteArray("1 ") + QByteArray::number(fontChoice) + ' '
            + QByteArray::number(themeChoice) + ' ' + QByteArray::number(lengthChoice)
            + ' ' + QByteArray::number(inputChoice) + '\n';
    if (!writePrivateFile(dataDirectory().filePath("preferences"), bytes))
        QMessageBox::warning(this, "Preferences", "Could not save preferences. Changes apply to this session.");
}

void ChatWindow::setNotice(const QString &message, bool warning)
{
    notice->setStyleSheet(warning ? (themeChoice ? "color:#ffc19e" : "color:#923920") : "");
    notice->setText(message);
}

void ChatWindow::refreshChats()
{
    entries.clear();
    QDir dir = dataDirectory();
    const QFileInfoList files = dir.entryInfoList(QStringList() << "*.chat", QDir::Files);
    QMap<QString, Chat> remaining = pending;
    foreach (const QFileInfo &file, files) {
        Entry entry;
        entry.path = file.fileName();
        entry.unsaved = remaining.contains(file.completeBaseName());
        entry.invalid = false;
        if (entry.unsaved)
            entry.chat = remaining.take(file.completeBaseName());
        else if (!loadChat(file.absoluteFilePath(), entry.chat)) {
            entry.invalid = true;
            entry.chat.modified = file.lastModified().toMSecsSinceEpoch();
        }
        entries << entry;
    }
    foreach (const Chat &chat, remaining) {
        Entry entry;
        entry.path = chat.id + ".chat";
        entry.chat = chat;
        entry.invalid = false;
        entry.unsaved = true;
        entries << entry;
    }
    qSort(entries.begin(), entries.end(), newestFirst);
    chatList->clear();
    for (int i = 0; i < entries.size(); ++i) {
        const Entry &entry = entries.at(i);
        const QString date = QDateTime::fromMSecsSinceEpoch(entry.chat.modified).toString("dd MMM yyyy  HH:mm");
        QString text = entry.invalid ? "Unreadable chat\n" + date + "  |  " + entry.path
                : entry.chat.title() + (entry.unsaved ? "  [Unsaved]" : "") + "\n"
                    + date + "  |  " + QString::number(entry.chat.turns.size())
                    + (entry.chat.turns.size() == 1 ? " reply" : " replies");
        if (!entry.invalid && !entry.chat.draft.trimmed().isEmpty())
            text += "  |  Draft";
        new QListWidgetItem(text, chatList);
    }
    applyFont();
    if (!entries.isEmpty())
        chatList->setCurrentRow(0);
    emptyList->setVisible(entries.isEmpty());
    chatList->setVisible(!entries.isEmpty());
    openButton->setEnabled(!entries.isEmpty());
}

void ChatWindow::syncDraft()
{
    const QString text = editor->toPlainText();
    if (current.draft != text) {
        current.draft = text;
        current.modified = QDateTime::currentMSecsSinceEpoch();
    }
}

bool ChatWindow::saveCurrent(bool force)
{
    syncDraft();
    if (!force && current.turns.isEmpty() && current.draft.isEmpty() && current.modified == 0)
        return true;
    if (current.modified == 0)
        current.modified = QDateTime::currentMSecsSinceEpoch();
    if (saveChat(current)) {
        pending.remove(current.id);
        recordStage("chat-saved");
        updateTitle();
        return true;
    }
    pending.insert(current.id, current);
    recordStage("save-failed");
    updateTitle();
    setNotice("Unsaved. Check available storage and try Save chat.", true);
    return false;
}

void ChatWindow::saveNow()
{
    if (!busy && saveCurrent(true))
        setNotice("Chat saved.");
}

void ChatWindow::draftChanged()
{
    if (loading)
        return;
    const QString text = editor->toPlainText();
    if (text.size() > DraftLimit) {
        const int position = editor->textCursor().position();
        loading = true;
        editor->setPlainText(shortened(text, DraftLimit));
        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(qMin(position, editor->toPlainText().size()));
        editor->setTextCursor(cursor);
        loading = false;
        setNotice("Draft limit reached (2,048 characters).", true);
    }
    updateTitle();
}

void ChatWindow::showChats()
{
    if (busy || pages->currentWidget() == listPage)
        return;
    saveCurrent();
    restoreInput();
    refreshChats();
    pages->setCurrentWidget(listPage);
    if (chatList->isVisible())
        chatList->setFocus();
    recordStage("chat-list");
}

void ChatWindow::newChat()
{
    if (busy)
        return;
    if (pages->currentWidget() == chatPage)
        saveCurrent();
    enterChat(Chat());
}

void ChatWindow::openSelected()
{
    const int row = chatList->currentRow();
    if (row < 0 || busy)
        return;
    if (entries.at(row).invalid) {
        QMessageBox::warning(this, "Unreadable chat", "This saved chat is damaged or cannot be read.");
        return;
    }
    enterChat(entries.at(row).chat);
}

void ChatWindow::enterChat(const Chat &chat)
{
    current = chat;
    loading = true;
    editor->setPlainText(chat.draft);
    editor->moveCursor(QTextCursor::End);
    loading = false;
    setNotice(pending.contains(current.id) ? "Unsaved. Use Save chat to try again." : "Ctrl+Enter to send.",
              pending.contains(current.id));
    updateTitle();
    renderChat(true);
    pages->setCurrentWidget(chatPage);
    editor->setFocus();
    refreshInput();
    recordStage("chat-open");
}

void ChatWindow::updateTitle()
{
    Chat titled = current;
    if (titled.turns.isEmpty())
        titled.draft = editor->toPlainText();
    QString text = titled.title();
    if (pending.contains(current.id))
        text = "[Unsaved] " + text;
    chatTitle->setText(chatTitle->fontMetrics().elidedText(text, Qt::ElideRight, chatTitle->width()));
}

void ChatWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateTitle();
}

void ChatWindow::label(QTextCursor &cursor, const QString &text, const QColor &color)
{
    QTextCharFormat format;
    format.setForeground(color);
    format.setFontWeight(QFont::Bold);
    cursor.insertText(text, format);
    cursor.insertBlock();
}

void ChatWindow::body(QTextCursor &cursor, const QString &text)
{
    QTextCharFormat format;
    format.setForeground(ink);
    cursor.insertText(text, format);
}

void ChatWindow::insertTurn(QTextCursor &cursor, const Turn &turn)
{
    label(cursor, "You", ink);
    body(cursor, turn.question);
    cursor.insertBlock();
    cursor.insertBlock();
    label(cursor, "Assistant", accent);
    body(cursor, turn.answer);
    if (turn.truncated) {
        cursor.insertBlock();
        body(cursor, "[Answer reached its output limit.]");
    }
}

void ChatWindow::renderChat(bool bottom)
{
    QScrollBar *bar = transcript->verticalScrollBar();
    const int position = bar->value();
    transcript->clear();
    QTextCursor cursor(transcript->document());
    for (int i = 0; i < current.turns.size(); ++i) {
        if (i) {
            cursor.insertBlock();
            cursor.insertBlock();
        }
        insertTurn(cursor, current.turns.at(i));
    }
    bar->setValue(bottom ? bar->maximum() : position);
}

QByteArray ChatWindow::apiKey() const
{
    const QByteArray key = readSmallFile(dataDirectory().filePath("api-key"), 520).trimmed();
    return validKey(key) ? key : QByteArray();
}

bool ChatWindow::enterKey()
{
    for (;;) {
        bool accepted = false;
        const QString text = QInputDialog::getText(this, "Z.AI API key",
                "Enter your personal Z.AI Coding Plan API key", QLineEdit::Password, QString(), &accepted);
        if (!accepted)
            return false;
        const QByteArray key = text.trimmed().toUtf8();
        if (!validKey(key)) {
            QMessageBox::warning(this, "Z.AI API key", "Enter a valid key without spaces.");
            continue;
        }
        if (!writePrivateFile(dataDirectory().filePath("api-key"), key + '\n')) {
            QMessageBox::warning(this, "Z.AI API key", "Could not save the key. Check available storage.");
            return false;
        }
        return true;
    }
}

void ChatWindow::requestSetupKey()
{
    if (apiKey().isEmpty())
        enterKey();
}

void ChatWindow::chooseKey()
{
    if (!busy && enterKey() && pages->currentWidget() == chatPage)
        setNotice("API key saved.");
}

void ChatWindow::setBusy(bool active)
{
    busy = active;
    // Let Hildon release the editor while its input context is still enabled.
    if (active)
        transcript->setFocus();
    editor->setReadOnly(active);
    // Qt 4.7 on Maemo leaves input methods disabled after clearing read-only.
    editor->setAttribute(Qt::WA_InputMethodEnabled, !active);
    backButton->setEnabled(!active);
    inputButton->setEnabled(!active);
    sendButton->setText(active ? "Cancel" : "Send");
    if (!active)
        editor->setFocus();
    refreshInput();
}

void ChatWindow::sendOrCancel()
{
    if (busy) {
        completion.cancel();
        return;
    }
    if (pages->currentWidget() != chatPage)
        return;

    syncDraft();
    const QString question = current.draft.trimmed();
    if (question.isEmpty())
        return;
    if (current.turns.size() >= PairLimit
            || current.historySize() + question.size() + AnswerLimit > HistoryLimit) {
        setNotice("Chat history limit reached. Start a new chat to continue.", true);
        return;
    }
    QByteArray key = apiKey();
    if (key.isEmpty()) {
        if (!enterKey())
            return;
        key = apiKey();
    }
    if (!saveCurrent())
        return;

    preview.clear();
    displayed = 0;
    setBusy(true);
    setNotice("Thinking…");
    QTextCursor cursor = QTextCursor(transcript->document());
    cursor.movePosition(QTextCursor::End);
    if (!current.turns.isEmpty()) {
        cursor.insertBlock();
        cursor.insertBlock();
    }
    Turn turn = { question, QString(), false };
    insertTurn(cursor, turn);
    transcript->verticalScrollBar()->setValue(transcript->verticalScrollBar()->maximum());
    if (!completion.start(key, completionPayload(current, question, lengthChoice)))
        requestFailed("Unable to start the request.");
}

void ChatWindow::previewReady(const QString &answer)
{
    if (preview.isEmpty())
        setNotice("Receiving…");
    preview = answer;
    if (!redraw.isActive())
        redraw.start();
}

void ChatWindow::paintPreview()
{
    if (displayed >= preview.size())
        return;

    QScrollBar *bar = transcript->verticalScrollBar();
    const int position = bar->value();
    const bool follow = position >= bar->maximum() - 1;
    QTextCursor cursor(transcript->document());
    cursor.movePosition(QTextCursor::End);
    body(cursor, preview.mid(displayed));
    displayed = preview.size();
    bar->setValue(follow ? bar->maximum() : position);
}

void ChatWindow::requestSucceeded(const QString &answer, bool truncated)
{
    redraw.stop();
    preview = answer;
    paintPreview();
    if (truncated) {
        QScrollBar *bar = transcript->verticalScrollBar();
        const bool follow = bar->value() >= bar->maximum() - 1;
        QTextCursor cursor(transcript->document());
        cursor.movePosition(QTextCursor::End);
        cursor.insertBlock();
        body(cursor, "[Answer reached its output limit.]");
        if (follow)
            bar->setValue(bar->maximum());
    }
    Turn turn = { current.draft.trimmed(), answer, truncated };
    current.turns << turn;
    editor->clear();
    setBusy(false);
    if (saveCurrent())
        setNotice(truncated ? "Answer reached its output limit." : "Ctrl+Enter to send.");
}

void ChatWindow::requestFailed(const QString &problem)
{
    redraw.stop();
    const QScrollBar *bar = transcript->verticalScrollBar();
    renderChat(bar->value() >= bar->maximum() - 1);
    setBusy(false);
    setNotice(problem, true);
}

QMenu *ChatWindow::choices(QMenu *menu, const QString &title, const QStringList &values,
                           int selected, const char *slot)
{
    QMenu *groupMenu = menu->addMenu(title);
    QActionGroup *group = new QActionGroup(groupMenu);
    for (int i = 0; i < values.size(); ++i) {
        QAction *action = groupMenu->addAction(values.at(i));
        group->addAction(action);
        action->setCheckable(true);
        action->setChecked(i == selected);
        action->setData(i);
    }
    connect(group, SIGNAL(triggered(QAction*)), this, slot);
    return groupMenu;
}

void ChatWindow::addSettings(QMenu &menu)
{
    choices(&menu, "Reading font", QStringList() << "Small" << "Medium" << "Large",
            fontChoice, SLOT(changeFont(QAction*)));
    choices(&menu, "Theme", QStringList() << "Light" << "Dark",
            themeChoice, SLOT(changeTheme(QAction*)));
    choices(&menu, "Answer length", QStringList() << "Short" << "Normal" << "Detailed",
            lengthChoice, SLOT(changeLength(QAction*)));
    choices(&menu, "Input language", QStringList() << Languages[0] << Languages[1] << Languages[2],
            inputChoice, SLOT(changeInput(QAction*)));
    menu.addAction("API key…", this, SLOT(chooseKey()));
}

void ChatWindow::listMenu()
{
    QMenu menu(this);
    menu.addAction("New chat", this, SLOT(newChat()));
    QAction *exportAction = menu.addAction("Export selected chat…", this, SLOT(exportSelected()));
    const int row = chatList->currentRow();
    exportAction->setEnabled(row >= 0 && !entries.at(row).invalid
                             && !entries.at(row).chat.turns.isEmpty());
    menu.addSeparator();
    addSettings(menu);
    menu.addSeparator();
    menu.addAction("Help", this, SLOT(showHelp()));
    menu.addAction("Close", this, SLOT(close()));
    menu.exec(listOptions->mapToGlobal(QPoint(0, listOptions->height())));
}

void ChatWindow::chatMenu()
{
    QMenu menu(this);
    if (busy) {
        menu.addAction("Cancel request", this, SLOT(sendOrCancel()));
        menu.addAction("Help", this, SLOT(showHelp()));
    } else {
        menu.addAction("New chat", this, SLOT(newChat()));
        menu.addAction("Save chat", this, SLOT(saveNow()));
        menu.addAction("Export TXT…", this, SLOT(exportCurrent()))->setEnabled(!current.turns.isEmpty());
        menu.addSeparator();
        addSettings(menu);
        menu.addSeparator();
        menu.addAction("Help", this, SLOT(showHelp()));
        menu.addAction("Close", this, SLOT(close()));
    }
    menu.exec(chatOptions->mapToGlobal(QPoint(0, chatOptions->height())));
}

void ChatWindow::inputMenu()
{
    QMenu menu(this);
    QMenu *language = choices(&menu, "Input language",
            QStringList() << Languages[0] << Languages[1] << Languages[2],
            inputChoice, SLOT(changeInput(QAction*)));
    language->exec(inputButton->mapToGlobal(QPoint(0, 0)));
    editor->setFocus();
}

void ChatWindow::showHelp()
{
    QMessageBox::information(this, QString::fromLatin1(AppName) + " help",
        "Start a New chat or select a saved chat and tap Open.\n\n"
        "Tap the editor to write. Send with the button or Ctrl+Enter. "
        "Tap the conversation, then use the arrow keys, Page Up / Page Down or the scrollbar to read. "
        "You can also use Esc to switch between editing and reading.\n\n"
        "Cancel keeps the draft. Menu contains Save chat, Export TXT, reading preferences "
        "and the Z.AI Coding Plan key. Input language uses languages configured in Maemo "
        "Text input settings. The model replies in the language of your question.");
}

void ChatWindow::changeFont(QAction *action)
{
    const int position = transcript->verticalScrollBar()->value();
    const int oldMaximum = transcript->verticalScrollBar()->maximum();
    fontChoice = action->data().toInt();
    applyFont();
    QScrollBar *bar = transcript->verticalScrollBar();
    bar->setValue(oldMaximum ? qRound(double(position) / oldMaximum * bar->maximum()) : position);
    updateTitle();
    savePreferences();
}

void ChatWindow::changeTheme(QAction *action)
{
    themeChoice = action->data().toInt();
    applyTheme();
    renderChat(false);
    savePreferences();
}

void ChatWindow::changeLength(QAction *action)
{
    lengthChoice = action->data().toInt();
    savePreferences();
}

void ChatWindow::changeInput(QAction *action)
{
    restoreInput();
    inputChoice = action->data().toInt();
    savePreferences();
    if (pages->currentWidget() == chatPage)
        editor->setFocus();
    refreshInput();
}

void ChatWindow::refreshInput()
{
    inputButton->setText(Languages[inputChoice]);
    if (!inputChoice || !editor->hasFocus() || busy) {
        restoreInput();
        return;
    }
    if (!appliedInput.isEmpty())
        return;
    const QString desired = inputChoice == 1 ? "en" : "ru";
    const QString path = QString::fromLatin1(InputPath);
    const QString currentPath = path + "current";
    const QByteArray prior = inputSetting(QStringList() << "--get" << currentPath);
    for (int i = 0; i < 2; ++i) {
        const QByteArray slot = QByteArray::number(i);
        const QString locale = QString::fromLatin1(inputSetting(QStringList() << "--get"
                << (path + "language-" + QString::number(i)))).toLower();
        if (locale != desired && !locale.startsWith(desired + "_") && !locale.startsWith(desired + "-"))
            continue;
        if (slot == prior)
            return;
        if (prior == "0" || prior == "1") {
            bool ok = false;
            inputSetting(QStringList() << "--set" << currentPath << "--type" << "int"
                         << QString::fromLatin1(slot), &ok);
            if (ok) {
                appliedInput = slot;
                originalInput = prior;
                return;
            }
        }
    }
    inputButton->setText(QString(Languages[inputChoice]) + " *");
    setNotice("Configure this language in Maemo Text input to activate it.", true);
}

void ChatWindow::restoreInput()
{
    if (appliedInput.isEmpty())
        return;
    const QString key = QString::fromLatin1(InputPath) + "current";
    if (inputSetting(QStringList() << "--get" << key) == appliedInput) {
        inputSetting(QStringList() << "--set" << key << "--type" << "int"
                     << QString::fromLatin1(originalInput));
    }
    originalInput.clear();
    appliedInput.clear();
}

bool ChatWindow::eventFilter(QObject *object, QEvent *event)
{
    if (object == transcript->viewport() && event->type() == QEvent::MouseButtonPress)
        transcript->setFocus(Qt::MouseFocusReason);
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent *key = static_cast<QKeyEvent *>(event);
        if (object == transcript && key->modifiers() == Qt::NoModifier) {
            const QAbstractSlider::SliderAction action = transcriptScrollAction(*key);
            if (action != QAbstractSlider::SliderNoAction) {
                transcript->verticalScrollBar()->triggerAction(action);
                return true;
            }
        }
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
                && (key->modifiers() & Qt::ControlModifier)) {
            if (!busy)
                sendOrCancel();
            return true;
        }
        if (key->key() == Qt::Key_Escape) {
            if (object == editor)
                transcript->setFocus();
            else if (!busy)
                editor->setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}

void ChatWindow::exportSelected()
{
    const int row = chatList->currentRow();
    if (row >= 0 && !entries.at(row).invalid)
        exportToStorage(entries.at(row).chat);
}

void ChatWindow::exportCurrent()
{
    if (!busy)
        exportToStorage(current);
}

void ChatWindow::exportToStorage(const Chat &chat)
{
    if (chat.turns.isEmpty())
        return;
    QString location = QDir::home().filePath("MyDocs/.documents");
    if (!QDir(location).exists())
        location = QDir::home().filePath("MyDocs");
    if (!QDir(location).exists())
        location = QDir::homePath();

    const QString card = "/media/mmc1";
    if (QDir(card).exists()) {
        bool accepted = false;
        const QString medium = QInputDialog::getItem(this, "Export TXT", "Storage",
                QStringList() << "Internal storage" << "Memory card", 0, false, &accepted);
        if (!accepted)
            return;
        if (medium == "Memory card") {
            const QByteArray mounts = readSmallFile("/proc/mounts", 65536);
            if (!mounts.contains(" /media/mmc1 ")) {
                QMessageBox::warning(this, "Export TXT", "Insert a mounted memory card and try again.");
                return;
            }
            location = card;
        }
    }
    const QString path = exportChat(chat, location);
    if (path.isEmpty()) {
        QMessageBox::warning(this, "Export TXT", "Could not write the export. Check the selected storage.");
    } else {
        QMessageBox message(QMessageBox::Information, "Export TXT", path, QMessageBox::Ok, this);
        message.setTextFormat(Qt::PlainText);
        message.exec();
    }
}

void ChatWindow::closeEvent(QCloseEvent *event)
{
    if (busy) {
        setNotice("Cancel the request before closing.");
        event->ignore();
        return;
    }
    if (pages->currentWidget() == chatPage)
        saveCurrent();
    const QList<Chat> latest = pending.values();
    foreach (const Chat &chat, latest) {
        if (saveChat(chat))
            pending.remove(chat.id);
    }
    if (!pending.isEmpty() && QMessageBox::warning(this, "Unsaved chats",
            "Storage could not save one or more chats. Close and lose these changes?",
            QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Close) {
        event->ignore();
        return;
    }
    restoreInput();
    recordStage("closed");
    event->accept();
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    app.setApplicationName(AppName);
    const QByteArray lockPath = QFile::encodeName(dataDirectory().filePath("instance.lock"));
    const int lock = ::open(lockPath.constData(), O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
    if (lock >= 0) {
        if (::flock(lock, LOCK_EX | LOCK_NB) != 0) {
            QMessageBox::information(0, AppName, QString::fromLatin1(AppName) + " is already open.");
            ::close(lock);
            return 1;
        }
        ::fcntl(lock, F_SETFD, FD_CLOEXEC);
    }

    ChatWindow window;
    window.resize(800, 480);
    window.showMaximized();
    const int status = app.exec();
    if (lock >= 0)
        ::close(lock);
    return status;
}

#include "main.moc"
