#include <QApplication>
#include <QCommandLineParser>
#include <QDialog>
#include <QFile>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLibraryInfo>
#include <QNetworkAccessManager>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSslSocket>
#include <QStringDecoder>
#include <QSvgRenderer>
#include <QTextStream>
#include <QVBoxLayout>
#include "ui_aboutdialog.h"

const auto iconPath=QStringLiteral(":/icons/app.svg");
const auto textPath=QStringLiteral(":/text/about.txt");
QString readAbout(bool *ok=nullptr){
    QFile file(textPath);
    if(!file.open(QIODevice::ReadOnly)){if(ok)*ok=false;return {};}
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text=decoder(file.readAll());
    if(ok)*ok=!decoder.hasError()&&!text.isEmpty();
    return text;
}
struct Report {QStringList lines;bool sqlite=false,tls=false,svg=false,text=false;bool all()const{return sqlite&&tls&&svg&&text;}};

Report inspect(){
    Report r;
    r.lines<<QStringLiteral("Qt во время работы: %1").arg(QString::fromLatin1(qVersion()))
      <<QStringLiteral("Qt при сборке: %1").arg(QStringLiteral(QT_VERSION_STR))
      <<QStringLiteral("Путь поиска плагинов: %1").arg(QCoreApplication::libraryPaths().join(QStringLiteral("; ")))
      <<QStringLiteral("Путь плагинов по умолчанию: %1").arg(QLibraryInfo::path(QLibraryInfo::PluginsPath))
      <<QStringLiteral("Каталог приложения: %1").arg(QCoreApplication::applicationDirPath())<<QString();
    r.lines<<QStringLiteral("Драйверы БД: %1").arg(QSqlDatabase::drivers().join(QStringLiteral(", ")));
    const auto connection=QStringLiteral("test-deploy");
    if(QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))){
        {
            auto db=QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),connection);
            db.setDatabaseName(QStringLiteral(":memory:"));
            if(db.open()){
                QSqlQuery q(db);
                if(q.exec(QStringLiteral("CREATE TABLE probe (name TEXT NOT NULL)"))
                    &&q.exec(QStringLiteral("INSERT INTO probe VALUES ('первая'), ('вторая')"))
                    &&q.exec(QStringLiteral("SELECT COUNT(*) FROM probe"))&&q.next()){
                    const int count=q.value(0).toInt();r.sqlite=count==2;r.lines<<QStringLiteral("База открыта, строк в пробной таблице: %1").arg(count);
                } else r.lines<<QStringLiteral("ОТКАЗ запроса SQLite: %1").arg(q.lastError().text());
            }else r.lines<<QStringLiteral("ОТКАЗ открытия SQLite: %1").arg(db.lastError().text());
        }
        QSqlDatabase::removeDatabase(connection);
    }else r.lines<<QStringLiteral("ОТКАЗ: драйвер QSQLITE не найден");
    QNetworkAccessManager nam;
    const auto protocols=nam.supportedSchemes(); r.tls=QSslSocket::supportsSsl()&&protocols.contains(QStringLiteral("https"));
    r.lines<<QString()<<QStringLiteral("Поддержка HTTPS/TLS: %1").arg(r.tls?QStringLiteral("да"):QStringLiteral("нет"))
      <<QStringLiteral("Библиотека TLS: %1").arg(QSslSocket::sslLibraryVersionString())
      <<QStringLiteral("Схемы Qt Network: %1").arg(protocols.join(QStringLiteral(", ")))
      <<QStringLiteral("Проверка TLS локальная: соединение по сети не выполнялось.")<<QString();
    r.svg=QSvgRenderer(iconPath).isValid()&&!QIcon(iconPath).pixmap(48,48).isNull();
    const auto about=readAbout(&r.text);
    r.lines<<QStringLiteral("Значок из ресурсов: %1").arg(r.svg?QStringLiteral("загружен и растеризуется"):QStringLiteral("ОТКАЗ декодирования SVG"))
      <<QStringLiteral("UTF-8 текст из ресурсов: %1").arg(r.text?QStringLiteral("прочитан, %1 байт").arg(about.toUtf8().size()):QStringLiteral("ОТКАЗ чтения"));
    return r;
}
int main(int argc,char **argv){
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("DeployDemo"));app.setOrganizationName(QStringLiteral("QtLabPhoneBook"));app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setWindowIcon(QIcon(iconPath));
    const auto args=app.arguments();
    QWidget w;w.setWindowTitle(QStringLiteral("DeployDemo: проверка дистрибутива"));w.resize(780,480);
    auto *root=new QVBoxLayout(&w);root->setContentsMargins(17,14,17,14);
    auto *heading=new QLabel(QStringLiteral("<h2>Проверка дистрибутива</h2>"),&w);root->addWidget(heading);
    auto *tools=new QHBoxLayout;auto *check=new QPushButton(QStringLiteral("Проверить окружение"),&w);
    auto *about=new QPushButton(QStringLiteral("О программе"),&w);tools->addWidget(check);tools->addWidget(about);tools->addStretch();root->addLayout(tools);
    auto *field=new QPlainTextEdit(&w);field->setReadOnly(true);root->addWidget(field);
    QObject::connect(check,&QPushButton::clicked,&w,[field]{field->setPlainText(inspect().lines.join(u'\n'));});
    QObject::connect(about,&QPushButton::clicked,&w,[&w]{
       QDialog dialog(&w);Ui::AboutDialog ui;ui.setupUi(&dialog);dialog.resize(470,180);
       bool ok=false;const auto t=readAbout(&ok);
       ui.textLabel->setText(ok?t:QStringLiteral("Не удалось прочитать встроенный текст."));
       ui.textLabel->setTextFormat(Qt::PlainText);
       QObject::connect(ui.closeButton,&QPushButton::clicked,&dialog,&QDialog::accept);dialog.exec();
    });
    if(args.contains(QStringLiteral("--self-test"))){
        const auto report=inspect();QString visible=report.lines.join(u'\n');
        const auto mask=args.indexOf(QStringLiteral("--mask-path-base"));
        if(mask>=0&&mask+1<args.size()){
            const auto prefix=args.at(mask+1);
            if(!prefix.isEmpty()&&prefix!=QStringLiteral("/"))
                visible.replace(prefix,QStringLiteral("<каталог проверки>"));
        }
        field->setPlainText(visible);
        QTextStream console(stdout);console<<field->toPlainText()<<Qt::endl;
        const auto n=args.indexOf(QStringLiteral("--capture"));
        if(n>=0 && n+1<args.size()){w.show();QCoreApplication::processEvents();if(!w.grab().save(args.at(n+1)))return 2;}
        return report.all()?0:1;
    }
    field->setPlainText(QStringLiteral("Нажмите «Проверить окружение», чтобы проверить SQLite, TLS и ресурсы."));
    w.show();return app.exec();
}
