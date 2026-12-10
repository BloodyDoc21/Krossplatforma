#pragma once
#include "chat.h"
#include <QWidget>
class QLineEdit;
class QSpinBox;
class QCheckBox;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class Window final : public QWidget {
    Q_OBJECT
public:
    explicit Window(bool loopback = false);
    bool listen(const QString &name, quint16 port);
    void demoCapture(const QString &path);
private:
    void log(const QString &msg);
    void plain(QPlainTextEdit *edit, const QString &msg);
    void showPeers();
    Chat chat_;
    bool localOnly_;
    QLineEdit *name_, *host_, *message_;
    QSpinBox *port_, *to_;
    QCheckBox *ack_;
    QPushButton *bind_, *search_, *send_;
    QListWidget *peers_;
    QPlainTextEdit *incoming_, *outgoing_, *events_;
};
