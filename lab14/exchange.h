#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <array>

struct Rates {
    QString base;
    QDateTime quoted, fetched;
    QMap<QString,double> values;
    bool convert(const QString &from,const QString &to,double input,double &out)const;
    bool fresh(const QDateTime &now=QDateTime::currentDateTimeUtc())const;
    static bool fromApi(const QByteArray &raw,Rates &r,QString &error);
    static Rates demonstration();
    static bool load(const QString &file,Rates &r,QString &error);
    bool save(const QString &file,QString &error)const;
};
struct Entry {
    QString id,from,to,source;
    QDateTime when;
    double amount{},value{};
    bool valid()const;
    bool operator==(const Entry &b)const;
    QStringList fields()const;
    static bool parse(const QStringList &f,Entry &e);
    QJsonObject toJson()const;
    static bool fromJson(const QJsonObject &o,Entry &e);
};
enum class Format { Json, Xml, Csv };
struct FormatStats { qint64 bytes{},writeUs{},readUs{}; int count{}, skipped{}; bool same{}; };
class Exchange {
public:
    static QString label(Format f);
    static bool save(Format f,const QString &path,const QList<Entry> &rows,QString &error,qint64 *bytes=nullptr);
    static bool load(Format f,const QString &path,QList<Entry> &rows,int &skipped,QString &error);
    static bool benchmark(Format f,const QString &path,const QList<Entry> &rows,FormatStats &stats,QString &error,int repeats=7);
    static int merge(QList<Entry> &base,const QList<Entry> &incoming);
};
