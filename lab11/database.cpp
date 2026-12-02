#include "database.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

int contactCount(const QSqlDatabase &db)
{
    QSqlQuery query(db);
    return query.exec("SELECT COUNT(*) FROM contacts") && query.next()
        ? query.value(0).toInt() : -1;
}

bool insertContact(QSqlDatabase &db, const QString &name, const QString &phone,
                   const QString &group, QString &error)
{
    QSqlQuery query(db);
    if (!query.prepare("INSERT INTO contacts(name, phone, category) VALUES (?, ?, ?)")) {
        error = query.lastError().text();
        return false;
    }
    query.addBindValue(name);
    query.addBindValue(phone);
    query.addBindValue(group);
    if (query.exec()) {
        qInfo() << "[INSERT] id:" << query.lastInsertId();
        return true;
    }
    error = query.lastError().text().contains("UNIQUE", Qt::CaseInsensitive)
        ? QStringLiteral("Этот телефон уже зарегистрирован.") : query.lastError().text();
    return false;
}

bool createPhoneBook(QSqlDatabase &db, QString &error)
{
    QSqlQuery query(db);
    if (!query.exec("CREATE TABLE IF NOT EXISTS contacts ("
                    "id INTEGER PRIMARY KEY, "
                    "name TEXT NOT NULL CHECK(length(trim(name)) > 0), "
                    "phone TEXT NOT NULL UNIQUE CHECK(length(trim(phone)) > 0), "
                    "category TEXT NOT NULL)")) {
        error = query.lastError().text();
        return false;
    }
    if (!query.exec("PRAGMA user_version") || !query.next()) {
        error = query.lastError().text();
        return false;
    }
    const int version = query.value(0).toInt();
    query.finish();
    if (version >= 1)
        return true;
    if (!db.transaction()) {
        error = db.lastError().text();
        return false;
    }
    const QStringList people{"Анна", "Борис", "Вера", "Глеб", "Дарья"};
    for (int i = 0; i < people.size(); ++i) {
        if (!insertContact(db, people.at(i), QString("+7000000000%1").arg(i),
                           i < 3 ? "Друзья" : "Работа", error)) {
            db.rollback();
            return false;
        }
    }
    if (!query.exec("PRAGMA user_version = 1") || !db.commit()) {
        error = query.lastError().isValid() ? query.lastError().text() : db.lastError().text();
        db.rollback();
        return false;
    }
    return true;
}

bool demoBatch(QSqlDatabase &db, bool forceRollback, QString &message)
{
    const int before = contactCount(db);
    if (!db.transaction()) {
        message = db.lastError().text();
        return false;
    }
    const auto prefix = QUuid::createUuid().toString(QUuid::Id128);
    for (int i = 0; i < 3; ++i) {
        QString error;
        if (!insertContact(db, QString("Контакт %1").arg(i + 1),
                           prefix + QString::number(forceRollback && i == 2 ? 0 : i),
                           "Тест", error)) {
            const bool rolledBack = db.rollback();
            message = QString("[ROLLBACK] %1. Строк до: %2, после: %3. %4")
                .arg(rolledBack ? error : db.lastError().text()).arg(before).arg(contactCount(db))
                .arg(rolledBack ? "Откат выполнен." : "Ошибка отката.");
            return forceRollback && rolledBack && contactCount(db) == before;
        }
    }
    if (!db.commit()) {
        message = db.lastError().text();
        db.rollback();
        return false;
    }
    message = QString("[COMMIT] До: %1, после: %2").arg(before).arg(contactCount(db));
    return true;
}
