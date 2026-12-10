#include "exchange.h"
#include <QApplication>
#include <QComboBox>
#include <QCommandLineParser>
#include <QDebug>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

namespace {
constexpr int ResponseLimit=256*1024;
const std::array<Format,3> formats={Format::Json,Format::Xml,Format::Csv};
QString fmt(double v,int decimals=2){return QLocale().toString(v,'f',decimals);}
QString timeLabel(const QDateTime &t){return t.toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));}
QString uuid(){return QUuid::createUuid().toString(QUuid::WithoutBraces);}
QString currentAge(const Rates &r) {
    return QObject::tr("%1 мин").arg(qMax<qint64>(0,r.fetched.secsTo(QDateTime::currentDateTimeUtc())/60));
}
class CurrencyWindow final : public QWidget {
public:
    CurrencyWindow(const QString &dir,bool demo):root_(dir),demoOnly_(demo){
        setWindowTitle(tr("Конвертер валют — Лабораторная № 14"));resize(960,715);
        setStyleSheet(QStringLiteral(
            "QWidget{background:#f4f7fa;color:#17283a;}"
            "QTableWidget,QPlainTextEdit,QDoubleSpinBox,QComboBox{background:white;border:1px solid #b1c3d4;border-radius:4px;padding:4px;}"
            "QPushButton{background:#e2eef9;border:1px solid #8da8c0;border-radius:5px;padding:7px;}"
            "QPushButton:hover{background:#d2e8fc;} QHeaderView::section{background:#e0eaf4;padding:5px;border:none;}"
            "QLabel#total{background:#102e48;color:white;border-radius:8px;padding:15px;}"));
        auto *root=new QVBoxLayout(this);
        auto *title=new QLabel(tr("КОНВЕРТЕР ВАЛЮТ"),this);auto tf=title->font();tf.setPointSize(21);tf.setBold(true);title->setFont(tf);root->addWidget(title);
        rateInfo_=new QLabel(tr("Курсы не загружены"),this);rateInfo_->setTextFormat(Qt::PlainText);root->addWidget(rateInfo_);
        auto *bar=new QHBoxLayout;
        auto button=[this,bar](const QString &t){auto *b=new QPushButton(t,this);bar->addWidget(b);return b;};
        auto *fetch=button(tr("Обновить курсы"));auto *sample=button(tr("Демонстрационные курсы"));bar->addStretch(1);
        root->addLayout(bar);
        auto *convert=new QHBoxLayout;
        amount_=new QDoubleSpinBox(this);amount_->setDecimals(2);amount_->setRange(0,1e12);amount_->setValue(100);
        from_=new QComboBox(this);to_=new QComboBox(this);
        auto *go=new QPushButton(tr("Конвертировать"),this);
        convert->addWidget(new QLabel(tr("Сумма:"),this));convert->addWidget(amount_,1);
        convert->addWidget(new QLabel(tr("Из:"),this));convert->addWidget(from_,1);
        convert->addWidget(new QLabel(tr("В:"),this));convert->addWidget(to_,1);convert->addWidget(go);
        root->addLayout(convert);
        total_=new QLabel(tr("Результат конвертации появится здесь."),this);total_->setObjectName(QStringLiteral("total"));
        auto rf=total_->font();rf.setBold(true);rf.setPointSize(15);total_->setFont(rf);root->addWidget(total_);
        tabs_=new QTabWidget(this);
        journal_=table({tr("Время"),tr("Из"),tr("В"),tr("Сумма"),tr("Результат"),tr("Источник")});
        rateTable_=table({tr("Валюта"),tr("Единиц за 1 базовую")});
        stats_=table({tr("Формат"),tr("Байт"),tr("Запись, мкс"),tr("Чтение, мкс"),tr("Записей"),tr("Обратимость")});
        tabs_->addTab(journal_,tr("Журнал"));tabs_->addTab(rateTable_,tr("Курсы"));tabs_->addTab(stats_,tr("Сравнение форматов"));
        root->addWidget(tabs_,1);
        auto *files=new QHBoxLayout;
        auto *format=new QComboBox(this);
        for(auto f:formats)format->addItem(Exchange::label(f));
        auto *importB=new QPushButton(tr("Импорт"),this),*exportB=new QPushButton(tr("Экспорт"),this);
        auto *benchB=new QPushButton(tr("Сравнить форматы"),this),*clear=new QPushButton(tr("Очистить журнал"),this);
        files->addWidget(format);files->addWidget(importB);files->addWidget(exportB);files->addWidget(benchB);files->addStretch(1);files->addWidget(clear);
        root->addLayout(files);
        log_=new QPlainTextEdit(this);log_->setReadOnly(true);log_->setMaximumBlockCount(120);log_->setFixedHeight(122);root->addWidget(log_);
        auto *credit=new QLabel(tr("Источник реальных курсов: <a href=\"https://www.exchangerate-api.com/\">Rates By Exchange Rate API</a> · "
                                   "DEMO — фиксированные учебные значения, не рыночные котировки."),this);
        credit->setOpenExternalLinks(true);root->addWidget(credit);
        connect(sample,&QPushButton::clicked,this,[this]{showDemo();});
        connect(fetch,&QPushButton::clicked,this,[this]{network();});
        connect(go,&QPushButton::clicked,this,[this]{convertNow();});
        connect(exportB,&QPushButton::clicked,this,[this,format]{exportTo(formats[format->currentIndex()]);});
        connect(importB,&QPushButton::clicked,this,[this,format]{importFrom(formats[format->currentIndex()]);});
        connect(benchB,&QPushButton::clicked,this,[this]{benchmark();});
        connect(clear,&QPushButton::clicked,this,[this]{if(QMessageBox::question(this,tr("Журнал"),tr("Удалить все записи журнала?"))==QMessageBox::Yes){journalRows_.clear();refresh();saveJournal();}});
        fetch->setEnabled(!demoOnly_);
        if(!demoOnly_){
            QString error;int skipped=0;
            if(QFile::exists(journalPath())&&!Exchange::load(Format::Json,journalPath(),journalRows_,skipped,error))log(tr("[JOURNAL] %1").arg(error));
            else if(skipped)log(tr("[JOURNAL] Пропущено %1 записей.").arg(skipped));
            QList<Entry> normalized;Exchange::merge(normalized,journalRows_);journalRows_.swap(normalized);
            refresh();Rates r;
            if(Rates::load(cachePath(),r,error)&&r.fresh()){
                setRates(r,tr("кэш"),false);log(tr("[CACHE] Свежий кэш. Сетевой запрос не нужен."));
            }else{
                if(r.fetched.isValid()) log(tr("[CACHE] Устарел: %1.").arg(currentAge(r)));
                QTimer::singleShot(0,this,[this]{network();});
            }
        }
    }
    void capture(const QString &path){
        showDemo(); amount_->setValue(100);from_->setCurrentText(QStringLiteral("USD"));to_->setCurrentText(QStringLiteral("RUB"));convertNow();
        amount_->setValue(5000);from_->setCurrentText(QStringLiteral("RUB"));to_->setCurrentText(QStringLiteral("EUR"));convertNow();
        benchmark();
        QTimer::singleShot(220,this,[this,path]{qApp->exit(grab().save(path)?0:3);});
    }
private:
    QTableWidget *table(const QStringList &labels){
        auto *t=new QTableWidget(0,labels.size(),this);t->setHorizontalHeaderLabels(labels);t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);t->setEditTriggers(QAbstractItemView::NoEditTriggers);return t;
    }
    static void append(QTableWidget *t,const QStringList &cols){
        const int row=t->rowCount();t->insertRow(row);for(int i=0;i<cols.size();++i)t->setItem(row,i,new QTableWidgetItem(cols[i]));
    }
    void log(const QString &s){log_->appendPlainText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))+QStringLiteral("  ")+s);}
    QString cachePath()const{return QDir(root_).filePath(QStringLiteral("rates-cache.json"));}
    QString journalPath()const{return QDir(root_).filePath(QStringLiteral("conversion-journal.json"));}
    void setRates(const Rates &r,const QString &label,bool demonstration){
        auto previousFrom=from_->currentText(),previousTo=to_->currentText();
        rates_=r;source_=label;demonstration_=demonstration;
        from_->clear();to_->clear();from_->addItems(r.values.keys());to_->addItems(r.values.keys());
        from_->setCurrentText(r.values.contains(previousFrom)?previousFrom:r.base);
        to_->setCurrentText(r.values.contains(previousTo)?previousTo:
            (r.values.contains(QStringLiteral("RUB"))?QStringLiteral("RUB"):r.values.keys().first()));
        rateTable_->setRowCount(0);
        for(auto i=r.values.cbegin();i!=r.values.cend();++i)append(rateTable_,{i.key(),fmt(i.value(),6)});
        rateInfo_->setText(tr("База: %1  ·  опубликовано: %2  ·  источник: %3%4").arg(r.base,timeLabel(r.quoted),label,
            demonstration?QString():tr("  ·  получено %1 назад").arg(currentAge(r))));
    }
    void showDemo(){
        ++generation_;
        auto old=active_;active_.clear();
        if(old)old->abort();
        setRates(Rates::demonstration(),tr("DEMO, учебные курсы"),true);log(tr("[DEMO] Загружен демонстрационный набор."));
    }
    void network(){
        if(demoOnly_||active_)return;
        const auto token=++generation_;
        QNetworkRequest req(QUrl(QStringLiteral("https://open.er-api.com/v6/latest/USD")));
        req.setRawHeader("Accept","application/json");req.setRawHeader("User-Agent","QtCurrencyJournal/1.0 (educational project)");
        req.setTransferTimeout(8000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
        auto *reply=manager_.get(req);active_=reply;reply->setReadBufferSize(ResponseLimit+1);
        auto *timer=new QTimer(reply);timer->setSingleShot(true);
        connect(timer,&QTimer::timeout,reply,[reply]{reply->setProperty("timeout",true);reply->abort();});timer->start(8500);
        connect(reply,&QNetworkReply::downloadProgress,reply,[reply](qint64 v,qint64 total){
            if(v>ResponseLimit||total>ResponseLimit){reply->setProperty("large",true);reply->abort();}
        });
        log(QStringLiteral("[HTTP] GET https://open.er-api.com/v6/latest/USD"));
        connect(reply,&QNetworkReply::finished,this,[this,reply,timer,token]{
            timer->stop();reply->deleteLater();if(token!=generation_)return;active_.clear();
            const auto code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto raw=reply->read(ResponseLimit+1);
            log(tr("[HTTP] %1 · %2 байт").arg(code).arg(raw.size()));
            Rates fresh;QString error;
            if(reply->property("large").toBool()||raw.size()>ResponseLimit)error=tr("Слишком большой ответ API.");
            else if(reply->property("timeout").toBool()||reply->error()==QNetworkReply::TimeoutError)error=tr("Сетевой таймаут.");
            else if(reply->error()!=QNetworkReply::NoError||code!=200)
                error=(code>0?tr("HTTP %1: ").arg(code):tr("Сеть: "))+reply->errorString();
            else if(Rates::fromApi(raw,fresh,error)){
                setRates(fresh,tr("сеть"),false);log(tr("[JSON] %1 · %2 валют").arg(fresh.base).arg(fresh.values.size()));
                if(fresh.save(cachePath(),error))log(tr("[CACHE] Сохранено."));else log(tr("[CACHE] %1").arg(error));return;
            }
            log(tr("[ERROR] %1").arg(error));
            Rates cache;QString perr;
            if(Rates::load(cachePath(),cache,perr))
                setRates(cache,cache.fresh()?tr("кэш"):tr("устаревший кэш"),false);
            else if(rates_.values.isEmpty())rateInfo_->setText(tr("Нет курсов: %1 Можно включить демонстрацию.").arg(error));
        });
    }
    void convertNow(){
        const auto from=from_->currentText(),to=to_->currentText();const auto amount=amount_->value();
        double value{};
        if(!rates_.convert(from,to,amount,value)){log(tr("[CONVERT] Нет корректных курсов или сумма вне диапазона."));return;}
        const QString label=(!demonstration_&&!rates_.fresh())?tr("устаревшие курсы"):source_;
        total_->setText(tr("%1 %2 = %3 %4").arg(fmt(amount),from,fmt(value),to));
        Entry e;e.id=uuid();e.from=from;e.to=to;e.amount=amount;e.value=value;e.source=label;e.when=QDateTime::currentDateTimeUtc();
        Exchange::merge(journalRows_,{e});refresh();saveJournal();
        log(tr("[CONVERT] %1 → %2; %3.").arg(from,to,label));
    }
    void refresh(){
        journal_->setRowCount(0);
        for(auto i=journalRows_.crbegin();i!=journalRows_.crend();++i)
            append(journal_,{timeLabel(i->when),i->from,i->to,fmt(i->amount),fmt(i->value),i->source});
    }
    bool saveJournal(){
        if(demoOnly_)return true;
        QString error;if(!Exchange::save(Format::Json,journalPath(),journalRows_,error)){log(tr("[JOURNAL] %1").arg(error));return false;}return true;
    }
    QString ext(Format f){return Exchange::label(f).toLower();}
    QString filter(Format f){return tr("%1 (*.%2)").arg(Exchange::label(f),ext(f));}
    void exportTo(Format f){
        auto path=QFileDialog::getSaveFileName(this,tr("Экспорт журнала"),QStringLiteral("journal.")+ext(f),filter(f));
        if(path.isEmpty())return;
        if(!path.endsWith(QStringLiteral(".")+ext(f),Qt::CaseInsensitive)) path+=QStringLiteral(".")+ext(f);
        QString error;qint64 bytes=0;
        if(Exchange::save(f,path,journalRows_,error,&bytes))log(tr("[EXPORT] %1: %2 записей, %3 байт.").arg(Exchange::label(f)).arg(journalRows_.size()).arg(bytes));
        else log(tr("[EXPORT] %1").arg(error));
    }
    void importFrom(Format f){
        const auto path=QFileDialog::getOpenFileName(this,tr("Импорт журнала"),QString(),filter(f));
        if(path.isEmpty())return;
        QString error; QList<Entry> imported;int skipped=0;
        if(!Exchange::load(f,path,imported,skipped,error)){log(tr("[IMPORT] %1").arg(error));return;}
        const int added=Exchange::merge(journalRows_,imported);refresh();saveJournal();
        log(tr("[IMPORT] %1: добавлено %2, уже были %3, повреждено %4.").arg(Exchange::label(f)).arg(added).arg(imported.size()-added).arg(skipped));
    }
    void benchmark(){
        if(journalRows_.isEmpty()){log(tr("[COMPARE] Журнал пуст. Сначала выполните конвертацию."));return;}
        QTemporaryDir tmp;if(!tmp.isValid()){log(tr("[COMPARE] Не создан временный каталог."));return;}
        tabs_->setCurrentWidget(stats_);stats_->setRowCount(0);
        for(auto f:formats){
            QString error;FormatStats s;
            if(Exchange::benchmark(f,QDir(tmp.path()).filePath(QStringLiteral("compare.")+ext(f)),journalRows_,s,error)){
                append(stats_,{Exchange::label(f),QString::number(s.bytes),QString::number(s.writeUs),QString::number(s.readUs),
                               QString::number(s.count),s.same?tr("Все поля совпали"):tr("НЕТ")});
                log(tr("[COMPARE] %1: %2 байт, запись %3 мкс, чтение %4 мкс; медиана 7 прогонов.")
                    .arg(Exchange::label(f)).arg(s.bytes).arg(s.writeUs).arg(s.readUs));
            }else log(tr("[COMPARE] %1: %2").arg(Exchange::label(f),error));
        }
    }
    QString root_;
    bool demoOnly_,demonstration_{};
    Rates rates_;
    QString source_;
    QList<Entry> journalRows_;
    QNetworkAccessManager manager_;
    QPointer<QNetworkReply> active_;
    quint64 generation_{};
    QDoubleSpinBox *amount_;
    QComboBox *from_,*to_;
    QLabel *rateInfo_,*total_;
    QTabWidget *tabs_;
    QTableWidget *journal_,*stats_,*rateTable_;
    QPlainTextEdit *log_;
};

int selfTest(){
    QTemporaryDir temp;if(!temp.isValid())return 1;
    auto path=[&](const QString &name){return QDir(temp.path()).filePath(name);};
    QString error;
    Rates r;
    if(!Rates::fromApi(QByteArrayLiteral(R"({"result":"success","base_code":"USD","time_last_update_unix":1772625600,"rates":{"USD":1,"RUB":90,"EUR":0.92}})"),r,error))return 2;
    Rates invalid;
    if(Rates::fromApi(QByteArrayLiteral(R"({"result":"error","error-type":"bad"})"),invalid,error))return 3;
    double a{},b{};
    if(!r.convert(QStringLiteral("USD"),QStringLiteral("RUB"),100,a)||a!=9000
        ||!r.convert(QStringLiteral("RUB"),QStringLiteral("EUR"),5000,b)||qAbs(b-51.1111111111)>1e-8)return 4;
    if(r.convert(QStringLiteral("BAD"),QStringLiteral("EUR"),100,a))return 5;
    if(!r.save(path(QStringLiteral("cache.json")),error))return 6;
    Rates cache;if(!Rates::load(path(QStringLiteral("cache.json")),cache,error)||!cache.fresh())return 7;
    const auto now=QDateTime::currentDateTimeUtc();
    cache.fetched=now.addSecs(-3599);if(!cache.fresh(now))return 8;
    cache.fetched=now.addSecs(-3600);if(cache.fresh(now))return 9;
    cache.fetched=now.addSecs(1);if(cache.fresh(now))return 10;
    Entry e;e.id=uuid();e.from=QStringLiteral("RUB");e.to=QStringLiteral("EUR");e.amount=5000;e.value=b;e.when=now;
    e.source=QStringLiteral("кэш, \"устарел\"\nпроверен");
    Entry e2=e;e2.id=uuid();e2.value=1.5;e2.source=QStringLiteral("контроль");
    QList<Entry> rows{e,e2};
    for(auto f:formats){
        FormatStats s;
        const auto testFile=path(Exchange::label(f));
        if(!Exchange::benchmark(f,testFile,rows,s,error,7)||!s.same||s.count!=2||s.skipped)return 11;
        qInfo().noquote()<<Exchange::label(f)<<s.bytes<<"bytes;"<<s.writeUs<<"us write;"<<s.readUs<<"us read; complete round-trip";
        QList<Entry> dst;int skipped=0;
        if(!Exchange::load(f,testFile,dst,skipped,error)||dst!=rows||Exchange::merge(dst,rows)!=0)return 12;
    }
    const auto csv=path(QStringLiteral("damaged.csv"));
    if(!Exchange::save(Format::Csv,csv,rows,error))return 13;
    QFile bad(csv);if(!bad.open(QIODevice::Append))return 14;bad.write("missing,fields\r\n");bad.close();
    QList<Entry> recovered;int skipped=0;
    if(!Exchange::load(Format::Csv,csv,recovered,skipped,error)||recovered!=rows||skipped!=1)return 15;
    const auto xml=path(QStringLiteral("damaged.xml"));
    if(!Exchange::save(Format::Xml,xml,rows,error))return 16;
    QFile x(xml);if(!x.open(QIODevice::ReadWrite))return 17;
    auto xmlRaw=x.readAll();const auto idx=xmlRaw.lastIndexOf("<entry>");
    if(idx<0||!x.resize(idx+15))return 18;
    x.close();
    recovered.clear();skipped=0;
    if(!Exchange::load(Format::Xml,xml,recovered,skipped,error)||recovered.size()!=1||!(recovered[0]==e)||skipped<1)return 19;
    const auto json=path(QStringLiteral("bad.json"));QFile j(json);
    if(!j.open(QIODevice::WriteOnly))return 20;
    j.write("{");
    j.close();
    if(Exchange::load(Format::Json,json,recovered,skipped,error)||recovered.size()!=1)return 21;
    qInfo().noquote()<<"[PASS] API parser, conversion, cache age and future date, complete CSV/JSON/XML round-trips, dedup and partial corruption";
    return 0;
}
}

int main(int argc,char **argv){
    QApplication app(argc,argv);app.setOrganizationName(QStringLiteral("University"));app.setApplicationName(QStringLiteral("CurrencyConverter"));
    QCommandLineParser p;p.addHelpOption();
    QCommandLineOption test(QStringLiteral("self-test")), demo(QStringLiteral("demo-screen"),QStringLiteral("Save demo screenshot"),QStringLiteral("path"));
    p.addOptions({test,demo});p.process(app);
    if(p.isSet(test))return selfTest();
    QTemporaryDir temp;
    CurrencyWindow w(p.isSet(demo)?temp.path():QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),p.isSet(demo));w.show();
    if(p.isSet(demo))QTimer::singleShot(100,&w,[&]{w.capture(p.value(demo));});
    return app.exec();
}
