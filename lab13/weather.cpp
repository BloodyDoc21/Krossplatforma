#include "weather.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>
#include <QUrlQuery>
#include <cmath>

namespace {
constexpr int ResponseLimit=256*1024;
constexpr int DiaryLimit=100;
const auto geoDemo=QByteArrayLiteral(
    R"({"results":[{"name":"Ставрополь","country":"Россия","latitude":45.04,"longitude":41.97}]})");
const auto weatherDemo=QByteArrayLiteral(
    R"({"timezone":"Europe/Moscow","utc_offset_seconds":10800,"current":{"time":"2026-03-04T14:00","temperature_2m":8.4,"apparent_temperature":5.7,"relative_humidity_2m":68,"pressure_msl":1018.2,"wind_speed_10m":3.1,"weather_code":3}})");
bool number(const QJsonObject &o,const QString &key,double &n) {
    auto v=o.value(key);
    if(!v.isDouble()) return false;
    n=v.toDouble();
    return std::isfinite(n);
}
bool decode(const QByteArray &raw,QJsonObject &out,QString &problem){
    QJsonParseError err{};
    const auto doc=QJsonDocument::fromJson(raw,&err);
    if (err.error!=QJsonParseError::NoError || !doc.isObject()) {
        problem=QObject::tr("Неверный JSON: %1").arg(err.error==QJsonParseError::NoError
                    ? QObject::tr("ожидался объект") : err.errorString());
        return false;
    }
    out=doc.object();
    if(out.value(QStringLiteral("error")).toBool()) {
        problem=QObject::tr("Ошибка API: %1").arg(out.value(QStringLiteral("reason")).toString().left(160));
        return false;
    }
    return true;
}
bool writeObject(const QString &path,const QJsonObject &o,QString &problem){
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {problem=QObject::tr("Каталог недоступен");return false;}
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly)) {problem=f.errorString();return false;}
    const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Compact);
    if(f.write(bytes)!=bytes.size() || !f.commit()) {problem=f.errorString();return false;}
    return true;
}
bool readObject(const QString &path,QJsonObject &o,QString &problem){
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)){problem=f.errorString();return false;}
    if(f.size()>1024*1024){problem=QObject::tr("Файл слишком большой");return false;}
    return decode(f.readAll(),o,problem);
}
bool checkWeather(const QJsonObject &o,Weather &w,bool api){
    auto key=[api](const char *apiName,const char *storageName){return QString::fromLatin1(api?apiName:storageName);};
    double c{};
    if(!number(o,key("temperature_2m","temperature"),w.temperature) ||
       !number(o,key("apparent_temperature","feels"),w.feels) ||
       !number(o,key("relative_humidity_2m","humidity"),w.humidity) ||
       !number(o,key("pressure_msl","pressure"),w.pressure) ||
       !number(o,key("wind_speed_10m","wind"),w.wind) ||
       !number(o,key("weather_code","code"),c)) return false;
    if(w.humidity<0 || w.humidity>100 || w.pressure<=0 || w.wind<0 || c<0 || c>99 || c!=std::floor(c)) return false;
    w.code=int(c);
    return true;
}
}

QJsonObject Weather::json() const {
    return {{QStringLiteral("requested"),requested},{QStringLiteral("place"),place},
            {QStringLiteral("measured"),measured.toUTC().toString(Qt::ISODate)},
            {QStringLiteral("fetched"),fetched.toUTC().toString(Qt::ISODate)},
            {QStringLiteral("temperature"),temperature},{QStringLiteral("feels"),feels},
            {QStringLiteral("humidity"),humidity},{QStringLiteral("pressure"),pressure},
            {QStringLiteral("wind"),wind},{QStringLiteral("code"),code}};
}
bool Weather::restore(const QJsonObject &o,Weather &w){
    Weather v;
    v.requested=o.value(QStringLiteral("requested")).toString();
    v.place=o.value(QStringLiteral("place")).toString();
    v.measured=QDateTime::fromString(o.value(QStringLiteral("measured")).toString(),Qt::ISODate);
    v.fetched=QDateTime::fromString(o.value(QStringLiteral("fetched")).toString(),Qt::ISODate);
    if(!v.requested.trimmed().isEmpty() && !v.place.trimmed().isEmpty() && v.measured.isValid() && v.fetched.isValid() && checkWeather(o,v,false)) {
        w=v;return true;
    }
    return false;
}
QString Weather::description()const{
    if(code==0)return QObject::tr("Ясно");
    if(code==1||code==2)return QObject::tr("Переменная облачность");
    if(code==3)return QObject::tr("Пасмурно");
    if(code==45||code==48)return QObject::tr("Туман");
    if(code==51||code==53||code==55||code==56||code==57)return QObject::tr("Морось");
    if(code==61||code==63||code==65||code==66||code==67||code==80||code==81||code==82)return QObject::tr("Дождь");
    if(code==71||code==73||code==75||code==77||code==85||code==86)return QObject::tr("Снег");
    if(code==95||code==96||code==99)return QObject::tr("Гроза");
    return QObject::tr("Метеокод %1").arg(code);
}

WeatherClient::WeatherClient(QObject *parent): QObject(parent),
 geo_(QStringLiteral("https://geocoding-api.open-meteo.com/v1/search")),
 weather_(QStringLiteral("https://api.open-meteo.com/v1/forecast")) {}
void WeatherClient::setFixture(const QUrl &base,int timeout){
    geo_=base.resolved(QUrl(QStringLiteral("/v1/search")));
    weather_=base.resolved(QUrl(QStringLiteral("/v1/forecast")));
    timeout_=timeout;
}
void WeatherClient::cancel(){
    ++generation_;
    auto *old=active_.data();
    active_.clear();
    if(old){emit log(tr("[HTTP] Предыдущий запрос отменён."));old->abort();}
}
void WeatherClient::request(const QString &name){
    cancel();
    const auto city=name.trimmed();
    if(city.isEmpty()||city.size()>80){emit failed(city,tr("Введите название города (1–80 символов)."),false);return;}
    auto url=geo_;
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("name"),QString::fromLatin1(QUrl::toPercentEncoding(city)));
    q.addQueryItem(QStringLiteral("count"),QStringLiteral("1"));
    q.addQueryItem(QStringLiteral("language"),QStringLiteral("ru"));
    q.addQueryItem(QStringLiteral("format"),QStringLiteral("json"));
    url.setQuery(q);
    run(url,generation_,city,Place{},true);
}
void WeatherClient::run(const QUrl &url,quint64 token,const QString &city,const Place &place,bool geocoding){
    QNetworkRequest req(url);
    req.setRawHeader("Accept","application/json");
    req.setRawHeader("User-Agent","QtWeatherDiary/1.0 (educational project)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
    req.setAttribute(QNetworkRequest::User,geocoding?QStringLiteral("geocoding"):QStringLiteral("weather"));
    req.setTransferTimeout(timeout_);
    auto *reply=manager_.get(req);
    active_=reply;
    reply->setReadBufferSize(ResponseLimit+1);
    auto *timer=new QTimer(reply); timer->setSingleShot(true);
    connect(timer,&QTimer::timeout,reply,[reply]{reply->setProperty("hardTimeout",true);reply->abort();});
    timer->start(timeout_);
    connect(reply,&QNetworkReply::downloadProgress,reply,[reply](qint64 received,qint64 total){
        if(received>ResponseLimit || total>ResponseLimit){reply->setProperty("oversize",true);reply->abort();}
    });
    emit log(tr("[HTTP] GET %1").arg(url.toString(QUrl::FullyEncoded)));
    connect(reply,&QNetworkReply::finished,this,[this,reply,timer,token,city,place]{
        timer->stop(); reply->deleteLater();
        if(token!=generation_) return;
        active_.clear();
        const auto http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool geocoding=reply->request().attribute(QNetworkRequest::User).toString()==QStringLiteral("geocoding");
        const auto raw=reply->read(ResponseLimit+1);
        emit log(tr("[HTTP] %1 · %2 байт").arg(http).arg(raw.size()));
        if(reply->property("hardTimeout").toBool() || reply->error()==QNetworkReply::TimeoutError) {
            emit failed(city,tr("Превышено время ожидания."),true); return;
        }
        if(reply->property("oversize").toBool() || raw.size()>ResponseLimit) {
            emit failed(city,tr("Слишком большой ответ API."),true); return;
        }
        if(http<200||http>=300||reply->error()!=QNetworkReply::NoError) {
            QString msg;
            if(http>0) {
                QJsonObject obj; QString reason;
                const bool valid=decode(raw,obj,reason);
                const auto api=QJsonDocument::fromJson(raw).object();
                const auto detail=(!valid && api.value(QStringLiteral("error")).toBool())?reason:QString();
                msg=tr("HTTP %1. %2").arg(http).arg(detail.isEmpty()?reply->errorString():detail);
            } else msg=tr("Сетевой сбой: %1").arg(reply->errorString());
            emit failed(city,msg,true);return;
        }
        if(geocoding) {
            Place found;QString problem;
            if(!parsePlace(raw,found,problem)){emit failed(city,problem,!problem.contains(tr("не найден")));return;}
            emit log(tr("[GEO] %1 · %2, %3").arg(found.name).arg(found.lat).arg(found.lon));
            auto next=weather_;QUrlQuery q;
            q.addQueryItem(QStringLiteral("latitude"),QString::number(found.lat,'f',5));
            q.addQueryItem(QStringLiteral("longitude"),QString::number(found.lon,'f',5));
            q.addQueryItem(QStringLiteral("current"),QStringLiteral("temperature_2m,relative_humidity_2m,apparent_temperature,pressure_msl,wind_speed_10m,weather_code"));
            q.addQueryItem(QStringLiteral("timezone"),QStringLiteral("auto"));
            q.addQueryItem(QStringLiteral("wind_speed_unit"),QStringLiteral("ms"));
            next.setQuery(q);run(next,token,city,found,false);
        } else {
            Weather w;QString problem;
            if(!parseWeather(raw,place,city,w,problem)){emit failed(city,problem,true);return;}
            emit log(tr("[JSON] Погода разобрана."));emit result(w,false);
        }
    });
}
bool WeatherClient::parsePlace(const QByteArray &raw,Place &p,QString &problem){
    QJsonObject obj;if(!decode(raw,obj,problem))return false;
    const auto items=obj.value(QStringLiteral("results"));
    if (items.isUndefined() || (items.isArray() && items.toArray().isEmpty())) {problem=tr("Город не найден.");return false;}
    if(!items.isArray()){problem=tr("Неверная структура справочника.");return false;}
    for(const auto &candidate:items.toArray()) {
        const auto v=candidate.toObject(); Place r;
        r.name=v.value(QStringLiteral("name")).toString();r.country=v.value(QStringLiteral("country")).toString();
        if(!r.name.isEmpty() && number(v,QStringLiteral("latitude"),r.lat) && number(v,QStringLiteral("longitude"),r.lon)
            && r.lat>=-90 && r.lat<=90 && r.lon>=-180 && r.lon<=180){p=r;return true;}
    }
    problem=tr("Некорректные координаты города.");return false;
}
bool WeatherClient::parseWeather(const QByteArray &raw,const Place &p,const QString &city,Weather &w,QString &problem){
    QJsonObject o;if(!decode(raw,o,problem))return false;
    const auto current=o.value(QStringLiteral("current")).toObject();
    Weather v;v.requested=city;v.place=p.country.isEmpty()?p.name:p.name+QStringLiteral(", ")+p.country;
    const int offset=o.value(QStringLiteral("utc_offset_seconds")).toInt(0);
    const auto wallTime=current.value(QStringLiteral("time")).toString();
    const auto when=QDateTime::fromString(wallTime+QLatin1Char('Z'),Qt::ISODate);
    if(!when.isValid() || qAbs(qint64(offset))>86400 || !checkWeather(current,v,true)) {
        problem=tr("В погодном ответе отсутствуют корректные показатели.");return false;
    }
    // Open-Meteo's timestamp is local to the observation; apply its explicit offset.
    v.measured=QDateTime(when.date(),when.time(),QTimeZone::UTC).addSecs(-offset);
    v.fetched=QDateTime::currentDateTimeUtc();w=v;return true;
}
void WeatherClient::demo(const QString &city){
    cancel(); Place p;Weather w;QString problem;
    if(parsePlace(geoDemo,p,problem)&&parseWeather(weatherDemo,p,city.trimmed().isEmpty()?p.name:city.trimmed(),w,problem)){
        emit log(tr("[DEMO] Локальный JSON справочника и погоды разобран."));
        emit result(w,true);
    }else emit failed(city,problem,false);
}
Store::Store(const QString &directory):root_(directory){}
QString Store::cachePath(const QString &city)const{
    const auto key=QCryptographicHash::hash(city.trimmed().toCaseFolded().toUtf8(),QCryptographicHash::Sha256).toHex();
    return QDir(root_).filePath(QStringLiteral("weather_%1.json").arg(QString::fromLatin1(key)));
}
bool Store::writeCache(const Weather &w,QString &problem)const{
    return writeObject(cachePath(w.requested),{{QStringLiteral("version"),1},{QStringLiteral("weather"),w.json()}},problem);
}
bool Store::readCache(const QString &city,Weather &w,QString &problem)const{
    QJsonObject o;if(!readObject(cachePath(city),o,problem))return false;
    Weather v;
    if(o.value(QStringLiteral("version")).toInt(-1)!=1 || !Weather::restore(o.value(QStringLiteral("weather")).toObject(),v)
        || v.requested.toCaseFolded()!=city.trimmed().toCaseFolded() || v.fetched>QDateTime::currentDateTimeUtc().addSecs(60)) {
        problem=QObject::tr("Повреждённые или несовместимые данные кэша.");return false;
    }
    w=v;return true;
}
bool Store::readDiary(QList<Weather> &list,int &skipped,QString &problem)const{
    const auto path=QDir(root_).filePath(QStringLiteral("diary.json"));
    list.clear();skipped=0;if(!QFile::exists(path))return true;
    QJsonObject o;if(!readObject(path,o,problem))return false;
    if(o.value(QStringLiteral("version")).toInt(-1)!=1 || !o.value(QStringLiteral("entries")).isArray()) {
        problem=QObject::tr("Неизвестный формат дневника.");return false;
    }
    for(const auto &e:o.value(QStringLiteral("entries")).toArray()) {
        Weather w;if(Weather::restore(e.toObject(),w)) list.append(w);else ++skipped;
    }
    while(list.size()>DiaryLimit)list.removeFirst();
    return true;
}
bool Store::saveDiary(const QList<Weather> &list,QString &problem)const{
    QJsonArray rows;
    const auto first=qMax(0, int(list.size())-DiaryLimit);
    for(qsizetype i=first;i<list.size();++i)rows.append(list.at(i).json());
    return writeObject(QDir(root_).filePath(QStringLiteral("diary.json")),{{QStringLiteral("version"),1},{QStringLiteral("entries"),rows}},problem);
}
