#include "exchange.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QTimeZone>
#include <QUuid>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>

namespace {
constexpr int Ttl=3600;
constexpr int MaxBytes=4*1024*1024;
constexpr int MaxJournal=1000;
const QStringList keys={QStringLiteral("id"),QStringLiteral("when"),QStringLiteral("from"),QStringLiteral("to"),
                        QStringLiteral("amount"),QStringLiteral("value"),QStringLiteral("source")};
bool currency(const QString &s){
    if(s.size()!=3)return false;
    return std::all_of(s.cbegin(),s.cend(),[](QChar c){return c>=QLatin1Char('A')&&c<=QLatin1Char('Z');});
}
bool validAmount(double v) { return std::isfinite(v) && v>=0 && v<1e18; }
QString num(double n){return QString::number(n,'g',17);}
bool readFile(const QString &path,QByteArray &bytes,QString &error){
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)){error=f.errorString();return false;}
    if(f.size()>MaxBytes){error=QObject::tr("Файл больше 4 МиБ.");return false;}
    bytes=f.readAll();return true;
}
bool writeFile(const QString &path,const QByteArray &bytes,QString &error){
    if(bytes.size()>MaxBytes){error=QObject::tr("Файл больше 4 МиБ.");return false;}
    if(!QDir().mkpath(QFileInfo(path).absolutePath())){error=QObject::tr("Не удалось создать каталог.");return false;}
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size()||!f.commit()){
        error=f.errorString();return false;
    }
    return true;
}
bool readObj(const QByteArray &raw,QJsonObject &o,QString &error){
    QJsonParseError e{};
    auto d=QJsonDocument::fromJson(raw,&e);
    if(e.error!=QJsonParseError::NoError||!d.isObject()){
        error=QObject::tr("Неверный JSON: %1").arg(e.error==QJsonParseError::NoError
                    ?QObject::tr("ожидался объект"):e.errorString());return false;
    }
    o=d.object();return true;
}
bool parseRates(const QJsonObject &m,const QString &base,QMap<QString,double> &rates){
    QMap<QString,double> result;
    for(auto i=m.constBegin();i!=m.constEnd();++i){
        const auto v=i.value();
        if(currency(i.key())&&v.isDouble()&&validAmount(v.toDouble())&&v.toDouble()>0)
            result.insert(i.key(),v.toDouble());
    }
    if(!currency(base)||result.size()<2||!result.contains(base)||result.value(base)!=1.0)return false;
    rates=std::move(result);return true;
}
QString csvField(QString s){
    s.replace(QStringLiteral("\""),QStringLiteral("\"\""));
    return QStringLiteral("\"")+s+QStringLiteral("\"");
}
// The parser operates on full logical rows, including quoted commas,
// embedded line breaks and escaped double quotes.
bool readCsv(QString data,QList<Entry> &out,int &bad,QString &error){
    if(!data.isEmpty()&&data.front()==QChar(0xFEFF))data.remove(0,1);
    QStringList fields;
    QString part;
    enum State{Start,Unquoted,Quoted,AfterQuote,Invalid} state=Start;
    int logical=0;
    bool okHeader=true;
    auto finishLine=[&]{
        fields.append(part);
        if(logical==0)okHeader=state!=Invalid && fields==QStringList{QStringLiteral("currency-journal"),QStringLiteral("1")};
        else if(logical==1)okHeader=okHeader&&state!=Invalid&&fields==keys;
        else {
            Entry e;
            if(state!=Invalid && state!=Quoted && Entry::parse(fields,e))out.append(e);
            else if(fields.size()>1||!part.isEmpty()||state==Invalid||state==Quoted)++bad;
        }
        ++logical;fields.clear();part.clear();state=Start;
    };
    for(qsizetype i=0;i<data.size();++i){
        const QChar ch=data.at(i);
        if(state==Quoted){
            if(ch==QLatin1Char('"')){
                if(i+1<data.size()&&data.at(i+1)==QLatin1Char('"')){part+=ch;++i;}
                else state=AfterQuote;
            }else part+=ch;
            continue;
        }
        if(ch==QLatin1Char('\r')||ch==QLatin1Char('\n')){
            if(ch==QLatin1Char('\r')&&i+1<data.size()&&data.at(i+1)==QLatin1Char('\n'))++i;
            finishLine();
            if(logical<=2&&!okHeader)break;
            continue;
        }
        if(state==Invalid)continue;
        if(ch==QLatin1Char(',')){fields.append(part);part.clear();state=Start;continue;}
        if(ch==QLatin1Char('"')){
            state=state==Start?Quoted:Invalid;
            continue;
        }
        if(state==AfterQuote){state=Invalid;continue;}
        part+=ch;state=Unquoted;
    }
    if(!part.isEmpty()||!fields.isEmpty()||state!=Start)finishLine();
    if(logical<2||!okHeader){error=QObject::tr("Неизвестный заголовок CSV.");return false;}
    return true;
}
}

bool Rates::convert(const QString &from,const QString &to,double input,double &out)const{
    const double a=values.value(from),b=values.value(to);
    if(!validAmount(input)||a<=0||b<=0)return false;
    const auto value=input/a*b;
    if(!validAmount(value))return false;
    out=value;return true;
}
bool Rates::fresh(const QDateTime &now)const{
    return fetched.isValid() && fetched<=now && fetched.secsTo(now)<Ttl;
}
bool Rates::fromApi(const QByteArray &raw,Rates &r,QString &error){
    QJsonObject o;if(!readObj(raw,o,error))return false;
    Rates x;
    x.base=o.value(QStringLiteral("base_code")).toString();
    if(o.value(QStringLiteral("result")).toString()!=QStringLiteral("success")){
        error=QObject::tr("API: %1").arg(o.value(QStringLiteral("error-type")).toString().left(160));return false;
    }
    const auto ts=o.value(QStringLiteral("time_last_update_unix"));
    if(!ts.isDouble() || ts.toDouble()<1 || ts.toDouble()>4102444800.0 ||
        !parseRates(o.value(QStringLiteral("rates")).toObject(),x.base,x.values)){
        error=QObject::tr("В ответе API нет корректной даты, базы или курсов.");return false;
    }
    x.quoted=QDateTime::fromSecsSinceEpoch(qint64(ts.toDouble()),QTimeZone::UTC);
    x.fetched=QDateTime::currentDateTimeUtc();r=std::move(x);return true;
}
Rates Rates::demonstration(){
    Rates r;
    r.base=QStringLiteral("USD");
    r.values={{QStringLiteral("USD"),1},{QStringLiteral("RUB"),90},{QStringLiteral("EUR"),0.92},
              {QStringLiteral("GBP"),0.79},{QStringLiteral("CNY"),7.2},{QStringLiteral("JPY"),150.2}};
    r.quoted=QDateTime::fromString(QStringLiteral("2026-03-04T12:00:00Z"),Qt::ISODate);
    r.fetched=r.quoted;return r;
}
bool Rates::load(const QString &path,Rates &r,QString &error) {
    QByteArray bytes;if(!readFile(path,bytes,error))return false;
    QJsonObject o;if(!readObj(bytes,o,error))return false;
    Rates x;
    x.base=o.value(QStringLiteral("base")).toString();
    x.quoted=QDateTime::fromString(o.value(QStringLiteral("quoted")).toString(),Qt::ISODate);
    x.fetched=QDateTime::fromString(o.value(QStringLiteral("fetched")).toString(),Qt::ISODate);
    if(o.value(QStringLiteral("version")).toInt(-1)!=1||!x.quoted.isValid()||!x.fetched.isValid()
        ||x.fetched>QDateTime::currentDateTimeUtc().addSecs(30)
        ||!parseRates(o.value(QStringLiteral("rates")).toObject(),x.base,x.values)){
        error=QObject::tr("Некорректный кэш курсов.");return false;
    }
    r=std::move(x);return true;
}
bool Rates::save(const QString &path,QString &error)const{
    QJsonObject m;
    for(auto i=values.cbegin();i!=values.cend();++i)m.insert(i.key(),i.value());
    const QJsonObject o={{QStringLiteral("version"),1},{QStringLiteral("base"),base},
                         {QStringLiteral("quoted"),quoted.toUTC().toString(Qt::ISODate)},
                         {QStringLiteral("fetched"),fetched.toUTC().toString(Qt::ISODate)},
                         {QStringLiteral("rates"),m}};
    return writeFile(path,QJsonDocument(o).toJson(QJsonDocument::Compact),error);
}

bool Entry::valid()const{
    return id.size()==36&&!QUuid(id).isNull()&&when.isValid()&&currency(from)&&currency(to)&&validAmount(amount)&&validAmount(value)
        &&!source.trimmed().isEmpty()&&source.size()<=100;
}
bool Entry::operator==(const Entry &b)const{
    return id==b.id&&from==b.from&&to==b.to&&source==b.source&&when==b.when&&amount==b.amount&&value==b.value;
}
QStringList Entry::fields()const{
    return {id,when.toUTC().toString(Qt::ISODateWithMs),from,to,num(amount),num(value),source};
}
bool Entry::parse(const QStringList &f,Entry &e){
    if(f.size()!=keys.size())return false;
    Entry x;x.id=f[0];x.when=QDateTime::fromString(f[1],Qt::ISODateWithMs);x.from=f[2];x.to=f[3];x.source=f[6];
    bool a=false,b=false;x.amount=f[4].toDouble(&a);x.value=f[5].toDouble(&b);
    if(!a||!b||!x.valid())return false;
    e=x;return true;
}
QJsonObject Entry::toJson()const{
    const auto f=fields();
    QJsonObject o;
    for(int i=0;i<keys.size();++i) if(i!=4&&i!=5)o.insert(keys.at(i),f.at(i));
    o.insert(keys[4],amount);o.insert(keys[5],value);return o;
}
bool Entry::fromJson(const QJsonObject &o,Entry &e){
    if(!o.value(keys[4]).isDouble()||!o.value(keys[5]).isDouble())return false;
    QStringList list;
    for(int i=0;i<keys.size();++i){
        const auto v=o.value(keys.at(i));
        list.append(i==4||i==5?num(v.toDouble()):v.toString());
    }
    return parse(list,e);
}
QString Exchange::label(Format f){ return f==Format::Json?QStringLiteral("JSON"):f==Format::Xml?QStringLiteral("XML"):QStringLiteral("CSV");}
bool Exchange::save(Format f,const QString &path,const QList<Entry> &rows,QString &error,qint64 *sz){
    QByteArray bytes;
    if(f==Format::Json){
        QJsonArray array;for(const auto &row:rows) array.append(row.toJson());
        bytes=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("entries"),array}}).toJson(QJsonDocument::Compact);
    }else if(f==Format::Xml){
        QXmlStreamWriter stream(&bytes);
        stream.writeStartDocument();stream.writeStartElement(QStringLiteral("currency-journal"));
        stream.writeAttribute(QStringLiteral("version"),QStringLiteral("1"));
        for(const auto &row:rows){
            const auto v=row.fields();stream.writeStartElement(QStringLiteral("entry"));
            for(int i=0;i<keys.size();++i) stream.writeTextElement(keys[i],v[i]);
            stream.writeEndElement();
        }
        stream.writeEndElement();stream.writeEndDocument();
        if(stream.hasError()){error=QObject::tr("Не удалось сериализовать XML.");return false;}
    }else{
        bytes.append("currency-journal,1\r\n");bytes.append(keys.join(QLatin1Char(',')).toUtf8());bytes.append("\r\n");
        for(const auto &row:rows){QStringList flds;for(auto val:row.fields())flds<<csvField(val);
            bytes.append(flds.join(QLatin1Char(',')).toUtf8());bytes.append("\r\n");}
    }
    if(!writeFile(path,bytes,error))return false;
    if(sz)*sz=bytes.size();
    return true;
}
bool Exchange::load(Format f,const QString &path,QList<Entry> &rows,int &skipped,QString &error){
    skipped=0; QByteArray bytes;if(!readFile(path,bytes,error))return false;
    QList<Entry> out;
    if(f==Format::Json){
        QJsonObject root;if(!readObj(bytes,root,error))return false;
        const auto array=root.value(QStringLiteral("entries"));
        if(root.value(QStringLiteral("version")).toInt(-1)!=1||!array.isArray()){error=QObject::tr("Неизвестная структура JSON.");return false;}
        for(const auto &v:array.toArray()){Entry e;if(Entry::fromJson(v.toObject(),e))out.append(e);else ++skipped;}
    }else if(f==Format::Xml){
        QXmlStreamReader xml(bytes);bool root=false,closed=false;
        while(!xml.atEnd()&&!root){
            const auto token=xml.readNext();
            if(token==QXmlStreamReader::DTD){error=QObject::tr("DTD в файле обмена не разрешён.");return false;}
            if(token==QXmlStreamReader::StartElement)root=true;
        }
        if(!root||xml.name()!=QStringLiteral("currency-journal")||xml.attributes().value(QStringLiteral("version"))!=QStringLiteral("1")){
            error=QObject::tr("Неизвестная структура XML.");return false;
        }
        while(!xml.atEnd()){
            const auto token=xml.readNext();
            if(token==QXmlStreamReader::EndElement && xml.name()==QStringLiteral("currency-journal")) {closed=true; break;}
            if(token!=QXmlStreamReader::StartElement)continue;
            if(xml.name()!=QStringLiteral("entry")){xml.skipCurrentElement();continue;}
            QMap<QString,QString> fields;
            bool dupe=false;
            while(xml.readNextStartElement()){
                const auto k=xml.name().toString();
                if(fields.contains(k))dupe=true;
                fields.insert(k,xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement));
            }
            QStringList row;for(const auto &k:keys)row<<fields.value(k);
            Entry e;if(!xml.hasError()&&!dupe&&Entry::parse(row,e))out.append(e);else ++skipped;
        }
        while(closed&&!xml.atEnd())xml.readNext();
        if((xml.hasError()||!closed)&&out.isEmpty()){error=QObject::tr("Повреждённый XML: %1").arg(xml.errorString());return false;}
        if((xml.hasError()||!closed)&&!skipped)++skipped;
    }else if(!readCsv(QString::fromUtf8(bytes),out,skipped,error))return false;
    rows=std::move(out); return true;
}
int Exchange::merge(QList<Entry> &base,const QList<Entry> &incoming){
    QSet<QString> ids;for(const auto &e:base)ids.insert(e.id);
    int added=0;
    for(const auto &e:incoming)if(e.valid()&&!ids.contains(e.id)){base.append(e);ids.insert(e.id);++added;}
    while(base.size()>MaxJournal)base.removeFirst();
    return added;
}
bool Exchange::benchmark(Format f,const QString &path,const QList<Entry> &rows,FormatStats &stats,QString &error,int repeats){
    if(repeats<1||repeats>21){error=QObject::tr("Некорректное число повторов.");return false;}
    QList<qint64> write,read; QElapsedTimer timer;
    stats={};stats.same=true;
    for(int i=0;i<repeats;++i){
        timer.start(); if(!save(f,path,rows,error,&stats.bytes))return false;write<<timer.nsecsElapsed();
        QList<Entry> restored; int skipped=0;
        timer.restart();if(!load(f,path,restored,skipped,error))return false;read<<timer.nsecsElapsed();
        stats.count=restored.size();stats.skipped=skipped;stats.same=stats.same&&(rows==restored);
    }
    std::sort(write.begin(),write.end());std::sort(read.begin(),read.end());
    stats.writeUs=(write.at(write.size()/2)+500)/1000;stats.readUs=(read.at(read.size()/2)+500)/1000;
    return true;
}
