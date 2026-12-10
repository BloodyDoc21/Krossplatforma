#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDoubleValidator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QIntValidator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSet>
#include <QFont>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace Log {
QMutex mutex;
QFile file;
QString path;
QtMessageHandler previous=nullptr;
constexpr qint64 limit=256*1024;
void write(QtMsgType type, const QMessageLogContext &ctx, const QString &msg) {
    const char *level = "DEBUG";
    switch(type){case QtInfoMsg: level="INFO"; break; case QtWarningMsg: level="WARN"; break;
        case QtCriticalMsg: level="ERROR"; break; case QtFatalMsg: level="FATAL"; break; default: break;}
    QString clean=msg; clean.replace(u'\n',QStringLiteral("\\n")); clean.replace(u'\r',QStringLiteral("\\r"));
    const QString source=ctx.file?QFileInfo(QString::fromUtf8(ctx.file)).fileName():QStringLiteral("?");
    const QByteArray bytes=QStringLiteral("%1 [%2] %3:%4 %5\n")
        .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs),QString::fromLatin1(level),source)
        .arg(ctx.line).arg(clean).toUtf8();
    QMutexLocker lock(&mutex);
    if(file.isOpen()){
        if(file.size()+bytes.size()>limit){
            file.close();
            const QString backup=path+QStringLiteral(".1");
            QFile::remove(backup);
            QFile::rename(path,backup);
            file.open(QIODevice::WriteOnly|QIODevice::Append);
        }
        if(file.isOpen() && file.write(bytes)==bytes.size()) file.flush();
    }
    std::fwrite(bytes.constData(),1,static_cast<size_t>(bytes.size()),stderr);
    std::fflush(stderr);
}
bool start(const QString &dir) {
    path=QDir(dir).filePath(QStringLiteral("validation.log"));
    if(!QDir().mkpath(dir))return false;
    file.setFileName(path);
    if(!file.open(QIODevice::WriteOnly|QIODevice::Append))return false;
    previous=qInstallMessageHandler(write); return true;
}
void stop(){qInstallMessageHandler(previous); QMutexLocker lock(&mutex); file.close();}
}

class CodeValidator final : public QValidator {
public:
    using QValidator::QValidator;
    State validate(QString &value,int &)const override {
        value=value.toUpper();
        static const QRegularExpression full(QStringLiteral("[A-Z]{2}-[0-9]{4}"));
        const auto m=full.match(value,0,QRegularExpression::PartialPreferCompleteMatch,QRegularExpression::AnchorAtOffsetMatchOption);
        if(m.hasMatch() && m.capturedLength()==value.size())return Acceptable;
        if(m.hasPartialMatch()||value.isEmpty())return Intermediate;
        return Invalid;
    }
    void fixup(QString &s)const override {s=s.trimmed().toUpper();}
};

enum Field{Name,Email,Phone,Age,Amount,Code,FieldCount};
const QStringList labels{QStringLiteral("Имя"),QStringLiteral("Почта"),QStringLiteral("Телефон"),
    QStringLiteral("Возраст (1–120)"),QStringLiteral("Сумма (0–1 000 000)"),QStringLiteral("Код подразделения")};

QLocale numericLocale(){auto l=QLocale::c(); l.setNumberOptions(QLocale::RejectGroupSeparator|QLocale::OmitGroupSeparator); return l;}
QValidator *validator(int field,QObject *parent) {
    if(field==Age){auto *v=new QIntValidator(1,120,parent);v->setLocale(numericLocale());return v;}
    if(field==Amount){auto *v=new QDoubleValidator(0,1000000,2,parent);v->setLocale(numericLocale());v->setNotation(QDoubleValidator::StandardNotation);return v;}
    if(field==Code)return new CodeValidator(parent);
    const QString patterns[]{QStringLiteral("[A-Za-zА-Яа-яЁё][A-Za-zА-Яа-яЁё \\-]{1,49}"),
        QStringLiteral("[A-Za-z0-9._%+\\-]+@[A-Za-z0-9](?:[A-Za-z0-9.\\-]*[A-Za-z0-9])?\\.[A-Za-z]{2,}"),
        QStringLiteral("\\+[0-9]{10,15}")};
    return new QRegularExpressionValidator(QRegularExpression(patterns[field]),parent);
}
struct Contact{QString name,email,phone,code; int age=0; qint64 cents=0;};
struct Summary{qsizetype count=0;qint64 total=0,lo=0,hi=0;double average=0;};
QString money(qint64 cents){return QString::number(cents/100)+u'.'+QString::number(cents%100).rightJustified(2,u'0');}

bool summarize(const QList<Contact> &rows,Summary *out,QString &reason){
    Q_ASSERT_X(out!=nullptr,"summarize","summary output must not be null");
    if(!out){reason=QStringLiteral("Неверный выходной параметр");return false;}
    if(rows.isEmpty()){reason=QStringLiteral("Сводка недоступна: список пуст");qWarning().noquote()<<reason;return false;}
    Summary result; result.count=rows.size();
    result.lo=result.hi=rows.front().cents; // Fix: do not initialize minimum with zero.
    for(const auto &r:rows){result.total+=r.cents;result.lo=std::min(result.lo,r.cents); result.hi=std::max(result.hi,r.cents);}
    result.average=static_cast<double>(result.total)/100.0/result.count;
    *out=result;return true;
}
bool collect(const QStringList &values,Contact &record,QString &why){
    Q_ASSERT(values.size()==FieldCount);
    if(values.size()!=FieldCount)return false;
    QObject scope;QStringList normalized;
    for(int i=0;i<FieldCount;++i){
        QString v=values.at(i).trimmed();int pos=v.size();
        if(validator(i,&scope)->validate(v,pos)!=QValidator::Acceptable){why=labels.at(i);return false;}
        normalized.append(v);
    }
    bool ageOk=false, amountOk=false;
    const int age=numericLocale().toInt(normalized.at(Age),&ageOk);
    const double amount=numericLocale().toDouble(normalized.at(Amount),&amountOk);
    if(!ageOk||age<1||age>120){why=labels.at(Age);return false;}
    if(!amountOk||!std::isfinite(amount)||amount<0||amount>1000000){why=labels.at(Amount);return false;}
    record={normalized.at(Name),normalized.at(Email),normalized.at(Phone),normalized.at(Code),age,std::llround(amount*100)};
    return true;
}
class Window final : public QWidget{
public:
    Window(){
        setWindowTitle(QStringLiteral("Телефонная книга: валидация и диагностика"));
        resize(820,525);
        auto *root=new QVBoxLayout(this); root->setContentsMargins(18,16,18,16);
        auto *title=new QLabel(QStringLiteral("Телефонная книга"),this);QFont bold=title->font();bold.setBold(true);bold.setPointSize(bold.pointSize()+7);title->setFont(bold);root->addWidget(title);
        root->addWidget(new QLabel(QStringLiteral("ЛР № 15. Проверка контактных данных и журнал событий"),this));
        auto *form=new QFormLayout;
        for(int i=0;i<FieldCount;++i){
            auto *edit=new QLineEdit(this);edit->setObjectName(QStringLiteral("field%1").arg(i));edit->setValidator(validator(i,edit));edits[i]=edit;
            form->addRow(labels.at(i)+u':',edit);
            connect(edit,&QLineEdit::inputRejected,this,[this,i]{qWarning().noquote()<<QStringLiteral("Отклонён ввод в поле: %1").arg(labels.at(i));message->setText(QStringLiteral("Допустимый формат поля: %1").arg(labels.at(i)));});
        }
        edits[Phone]->setPlaceholderText(QStringLiteral("+79001234567"));
        edits[Amount]->setPlaceholderText(QStringLiteral("1234.56"));
        edits[Code]->setPlaceholderText(QStringLiteral("AB-1234"));
        root->addLayout(form);
        auto *buttons=new QGridLayout;int col=0;
        auto button=[&](const QString &label,auto fn){auto *b=new QPushButton(label,this);buttons->addWidget(b,0,col++);connect(b,&QPushButton::clicked,this,fn);};
        button(QStringLiteral("Добавить"),[this]{add();});
        button(QStringLiteral("Удалить"),[this]{const auto row=list->currentRow();if(row<0){qWarning()<<"Удаление отклонено: строка не выбрана";message->setText(QStringLiteral("Выберите контакт"));return;} if(QMessageBox::question(this,QStringLiteral("Удаление"),QStringLiteral("Удалить контакт?"))==QMessageBox::Yes)remove(row);else qInfo()<<"Удаление отменено";});
        button(QStringLiteral("Сохранить"),[this]{const auto p=QFileDialog::getSaveFileName(this,QStringLiteral("Сохранить контакты"),QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("contacts.json")),QStringLiteral("JSON (*.json)"));if(!p.isEmpty())save(p);else qInfo()<<"Сохранение отменено";});
        button(QStringLiteral("Открыть"),[this]{const auto p=QFileDialog::getOpenFileName(this,QStringLiteral("Открыть контакты"),QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),QStringLiteral("JSON (*.json)"));if(!p.isEmpty())open(p);else qInfo()<<"Открытие отменено";});
        button(QStringLiteral("Сводка"),[this]{showSummary();});
        button(QStringLiteral("Путь журнала"),[this]{message->setText(Log::path);qInfo()<<"Запрошен путь журнала";});
        root->addLayout(buttons);
        list=new QListWidget(this);root->addWidget(list,1);
        summary=new QLabel(this);summary->setWordWrap(true);root->addWidget(summary);
        message=new QLabel(QStringLiteral("Введите данные контакта"),this);message->setWordWrap(true);root->addWidget(message);
    }
    bool add(){QStringList fields;for(const auto *e:edits)fields.append(e->text());
        Contact r;QString reason;if(!collect(fields,r,reason)){message->setText(QStringLiteral("Не принят контакт: %1").arg(reason));qWarning().noquote()<<message->text();return false;}
        if(std::any_of(rows.begin(),rows.end(),[&](const auto &a){return a.phone==r.phone;})){qWarning()<<"Телефон должен быть уникальным";message->setText(QStringLiteral("Этот номер уже есть"));return false;}
        rows.append(r);refresh();message->setText(QStringLiteral("Контакт добавлен, записей: %1").arg(rows.size()));
        qInfo().noquote()<<QStringLiteral("Контакт добавлен; строка %1").arg(rows.size());return true;
    }
    bool remove(qsizetype i){if(i<0||i>=rows.size())return false;rows.removeAt(i);refresh();message->setText(QStringLiteral("Контакт удалён"));qInfo()<<"Контакт удалён; строка"<<i+1;return true;}
    bool save(const QString &p){
        QJsonArray arr; for(const auto &r:rows)arr.append(QJsonObject{{QStringLiteral("name"),r.name},{QStringLiteral("email"),r.email},{QStringLiteral("phone"),r.phone},{QStringLiteral("code"),r.code},{QStringLiteral("age"),r.age},{QStringLiteral("amount"),r.cents/100.0}});
        QSaveFile f(p); if(!f.open(QIODevice::WriteOnly)){qCritical().noquote()<<"Не открыт для записи:"<<p<<f.errorString();message->setText(f.errorString());return false;}
        const auto b=QJsonDocument(QJsonObject{{QStringLiteral("formatVersion"),1},{QStringLiteral("records"),arr}}).toJson();
        if(f.write(b)!=b.size()||!f.commit()){qCritical().noquote()<<"Не сохранён:"<<p<<f.errorString();message->setText(f.errorString());return false;}
        qInfo().noquote()<<"Сохранено записей:"<<rows.size()<<p;message->setText(QStringLiteral("Сохранено записей: %1").arg(rows.size()));return true;
    }
    bool open(const QString &p){
        QFile f(p);if(!f.open(QIODevice::ReadOnly)){qCritical().noquote()<<"Не открыт для чтения:"<<p<<f.errorString();message->setText(f.errorString());return false;}
        QJsonParseError err;const auto doc=QJsonDocument::fromJson(f.readAll(),&err);const auto obj=doc.object();
        if(err.error!=QJsonParseError::NoError||!doc.isObject()||obj.value(QStringLiteral("formatVersion")).toInt()!=1||!obj.value(QStringLiteral("records")).isArray()){
            qCritical().noquote()<<"Неверный JSON или версия:"<<p;message->setText(QStringLiteral("Неверный JSON или версия"));return false;}
        QList<Contact> loaded;qsizetype skipped=0;QSet<QString> phones;
        for(const auto &v:obj.value(QStringLiteral("records")).toArray()){
            if(!v.isObject()){++skipped;continue;}
            const auto o=v.toObject();const auto ja=o.value(QStringLiteral("age"));const auto jm=o.value(QStringLiteral("amount"));
            if(!ja.isDouble()||!jm.isDouble()||ja.toDouble()!=ja.toInt(-1)||!std::isfinite(jm.toDouble())){++skipped;continue;}
            const double n=jm.toDouble();
            if(n<0||n>1000000||std::abs(std::round(n*100)-n*100)>1e-6){++skipped;continue;}
            Contact c;QString why;
            if(!collect({o.value(QStringLiteral("name")).toString(),o.value(QStringLiteral("email")).toString(),o.value(QStringLiteral("phone")).toString(),QString::number(ja.toInt()),QString::number(n,'f',2),o.value(QStringLiteral("code")).toString()},c,why)||phones.contains(c.phone)){++skipped;continue;}
            phones.insert(c.phone);loaded.append(c);
        }
        rows=loaded;refresh();if(skipped)qWarning()<<"Пропущено повреждённых записей:"<<skipped;
        qInfo().noquote()<<"Открыт файл:"<<p<<"записей:"<<rows.size();message->setText(QStringLiteral("Открыто: %1 · пропущено: %2").arg(rows.size()).arg(skipped));return true;
    }
    void showSummary(){Summary s;QString reason;if(!summarize(rows,&s,reason)){summary->setText(reason);return;} summary->setText(QStringLiteral("Записей: %1 · сумма: %2 · среднее: %3 · минимум: %4 · максимум: %5").arg(s.count).arg(money(s.total),QString::number(s.average,'f',2),money(s.lo),money(s.hi)));qInfo()<<"Показана сводка; записей"<<s.count;}
    QLineEdit *edits[FieldCount]{}; QList<Contact> rows; QLabel *summary=nullptr;
private:
    QLabel *message=nullptr; QListWidget *list=nullptr;
    void refresh(){list->clear();summary->clear();for(const auto &r:rows)list->addItem(QStringLiteral("%1 · %2 · %3 · %4 · %5 лет · %6").arg(r.name,r.email,r.phone,r.code).arg(r.age).arg(money(r.cents)));}
    void closeEvent(QCloseEvent *e)override{qInfo()<<"Окно закрывается; записей:"<<rows.size();e->accept();}
};
bool require(bool test,const char *label){if(!test)qCritical()<<"Проверка не пройдена:"<<label;return test;}
bool verify(Window &w,const QString &tmp,const QString &capture){
    bool ok=true;auto check=[&](bool v,const char *label){ok=require(v,label)&&ok;};
    w.showSummary();check(w.summary->text().contains(QStringLiteral("пуст")), "empty summary");
    QKeyEvent letter(QEvent::KeyPress,Qt::Key_A,Qt::NoModifier,QStringLiteral("a"));
    QApplication::sendEvent(w.edits[Age],&letter);check(w.edits[Age]->text().isEmpty(),"reject alphabetic age");
    for(const auto ch:QStringLiteral("ab-1234")){
        QKeyEvent key(QEvent::KeyPress,static_cast<int>(ch.toUpper().unicode()),Qt::NoModifier,QString(ch));QApplication::sendEvent(w.edits[Code],&key);
    }
    check(w.edits[Code]->text()==QStringLiteral("AB-1234"),"code upper-case");
    QString invalid=QStringLiteral("21,75");int pos=invalid.size();check(w.edits[Amount]->validator()->validate(invalid,pos)==QValidator::Invalid,"reject comma");
    const QStringList first{QStringLiteral("Анна Соколова"),QStringLiteral("anna@example.test"),QStringLiteral("+79000001001"),QStringLiteral("22"),QStringLiteral("21,75"),QStringLiteral("AB-1234")};
    for(int i=0;i<FieldCount;++i)w.edits[i]->setText(first.at(i));check(!w.add(),"validation after setText");
    w.edits[Amount]->setText(QStringLiteral("21.75"));check(w.add(),"valid contact");check(!w.add(),"duplicate contact");
    w.edits[Name]->setText(QStringLiteral("Иван Примеров"));w.edits[Email]->setText(QStringLiteral("ivan@example.test"));w.edits[Phone]->setText(QStringLiteral("+79000001002"));w.edits[Amount]->setText(QStringLiteral("42.00"));w.edits[Code]->setText(QStringLiteral("CD-2567"));check(w.add(),"second contact");
    w.showSummary();check(w.summary->text().contains(QStringLiteral("21.75"))&&w.summary->text().contains(QStringLiteral("63.75")),"fixed positive minimum and sum");
    const auto path=QDir(tmp).filePath(QStringLiteral("contacts.json"));check(w.save(path),"save records");check(!w.save(QDir(tmp).filePath(QStringLiteral("missing/x.json"))),"error shown for unwritable path");
    check(w.remove(0)&&w.rows.size()==1,"remove contact");check(w.open(path)&&w.rows.size()==2,"open records");
    QFile malformed(path);
    if(malformed.open(QIODevice::ReadWrite)){auto obj=QJsonDocument::fromJson(malformed.readAll()).object();auto list=obj.value(QStringLiteral("records")).toArray();auto bad=list.at(0).toObject();bad.remove(QStringLiteral("email")); list[0]=bad;obj[QStringLiteral("records")]=list;malformed.resize(0);malformed.seek(0);malformed.write(QJsonDocument(obj).toJson());malformed.close();}
    check(w.open(path)&&w.rows.size()==1,"skip malformed record");
    w.edits[Name]->setText(first.at(Name));w.edits[Email]->setText(first.at(Email));w.edits[Phone]->setText(first.at(Phone));w.edits[Amount]->setText(QStringLiteral("21.75"));w.edits[Code]->setText(first.at(Code));w.add();w.showSummary();
    if(!capture.isEmpty()){w.show();QCoreApplication::processEvents();check(w.grab().save(capture),"capture actual window");}
    if(ok)qInfo().noquote()<<"Самопроверка: PASS"; return ok;
}
int main(int argc,char **argv){
    QApplication app(argc,argv);app.setOrganizationName(QStringLiteral("QtLabPhoneBook"));app.setApplicationName(QStringLiteral("ValidationDemo"));
    const auto args=app.arguments();const bool test=args.contains(QStringLiteral("--self-test"));QTemporaryDir tmp;
    if(test&&!tmp.isValid())return 2;
    const QString dir=test?tmp.path():QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const bool logOk=Log::start(dir);
    if(logOk)qInfo().noquote()<<"Журнал открыт";else qCritical()<<"Не удалось открыть журнал";
#ifdef QT_NO_DEBUG
    qInfo().noquote()<<"Сборка: Release";
#else
    qInfo().noquote()<<"Сборка: Debug";
#endif
    qDebug().noquote()<<"Инициализация формы ValidationDemo";
    int result=0;
    if(args.contains(QStringLiteral("--assert-probe"))){QString why;result=summarize({},nullptr,why)?0:3;}
    else{Window w;
        if(test){
            const auto i=args.indexOf(QStringLiteral("--capture"));
            result=verify(w,tmp.path(),i>=0 && i+1<args.size()?args.at(i+1):QString())?0:1;
            QFile journal(Log::path);
            if(!logOk||!journal.open(QIODevice::ReadOnly)||!journal.readAll().contains("main.cpp:")){std::fputs("Missing log source context\n",stderr);result=1;}
        }else{w.show();result=app.exec();}
    }
    qInfo()<<"Завершение с кодом"<<result;
    if(logOk)Log::stop();return result;
}
