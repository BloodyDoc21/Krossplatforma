#pragma once
#include <QObject>
#include <QMutex>
#include <QHash>
#include <QSharedPointer>
#include <QString>

class Parser : public QObject
{
    Q_OBJECT
public:
    struct WordCounts { QMutex mutex; QHash<QString, qint64> entries; };
    explicit Parser(QSharedPointer<WordCounts> counts) : counts_(counts) {}
    void parse(const QString &path);
    static QString snapshot(const QSharedPointer<WordCounts> &counts);

signals:
    void progress(int percent);
    void result(const QString &message);
    void done();

private:
    QSharedPointer<WordCounts> counts_;
};
