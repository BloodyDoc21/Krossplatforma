#pragma once
#include <QSqlDatabase>
#include <QString>

bool createPhoneBook(QSqlDatabase &db, QString &error);
bool insertContact(QSqlDatabase &db, const QString &name, const QString &phone,
                   const QString &group, const QString &email, QString &error);
bool demoBatch(QSqlDatabase &db, bool forceRollback, QString &message);
int contactCount(const QSqlDatabase &db);
