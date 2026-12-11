#include "database.h"
#include <QSqlError>
#include <QSqlQuery>

namespace {
const auto duplicatePhone = QStringLiteral("Этот телефон уже зарегистрирован");
}

int contactCount(const QSqlDatabase &db)
{
    QSqlQuery query(db);
    return query.exec("SELECT COUNT(*) FROM contacts") && query.next()
        ? query.value(0).toInt() : -1;
}

bool insertContact(QSqlDatabase &db, const QString &name, const QString &phone,
                   const QString &group, const QString &email, QString &error)
{
    QSqlQuery query(db);
    if (!query.prepare("INSERT INTO contacts(name, phone, category, email) VALUES (?, ?, ?, ?)")) {
        error = query.lastError().text();
        return false;
    }
    query.addBindValue(name);
    query.addBindValue(phone);
    query.addBindValue(group);
    query.addBindValue(email.isNull() ? QStringLiteral("") : email);
    if (query.exec()) {
        qInfo() << "[INSERT] id:" << query.lastInsertId();
        return true;
    }
    error = query.lastError().text().contains("UNIQUE", Qt::CaseInsensitive)
        ? duplicatePhone : query.lastError().text();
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
    if (version >= 2)
        return true;
    if (!db.transaction()) {
        error = db.lastError().text();
        return false;
    }
    const auto abortMigration = [&db] {
        db.rollback();
        return false;
    };
    if (!query.exec("ALTER TABLE contacts ADD COLUMN email TEXT NOT NULL DEFAULT ''")) {
        error = query.lastError().text();
        return abortMigration();
    }
    if (version == 0 && contactCount(db) == 0) {
        const QStringList people{"Анна", "Борис", "Вера", "Глеб", "Дарья"};
        for (int i = 0; i < people.size(); ++i) {
            if (!insertContact(db, people.at(i), QString("+7000000000%1").arg(i),
                               i < 3 ? "Друзья" : "Работа",
                               QString("contact%1@example.test").arg(i + 1), error))
                return abortMigration();
        }
    }
    if (!query.exec("PRAGMA user_version = 2") || !db.commit()) {
        error = query.lastError().isValid() ? query.lastError().text() : db.lastError().text();
        return abortMigration();
    }
    return true;
}

bool demoBatch(QSqlDatabase &db, bool forceRollback, QString &message)
{
    const int before = contactCount(db);
    if (before < 0) {
        message = QStringLiteral("Не удалось посчитать контакты перед вставкой.");
        return false;
    }
    if (!db.transaction()) {
        message = db.lastError().text();
        return false;
    }
    // Keep the existing +700 demo series and continue after the last stored number.
    QSqlQuery sequence(db);
    if (!sequence.exec(QStringLiteral(
            "SELECT COALESCE(MAX(CAST(substr(phone, 5) AS INTEGER)), 0) "
            "FROM contacts WHERE length(phone) = 12 AND substr(phone, 1, 4) = '+700' "
            "AND substr(phone, 5) NOT GLOB '*[^0-9]*'")) || !sequence.next()) {
        message = sequence.lastError().text();
        sequence.finish();
        db.rollback();
        return false;
    }
    const auto first = sequence.value(0).toLongLong() + 1;
    sequence.finish();
    if (first > 99999997) {
        message = QStringLiteral("Не осталось свободных демонстрационных номеров.");
        db.rollback();
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        QString error;
        if (!insertContact(db, QString("Контакт %1").arg(i + 1),
                           QStringLiteral("+700%1").arg(first + (forceRollback && i == 2 ? 0 : i), 8, 10, QLatin1Char('0')),
                           "Тест", {}, error)) {
            const bool rolledBack = db.rollback();
            const int after = contactCount(db);
            message = QString("[ROLLBACK] %1. Строк до: %2, после: %3. %4")
                .arg(rolledBack ? error : db.lastError().text()).arg(before).arg(after)
                .arg(rolledBack ? "Откат выполнен." : "Ошибка отката.");
            return forceRollback && i == 2 && error == duplicatePhone && rolledBack && after == before;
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
