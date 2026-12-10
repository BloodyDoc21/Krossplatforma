#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QGridLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QStandardPaths>
#include <QSysInfo>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>
#include <memory>

#if defined(Q_OS_LINUX) && defined(USE_DBUS_NOTIFICATIONS)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

const auto iconPath=QStringLiteral(":/icons/app.svg");
QString platform(){
#if defined(Q_OS_WIN)
    return QStringLiteral("Windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macOS");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("Linux");
#elif defined(Q_OS_UNIX)
    return QStringLiteral("Unix");
#else
    return QStringLiteral("Неизвестная платформа");
#endif
}
QString runtime(){
    return QStringLiteral("%1 · ядро %2 %3 · %4 · Qt %5").arg(QSysInfo::prettyProductName(),QSysInfo::kernelType(),QSysInfo::kernelVersion(),QSysInfo::currentCpuArchitecture(),QString::fromLatin1(qVersion()));
}
QString paths(){
    const auto sample=QDir(QStringLiteral("папка")).filePath(QStringLiteral("подпапка/файл.txt"));
    const auto native=QDir::toNativeSeparators(sample);
    const auto place=[](QStandardPaths::StandardLocation where){return QDir::toNativeSeparators(QStandardPaths::writableLocation(where));};
    return QStringList{QStringLiteral("Разделитель каталога: %1").arg(QDir::separator()),
        QStringLiteral("Путь в виде системы: %1").arg(native),QStringLiteral("Универсальный путь: %1").arg(QDir::fromNativeSeparators(native)),
        QStringLiteral("Данные приложения: %1").arg(place(QStandardPaths::AppDataLocation)),
        QStringLiteral("Конфигурация: %1").arg(place(QStandardPaths::AppConfigLocation)),
        QStringLiteral("Временные файлы: %1").arg(place(QStandardPaths::TempLocation)),
        QStringLiteral("Документы: %1").arg(place(QStandardPaths::DocumentsLocation))}.join(u'\n');
}
QString encodings(){
    const auto sample=QStringLiteral("Проверка кодировки: ёж, номер 5");
    const auto utf8=sample.toUtf8(),local=sample.toLocal8Bit();
    return QStringList{QStringLiteral("Исходная строка: %1").arg(sample),QStringLiteral("Размер в UTF-8: %1 байт").arg(utf8.size()),
      QStringLiteral("Размер в локальной кодировке: %1 байт").arg(local.size()),
      QStringLiteral("Чтение UTF-8: %1").arg(QString::fromUtf8(utf8)),
      QStringLiteral("Чтение локальной кодировки: %1").arg(QString::fromLocal8Bit(local)),
      QStringLiteral("Локаль: %1").arg(QLocale::system().name())}.join(u'\n');
}
QKeySequence toggleKey(){return QKeySequence(QKeyCombination(Qt::ControlModifier,Qt::Key_T));}
QString hotkeys(){
    const auto native=[](const QKeySequence &key) {return key.toString(QKeySequence::NativeText);};
    return QStringLiteral("Сохранить: %1 · Трей: %2 · Справка: %3").arg(native(QKeySequence(QKeySequence::Save)),native(toggleKey()),native(QKeySequence(Qt::Key_F1)));
}
class Services final:public QObject {
public:
    using QObject::QObject;
    std::function<void(const QString&)> log=[](const QString &s){qInfo().noquote()<<s;};
    std::function<void()> show=[]{};std::function<void()> quit=[]{};
    bool available()const{return tray && QSystemTrayIcon::isSystemTrayAvailable();}
    void initTray(QWidget *owner){
        if(!QSystemTrayIcon::isSystemTrayAvailable()){log(QStringLiteral("Трей недоступен в текущей сессии."));return;}
        tray=new QSystemTrayIcon(QIcon(iconPath),this);
        menu=std::make_unique<QMenu>();
        auto *open=menu->addAction(QStringLiteral("Показать окно"));
        auto *probe=menu->addAction(QStringLiteral("Проверочное уведомление"));
        auto *exit=menu->addAction(QStringLiteral("Выход"));
        connect(open,&QAction::triggered,owner,[this]{show();});
        connect(probe,&QAction::triggered,owner,[this]{notify(QStringLiteral("PlatformDemo"),QStringLiteral("Проверочное уведомление"));});
        connect(exit,&QAction::triggered,owner,[this]{quit();});
        connect(tray,&QSystemTrayIcon::activated,owner,[this](QSystemTrayIcon::ActivationReason why){if(why==QSystemTrayIcon::Trigger||why==QSystemTrayIcon::DoubleClick)show();});
        tray->setContextMenu(menu.get());tray->show();log(QStringLiteral("Системный трей инициализирован."));
    }
    void notify(const QString &title,const QString &text){
#if defined(Q_OS_WIN)
        if(available()&&QSystemTrayIcon::supportsMessages()){
            tray->showMessage(title,text,tray->icon(),5000);log(QStringLiteral("Запрошено уведомление в системном трее."));return;
        }
        fallback(title,text,QStringLiteral("Windows: трей или уведомления недоступны."));
#elif defined(Q_OS_LINUX) && defined(USE_DBUS_NOTIFICATIONS)
        auto bus=QDBusConnection::sessionBus();
        if(!bus.isConnected()){fallback(title,text,QStringLiteral("Linux: D-Bus сессии недоступна."));return;}
        QDBusMessage call=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"),
          QStringLiteral("/org/freedesktop/Notifications"),QStringLiteral("org.freedesktop.Notifications"),QStringLiteral("Notify"));
        call<<QStringLiteral("PlatformDemo")<<uint(0)<<QString()<<title<<text<<QStringList()<<QVariantMap()<<int(5000);
        auto *watcher=new QDBusPendingCallWatcher(bus.asyncCall(call,1500),this);
        connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,title,text](QDBusPendingCallWatcher *done){
            QDBusPendingReply<uint> reply=*done;
            if(reply.isError())fallback(title,text,QStringLiteral("Linux: служба уведомлений недоступна (%1).").arg(reply.error().name()));
            else log(QStringLiteral("D-Bus приняла уведомление (ID %1).").arg(reply.value()));
            done->deleteLater();
        });
#else
        if(available()&&QSystemTrayIcon::supportsMessages()){tray->showMessage(title,text,tray->icon(),5000);log(QStringLiteral("Запрошено уведомление в системном трее."));return;}
        fallback(title,text,QStringLiteral("Для этой сборки нет системного способа уведомления."));
#endif
    }
    ~Services() override{if(tray){tray->hide();tray->setContextMenu(nullptr);}}
private:
    QSystemTrayIcon *tray=nullptr;
    std::unique_ptr<QMenu> menu;
    void fallback(const QString &title,const QString &text,const QString &reason) {log(QStringLiteral("%1 Запасной вывод: %2 — %3").arg(reason,title,text));}
};
class Window final : public QWidget{
public:
    explicit Window(const QString &dataDir):dir(dataDir){
        resize(820,680);setWindowTitle(QStringLiteral("PlatformDemo: функции Qt на разных ОС"));
        auto *root=new QVBoxLayout(this);root->setContentsMargins(17,14,17,14);
        auto *title=new QLabel(QStringLiteral("PlatformDemo"),this);QFont bold=title->font();bold.setBold(true);bold.setPointSize(bold.pointSize()+7);title->setFont(bold);root->addWidget(title);
        card=new QLabel(QStringLiteral("Платформа сборки: %1\n%2\n%3").arg(platform(),runtime(),hotkeys()),this);card->setWordWrap(true);
        card->setStyleSheet(QStringLiteral("QLabel {background:#e8f3f5;padding:10px;color:#0c3640}"));root->addWidget(card);
        auto *tools=new QGridLayout;int col=0;
        auto button=[&](const QString &label,auto fn){auto *b=new QPushButton(label,this);tools->addWidget(b,0,col++);connect(b,&QPushButton::clicked,this,fn);};
        button(QStringLiteral("Пути"),[this]{showPaths();});button(QStringLiteral("Кодировки"),[this]{showEncodings();});
        button(QStringLiteral("Уведомление"),[this]{notify();});button(QStringLiteral("Скрыть в трей"),[this]{hideToTray();});
        button(QStringLiteral("Клавиши"),[this]{help();});button(QStringLiteral("Сохранить"),[this]{save();});
        root->addLayout(tools);
        trayOnClose=new QCheckBox(QStringLiteral("Сворачивать в трей при закрытии, если он доступен"),this);trayOnClose->setChecked(true);root->addWidget(trayOnClose);
        reportField=new QPlainTextEdit(this);reportField->setReadOnly(true);root->addWidget(reportField,1);
        services.log=[this](const QString &s){report(s);};services.show=[this]{restore();};services.quit=[this]{forceQuit=true;close();};
        auto shortcut=[&](const QKeySequence& k,auto fn){if(k.isEmpty())return;auto *s=new QShortcut(k,this);connect(s,&QShortcut::activated,this,fn);};
        shortcut(QKeySequence(QKeySequence::Save),[this]{save();});shortcut(toggleKey(),[this]{if(isVisible())hideToTray();else restore();});
        shortcut(QKeySequence(Qt::Key_F1),[this]{help();});shortcut(QKeySequence(QKeySequence::Quit),[this]{forceQuit=true;close();});
        report(QStringLiteral("Приложение готово."));
        services.initTray(this);
    }
    void showPaths(){report(QStringLiteral("\nПУТИ И РАЗДЕЛИТЕЛИ\n")+paths());}
    void showEncodings(){report(QStringLiteral("\nКОДИРОВКИ\n")+encodings());}
    void notify(){services.notify(QStringLiteral("PlatformDemo"),QStringLiteral("Проверочное уведомление: %1").arg(platform()));}
    bool hideToTray(){
        if(!services.available()){report(QStringLiteral("Сворачивание отменено: в текущей сессии нет трея."));return false;}
        report(QStringLiteral("Окно скрыто. Для восстановления выберите «Показать окно» в меню трея."));hide();return true;
    }
    bool save(){
        if(!QDir().mkpath(dir)){report(QStringLiteral("ОТКАЗ: не создан каталог данных."));return false;}
        const QString path=QDir(dir).filePath(QStringLiteral("platform_report.txt"));
        QSaveFile file(path);if(!file.open(QIODevice::WriteOnly)){report(QStringLiteral("ОТКАЗ: %1").arg(file.errorString()));return false;}
        const auto text=(card->text()+QStringLiteral("\n\n")+reportField->toPlainText()+u'\n').toUtf8();
        if(file.write(text)!=text.size()||!file.commit()){report(QStringLiteral("ОТКАЗ записи: %1").arg(file.errorString()));return false;}
        report(QStringLiteral("UTF-8 отчёт сохранён."));return true;
    }
    QString allText()const{return reportField->toPlainText();}
private:
    QString dir;
    Services services;
    QLabel *card=nullptr;QCheckBox *trayOnClose=nullptr;QPlainTextEdit *reportField=nullptr;
    bool forceQuit=false;
    void restore(){show();raise();activateWindow();report(QStringLiteral("Окно восстановлено."));}
    void report(const QString &s){
        reportField->appendPlainText(s);qInfo().noquote()<<s;
        if(!QDir().mkpath(dir))return;
        QFile file(QDir(dir).filePath(QStringLiteral("platform.log")));
        if(file.open(QIODevice::WriteOnly|QIODevice::Append))file.write((QDateTime::currentDateTime().toString(Qt::ISODate)+u' '+s+u'\n').toUtf8());
    }
    void help(){
        QFile f(QStringLiteral(":/text/hotkeys.txt"));
        const QString t=f.open(QIODevice::ReadOnly)?QString::fromUtf8(f.readAll()):QStringLiteral("Нет встроенного текста.");
        QMessageBox dlg(QMessageBox::Information,QStringLiteral("Справка по клавишам"),t+u'\n'+hotkeys(),QMessageBox::Ok,this);dlg.setTextFormat(Qt::PlainText);dlg.exec();
    }
    void closeEvent(QCloseEvent *e)override{
        if(!forceQuit&&trayOnClose->isChecked()&&services.available()){hideToTray();e->ignore();return;}e->accept();
    }
};
int main(int argc,char **argv){
    QApplication app(argc,argv);app.setOrganizationName(QStringLiteral("QtLabPhoneBook"));app.setApplicationName(QStringLiteral("PlatformDemo"));app.setWindowIcon(QIcon(iconPath));
    const auto args=app.arguments();const bool test=args.contains(QStringLiteral("--self-test"));
    QTemporaryDir tmp;
    Window w(test?tmp.path():QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    if(test){
        if(!tmp.isValid())return 2;
        w.showPaths();w.showEncodings();w.notify();
        const bool hidden=w.hideToTray();
        const bool save=w.save();
        QFile reportFile(QDir(tmp.path()).filePath(QStringLiteral("platform_report.txt")));
        QFile logFile(QDir(tmp.path()).filePath(QStringLiteral("platform.log")));
        const bool utf8=reportFile.open(QIODevice::ReadOnly)&&QString::fromUtf8(reportFile.readAll()).contains(QStringLiteral("ёж"));
        const bool logs=logFile.open(QIODevice::ReadOnly)&&QString::fromUtf8(logFile.readAll()).contains(QStringLiteral("Запасной вывод"));
        QFile help(QStringLiteral(":/text/hotkeys.txt"));
        const bool res=help.open(QIODevice::ReadOnly)&&QString::fromUtf8(help.readAll()).contains(QStringLiteral("Горячие клавиши"))&&!app.windowIcon().pixmap(32,32).isNull();
        const auto n=args.indexOf(QStringLiteral("--capture"));
        if(n>=0 && n+1<args.size()){w.resize(850,760);w.show();QCoreApplication::processEvents();if(!w.grab().save(args.at(n+1)))return 3;}
        if(save&&utf8&&logs&&res&&!hidden&&w.allText().contains(QStringLiteral("Сворачивание отменено"))){qInfo().noquote()<<"Самопроверка: PASS";return 0;}
        qCritical().noquote()<<"Самопроверка не прошла"<<save<<utf8<<logs<<res<<hidden;return 1;
    }
    w.show();return app.exec();
}
