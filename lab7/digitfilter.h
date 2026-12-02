#pragma once
#include <QObject>

class DigitFilter : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

signals:
    void blocked(const QString &reason);

public:
    bool eventFilter(QObject *target, QEvent *event) override;
};
