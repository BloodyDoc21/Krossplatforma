#pragma once
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>

class QNetworkReply;
class QJsonObject;
struct Place { QString name, country; double lat{}, lon{}; };
struct Weather {
    QString requested, place;
    QDateTime measured, fetched;
    double temperature{}, feels{}, humidity{}, pressure{}, wind{};
    int code{};
    QJsonObject json() const;
    static bool restore(const QJsonObject &o, Weather &w);
    QString description() const;
};
class WeatherClient final : public QObject {
    Q_OBJECT
public:
    explicit WeatherClient(QObject *parent=nullptr);
    void request(const QString &city);
    void cancel();
    void demo(const QString &city);
    // Only the internal self-test replaces these endpoints with a loopback fixture.
    void setFixture(const QUrl &base, int timeout);
    static bool parsePlace(const QByteArray &raw, Place &place, QString &problem);
    static bool parseWeather(const QByteArray &raw, const Place &p, const QString &city, Weather &w, QString &problem);
signals:
    void result(const Weather &w, bool demonstration);
    void failed(const QString &city, const QString &problem, bool allowCache);
    void log(const QString &event);
private:
    void run(const QUrl &url, quint64 token, const QString &city, const Place &place, bool geocoding);
    QNetworkAccessManager manager_;
    QPointer<QNetworkReply> active_;
    quint64 generation_{};
    QUrl geo_, weather_;
    int timeout_{8000};
};
class Store {
public:
    explicit Store(const QString &directory);
    bool writeCache(const Weather &w, QString &problem) const;
    bool readCache(const QString &city, Weather &w, QString &problem) const;
    bool readDiary(QList<Weather> &list, int &skipped, QString &problem) const;
    bool saveDiary(const QList<Weather> &list, QString &problem) const;
    QString cachePath(const QString &city) const;
private:
    QString root_;
};
