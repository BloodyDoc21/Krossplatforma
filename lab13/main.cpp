#include "weather.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace {
QString stamp(const QDateTime &t) {return t.toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));}
QString ageLabel(const QDateTime &t){
    const auto minutes=qMax<qint64>(0,t.secsTo(QDateTime::currentDateTimeUtc())/60);
    return QObject::tr("%1 мин назад%2").arg(minutes).arg(minutes>=60?QObject::tr(", устарел"):QString());
}

class WeatherWindow : public QWidget {
public:
    explicit WeatherWindow(const QString &root,bool isolated):store_(root),isolated_(isolated) {
        setWindowTitle(tr("Дневник погоды — Лабораторная № 13")); resize(920,675);
        setStyleSheet(QStringLiteral(
            "QWidget{background:#f3f7fa;color:#182b3d;}"
            "QLineEdit,QPlainTextEdit,QTableWidget{background:white;border:1px solid #aebfcc;border-radius:4px;padding:4px;}"
            "QPushButton{background:#e2eef9;border:1px solid #86a6bf;border-radius:5px;padding:7px;}"
            "QPushButton:hover{background:#c9e2f5;} QHeaderView::section{background:#e2eef9;padding:5px;border:none;}"
            "QLabel#card{background:#132d48;color:white;border-radius:9px;padding:16px;}"));
        auto *rootLayout=new QVBoxLayout(this);
        auto *title=new QLabel(tr("ДНЕВНИК ПОГОДЫ"),this);auto font=title->font();font.setBold(true);font.setPointSize(21);title->setFont(font);
        rootLayout->addWidget(title);
        auto *bar=new QHBoxLayout;
        city_=new QLineEdit(this);city_->setMaxLength(80);
        city_->setText(isolated_?tr("Ставрополь"):QSettings().value(QStringLiteral("lastCity"),tr("Ставрополь")).toString());
        auto *go=new QPushButton(tr("Запросить погоду"),this);
        auto *cache=new QPushButton(tr("Прочитать кэш"),this);
        auto *demo=new QPushButton(tr("Демонстрационные данные"),this);
        bar->addWidget(new QLabel(tr("Город:"),this));bar->addWidget(city_,1);
        bar->addWidget(go);bar->addWidget(cache);bar->addWidget(demo);rootLayout->addLayout(bar);
        card_=new QLabel(tr("Введите название города и запросите текущую погоду."),this);
        card_->setObjectName(QStringLiteral("card"));card_->setTextFormat(Qt::PlainText);card_->setWordWrap(true);
        card_->setMinimumHeight(113);rootLayout->addWidget(card_);
        rootLayout->addWidget(new QLabel(tr("Дневник наблюдений"),this));
        table_=new QTableWidget(0,5,this);
        table_->setHorizontalHeaderLabels({tr("Получено"),tr("Место"),tr("Температура"),tr("Влажность"),tr("Описание")});
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        rootLayout->addWidget(table_,1);
        rootLayout->addWidget(new QLabel(tr("Журнал запросов"),this));
        events_=new QPlainTextEdit(this);events_->setMaximumBlockCount(120);events_->setReadOnly(true);events_->setFixedHeight(124);
        rootLayout->addWidget(events_);
        auto *source=new QLabel(tr("Источник: <a href=\"https://open-meteo.com/\">Open-Meteo</a> · "
                                   "<a href=\"https://creativecommons.org/licenses/by/4.0/\">CC BY 4.0</a>. "
                                   "DEMO — локальный образец, не текущие наблюдения."),this);
        source->setOpenExternalLinks(true); rootLayout->addWidget(source);
        connect(&client_,&WeatherClient::log,this,[this](const QString &event){ log(event); });
        auto load=[this](const QString &reason) {
            Weather w; QString err;
            if(store_.readCache(city_->text(),w,err)){
                log(tr("[CACHE] Прочитан кэш для %1.").arg(w.requested));
                showWeather(w,tr("кэш · %1").arg(ageLabel(w.fetched)));
            } else {
                log(tr("[CACHE] %1").arg(err));
                card_->setText(reason.isEmpty()?tr("Кэш для этого города недоступен."):reason);
            }
        };
        connect(cache,&QPushButton::clicked,this,[this,load]{client_.cancel();load(QString());});
        auto query=[this]{ if(!isolated_)QSettings().setValue(QStringLiteral("lastCity"),city_->text());
            card_->setText(tr("Запрашиваем погоду…"));client_.request(city_->text()); };
        connect(go,&QPushButton::clicked,this,query);connect(city_,&QLineEdit::returnPressed,this,query);
        connect(demo,&QPushButton::clicked,this,[this]{demos();});
        connect(&client_,&WeatherClient::failed,this,[this](const QString &city,const QString &problem,bool useCache){
            log(tr("[ERROR] %1").arg(problem));Weather w;QString err;
            if(useCache&&store_.readCache(city,w,err))showWeather(w,tr("кэш · %1 · %2").arg(ageLabel(w.fetched),problem));
            else card_->setText(problem);
        });
        connect(&client_,&WeatherClient::result,this,[this](const Weather &w,bool demonstration){
            showWeather(w,demonstration?tr("демонстрация без сети"):tr("сеть"));
            QString err;
            if(!demonstration) {
                if(store_.writeCache(w,err))log(tr("[CACHE] Ответ сохранён."));else log(tr("[CACHE] %1").arg(err));
            }
            auto &list=demonstration?demoRows_:entries_;
            if(list.isEmpty()||list.last().place!=w.place||list.last().measured!=w.measured) {
                list.append(w);while(list.size()>100)list.removeFirst();
                if(!demonstration&&!store_.saveDiary(entries_,err)) log(tr("[DIARY] %1").arg(err));
            }
            refresh();
        });
        QString err;int skipped=0;
        if(!store_.readDiary(entries_,skipped,err)) log(tr("[DIARY] %1").arg(err));
        else if(skipped || !entries_.isEmpty())log(tr("[DIARY] Загружено %1, пропущено %2.").arg(entries_.size()).arg(skipped));
        refresh();
    }
    void demos(){client_.demo(QStringLiteral("Ставрополь"));}
private:
    void log(const QString &text){events_->appendPlainText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))+QStringLiteral("  ")+text);}
    void showWeather(const Weather &w,const QString &source) {
        card_->setText(tr("%1   ·   %2 °C   ·   %3\nОщущается %4 °C     Влажность %5%     Давление %6 гПа     Ветер %7 м/с\nНаблюдение: %8 (местное время устройства)   ·   Источник: %9")
            .arg(w.place).arg(w.temperature,0,'f',1).arg(w.description()).arg(w.feels,0,'f',1)
            .arg(w.humidity,0,'f',0).arg(w.pressure,0,'f',1).arg(w.wind,0,'f',1).arg(stamp(w.measured),source));
    }
    void refresh(){
        table_->setRowCount(0);
        auto add=[this](const Weather &w,bool demo){
            int r=table_->rowCount();table_->insertRow(r);
            const QStringList cols={stamp(w.fetched),w.place+(demo?tr(" (DEMO)"):QString()),
                QString::number(w.temperature,'f',1)+QStringLiteral(" °C"),QString::number(w.humidity,'f',0)+QStringLiteral("%"),w.description()};
            for(int i=0;i<cols.size();++i)table_->setItem(r,i,new QTableWidgetItem(cols[i]));
        };
        for(auto it=demoRows_.crbegin();it!=demoRows_.crend();++it)add(*it,true);
        for(auto it=entries_.crbegin();it!=entries_.crend();++it)add(*it,false);
    }
    WeatherClient client_;
    Store store_;
    bool isolated_;
    QLineEdit *city_;
    QLabel *card_;
    QPlainTextEdit *events_;
    QTableWidget *table_;
    QList<Weather> entries_,demoRows_;
};

struct Fixture : QTcpServer {
    bool encodedName=false, coords=false;
    int forecasts=0;
    void incomingConnection(qintptr fd) override {
        auto *s=new QTcpSocket(this);
        if(!s->setSocketDescriptor(fd)){s->deleteLater();return;}
        connect(s,&QTcpSocket::disconnected,s,&QTcpSocket::deleteLater);
        connect(s,&QTcpSocket::readyRead,s,[this,s]{
            if(s->property("requestSeen").toBool())return;
            const auto buffer=s->property("requestBytes").toByteArray()+s->readAll();
            if(buffer.size()>8000){s->disconnectFromHost();return;}
            if(!buffer.contains("\r\n\r\n")){s->setProperty("requestBytes",buffer);return;}
            s->setProperty("requestSeen",true);
            const auto request=buffer.split(' ').value(1);
            const auto url=QUrl::fromEncoded(request);
            const auto params=QUrlQuery(url);
            QByteArray raw; int http=200;
            if(url.path()==QStringLiteral("/v1/search")) {
                const auto city=params.queryItemValue(QStringLiteral("name"),QUrl::FullyDecoded);
                if(city==QStringLiteral("STALE"))return;
                if(city==QStringLiteral("NEVER")){raw=QByteArrayLiteral("{}");}
                else if(city==QStringLiteral("MALFORMED")){raw=QByteArrayLiteral("not-json");}
                else if(city==QStringLiteral("RATE")){http=429;raw=QByteArrayLiteral(R"({"error":true,"reason":"test rate limit"})");}
                else if(city==QStringLiteral("Ставрополь")){
                    encodedName=request.contains("%D0") && params.queryItemValue(QStringLiteral("language"))==QStringLiteral("ru");
                    raw=QByteArrayLiteral(R"({"results":[{"name":"Ставрополь","country":"Россия","latitude":45.04,"longitude":41.97}]})");
                }else{http=400;raw=QByteArrayLiteral("{}");}
            } else if (url.path()==QStringLiteral("/v1/forecast")) {
                ++forecasts;
                coords=params.queryItemValue(QStringLiteral("latitude"))==QStringLiteral("45.04000")
                    && params.queryItemValue(QStringLiteral("longitude"))==QStringLiteral("41.97000");
                raw=QByteArrayLiteral(R"({"utc_offset_seconds":10800,"current":{"time":"2026-03-04T14:00","temperature_2m":8.4,"apparent_temperature":5.7,"relative_humidity_2m":68,"pressure_msl":1018.2,"wind_speed_10m":3.1,"weather_code":3}})");
            }else{http=404;raw=QByteArrayLiteral("{}");}
            s->write("HTTP/1.1 "+QByteArray::number(http)+" Fixture\r\nContent-Type: application/json\r\nContent-Length: "
                     +QByteArray::number(raw.size())+"\r\nConnection: close\r\n\r\n"+raw);
            s->disconnectFromHost();
        });
    }
};

int selfTest(){
    Fixture fixture; if(!fixture.listen(QHostAddress::LocalHost,0))return 1;
    WeatherClient c; c.setFixture(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(fixture.serverPort())),300);
    Weather got;
    QString error;
    bool success=false, fallback=false;
    QEventLoop loop;
    QObject::connect(&c,&WeatherClient::result,&loop,[&](const Weather &w,bool demo){got=w;success=!demo;loop.quit();});
    QObject::connect(&c,&WeatherClient::failed,&loop,[&](const QString &,const QString &why,bool useCache){error=why;fallback=useCache;loop.quit();});
    auto run=[&](const QString &name){
        success=false;fallback=false;error.clear();
        QTimer stop;stop.setSingleShot(true);
        QObject::connect(&stop,&QTimer::timeout,&loop,&QEventLoop::quit);stop.start(2500);
        c.request(name);loop.exec();stop.stop();
    };
    c.request(QStringLiteral("STALE"));
    run(QStringLiteral("Ставрополь"));
    if(!success||!error.isEmpty()||!fixture.encodedName||!fixture.coords||got.temperature!=8.4 || got.measured.time().hour()!=11)return 2;
    QTemporaryDir tmp;if(!tmp.isValid())return 3;
    Store cache(tmp.path());
    Weather restored;QString problem;
    if(!cache.writeCache(got,problem)||!cache.readCache(QStringLiteral("СТАВРОПОЛЬ"),restored,problem)
        ||restored.humidity!=68||!cache.saveDiary({got},problem))return 4;
    QList<Weather> entries;int skipped=0;
    if(!cache.readDiary(entries,skipped,problem)||entries.size()!=1||skipped!=0||entries.last().place!=got.place)return 5;
    run(QStringLiteral("NEVER")); if(success||fallback||!error.contains(QStringLiteral("не найден"))||fixture.forecasts!=1)return 6;
    run(QStringLiteral("MALFORMED")); if(success||!fallback||!error.contains(QStringLiteral("JSON")))return 7;
    run(QStringLiteral("RATE")); if(success||!fallback||!error.contains(QStringLiteral("429"))||!error.contains(QStringLiteral("test rate limit")))return 8;
    run(QStringLiteral("STALE")); if(success||!fallback||!error.contains(QStringLiteral("время ожидания")))return 9;
    QFile bad(cache.cachePath(got.requested));if(!bad.open(QIODevice::WriteOnly|QIODevice::Truncate))return 10;
    bad.write("{");bad.close();if(cache.readCache(got.requested,restored,problem))return 11;
    qInfo().noquote()<<"[PASS] HTTP loopback: cancel, Cyrillic query, coordinate chain, weather time, local cache/diary, empty search, malformed JSON, HTTP 429, timeout, invalid cache";
    return 0;
}
}

int main(int argc,char **argv){
    QApplication app(argc,argv);app.setOrganizationName(QStringLiteral("University"));app.setApplicationName(QStringLiteral("WeatherDiary"));
    QCommandLineParser p;p.addHelpOption();
    QCommandLineOption test(QStringLiteral("self-test")), demo(QStringLiteral("demo-screen"),QStringLiteral("Save demo screenshot"),QStringLiteral("path"));
    p.addOptions({test,demo});p.process(app);
    if(p.isSet(test))return selfTest();
    QTemporaryDir temp;
    WeatherWindow w(p.isSet(demo)?temp.path():QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),p.isSet(demo));w.show();
    if(p.isSet(demo))QTimer::singleShot(200,&w,[&]{w.demos();QTimer::singleShot(220,&w,[&]{app.exit(w.grab().save(p.value(demo))?0:3);});});
    return app.exec();
}
