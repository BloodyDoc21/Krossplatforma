#include "window.h"
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

Window::Window(bool loopback) : localOnly_(loopback) {
    setWindowTitle(tr("Чат по UDP — Лабораторная № 12"));
    resize(920, 660);
    setStyleSheet(QStringLiteral(
        "QWidget{background:#f6f8fa;color:#17233a;}"
        "QLineEdit,QSpinBox,QPlainTextEdit,QListWidget{background:#fff;border:1px solid #c0cddd;border-radius:4px;padding:4px;}"
        "QPushButton{background:#edf3fb;border:1px solid #7d9bbd;border-radius:5px;padding:6px;}"
        "QPushButton:hover{background:#dbe9fb;} QGroupBox{font-weight:bold;margin-top:8px;}"
        "QGroupBox::title{subcontrol-origin:margin;left:8px;}"));
    auto *root = new QVBoxLayout(this);
    auto *title = new QLabel(tr("UDP ЧАТ"), this);
    QFont f = title->font(); f.setPointSize(21); f.setBold(true); title->setFont(f);
    root->addWidget(title);
    root->addWidget(new QLabel(localOnly_ ? tr("Локальный режим · только 127.0.0.1")
                              : tr("Локальная сеть · поиск соседей по UDP"), this));
    auto *top = new QHBoxLayout;
    name_ = new QLineEdit(tr("Участник"), this); name_->setMaxLength(32);
    port_ = new QSpinBox(this); port_->setRange(1024, 65535); port_->setValue(45454);
    bind_ = new QPushButton(tr("Открыть порт"), this);
    search_ = new QPushButton(tr("Поиск соседей"), this);
    search_->setEnabled(!localOnly_);
    top->addWidget(new QLabel(tr("Имя:"), this)); top->addWidget(name_,1);
    top->addWidget(new QLabel(tr("Свой порт:"), this)); top->addWidget(port_);
    top->addWidget(bind_); top->addWidget(search_); root->addLayout(top);
    auto *center = new QHBoxLayout;
    auto box = [this,center](const QString &label, QWidget *widget, int stretch) {
        auto *g = new QGroupBox(label,this); auto *l = new QVBoxLayout(g);
        l->addWidget(widget); center->addWidget(g,stretch);
    };
    peers_ = new QListWidget(this); box(tr("Соседи"),peers_,1);
    auto feed = [this]{
        auto *e = new QPlainTextEdit(this); e->setReadOnly(true); e->setMaximumBlockCount(250);
        return e;
    };
    incoming_ = feed(); outgoing_ = feed(); events_ = feed();
    box(tr("Входящие"),incoming_,2); box(tr("Исходящие"),outgoing_,2);
    root->addLayout(center,1);
    auto *dest = new QHBoxLayout;
    host_ = new QLineEdit(QStringLiteral("127.0.0.1"),this);
    to_ = new QSpinBox(this); to_->setRange(1,65535); to_->setValue(45455);
    ack_ = new QCheckBox(tr("Запрашивать ACK"),this); ack_->setChecked(true);
    dest->addWidget(new QLabel(tr("IPv4 получателя:"),this)); dest->addWidget(host_,1);
    dest->addWidget(new QLabel(tr("Порт:"),this)); dest->addWidget(to_); dest->addWidget(ack_);
    root->addLayout(dest);
    auto *msg = new QHBoxLayout;
    message_ = new QLineEdit(this); message_->setMaxLength(3000); message_->setPlaceholderText(tr("Текст сообщения"));
    send_ = new QPushButton(tr("Отправить"),this);
    msg->addWidget(message_,1); msg->addWidget(send_); root->addLayout(msg);
    root->addWidget(new QLabel(tr("Журнал событий"),this)); events_->setFixedHeight(132); root->addWidget(events_);
    connect(bind_,&QPushButton::clicked,this,[this]{ listen(name_->text(),quint16(port_->value())); });
    connect(search_,&QPushButton::clicked,&chat_,&Chat::discover);
    const auto doSend = [this] {
        QHostAddress address;
        if (!address.setAddress(host_->text().trimmed())) { log(tr("[ADDRESS] Некорректный IPv4-адрес.")); return; }
        if (!chat_.send(address,quint16(to_->value()),message_->text(),ack_->isChecked()).isEmpty()) message_->clear();
    };
    connect(send_,&QPushButton::clicked,this,doSend);
    connect(message_,&QLineEdit::returnPressed,this,doSend);
    connect(&chat_,&Chat::status,this,&Window::log);
    connect(&chat_,&Chat::peersChanged,this,&Window::showPeers);
    connect(peers_,&QListWidget::itemClicked,this,[this](QListWidgetItem *i) {
        const auto peer=chat_.peers().value(i->data(Qt::UserRole).toString());
        if (!peer.port) return;
        host_->setText(peer.address.toString()); to_->setValue(peer.port);
    });
    connect(&chat_,&Chat::sent,this,[this](const QHostAddress &ip,quint16 port,const QString &text,const QString &id,bool ack) {
        plain(outgoing_,tr("→ %1:%2 · %3\n%4").arg(ip.toString()).arg(port).arg(ack ? id.left(8) : tr("без ACK"), text));
    });
    connect(&chat_,&Chat::incoming,this,[this](const QString &name,const QString &text,const QHostAddress &ip,quint16 port) {
        plain(incoming_,tr("← %1 (%2:%3)\n%4").arg(name,ip.toString()).arg(port).arg(text));
    });
    connect(&chat_,&Chat::acknowledged,this,[this](const QString &id){ plain(outgoing_,tr("✓ %1 · получен ACK").arg(id.left(8))); });
    connect(&chat_,&Chat::timedOut,this,[this](const QString &id){ plain(outgoing_,tr("! %1 · подтверждение не получено").arg(id.left(8))); });
}
bool Window::listen(const QString &name, quint16 port) {
    name_->setText(name);
    if (!chat_.start(name,port,localOnly_)) return false;
    port_->setValue(chat_.boundPort());
    return true;
}
void Window::log(const QString &msg){ plain(events_,msg); }
void Window::plain(QPlainTextEdit *edit,const QString &msg){ edit->appendPlainText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")) + QStringLiteral("  ") + msg); }
void Window::showPeers(){
    peers_->clear();
    for(auto i=chat_.peers().cbegin();i!=chat_.peers().cend();++i) {
        auto *item=new QListWidgetItem(tr("%1\n%2:%3").arg(i->name,i->address.toString()).arg(i->port), peers_);
        item->setData(Qt::UserRole,i.key());
    }
}
void Window::demoCapture(const QString &path) {
    auto *remote = new Chat(this);
    if (!remote->start(tr("Борис"),0,true) || !listen(tr("Анна"),0)) { qApp->exit(2); return; }
    to_->setValue(remote->boundPort());
    chat_.send(QHostAddress::LocalHost,remote->boundPort(),tr("Проверка локального чата"),true);
    remote->send(QHostAddress::LocalHost,chat_.boundPort(),tr("Сообщение принято!"),true);
    QTimer::singleShot(650,this,[this,path]{ qApp->exit(grab().save(path) ? 0 : 3); });
}
