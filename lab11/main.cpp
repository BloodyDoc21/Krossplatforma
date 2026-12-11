#include "database.h"
#include <QtWidgets>
#include <QtSql>

class Window : public QWidget
{
public:
    explicit Window(QSqlDatabase database) : db_(database)
    {
        setWindowTitle("Телефонная книга SQLite");
        model_->setTable("contacts");
        model_->setEditStrategy(QSqlTableModel::OnManualSubmit);
        model_->setHeaderData(1, Qt::Horizontal, "Имя");
        model_->setHeaderData(2, Qt::Horizontal, "Телефон");
        model_->setHeaderData(3, Qt::Horizontal, "Группа");
        model_->setHeaderData(4, Qt::Horizontal, "Эл. почта");
        model_->select();
        table_->setModel(model_);
        table_->setColumnHidden(0, true);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        auto *root = new QVBoxLayout(this);
        auto *filters = new QHBoxLayout;
        filters->addWidget(search_, 1);
        filters->addWidget(group_);
        search_->setPlaceholderText("Часть имени");
        group_->addItems({"Все группы", "Друзья", "Работа", "Семья", "Тест"});
        auto *location = new QLabel(QString("База: %1").arg(db_.databaseName()));
        location->setTextFormat(Qt::PlainText);
        location->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(location);
        root->addLayout(filters);
        root->addWidget(table_, 1);
        log_->setReadOnly(true);
        log_->setMaximumHeight(110);
        root->addWidget(log_);
        auto *actions = new QGridLayout;
        root->addLayout(actions);
        int column = 0;
        auto button = [this, actions, &column](const QString &text, auto callback) {
            auto *item = new QPushButton(text);
            actions->addWidget(item, column / 3, column % 3);
            ++column;
            connect(item, &QPushButton::clicked, this, callback);
        };
        button("Добавить", [this] { add(); });
        button("Удалить", [this] { removeSelected(); });
        button("Сохранить правки", [this] { submit(); });
        button("Отменить правки", [this] { model_->revertAll(); refreshEnabled(); });
        button("Пакет из трёх", [this] { batch(false); });
        button("Проверить откат", [this] { batch(true); });
        button("Проверить ошибку схемы", [this] {
            QSqlQuery query(db_);
            if (!query.exec("SELECT * FROM missing_contacts"))
                log(QString("[SCHEMA] тип %1: %2").arg(query.lastError().type()).arg(query.lastError().text()));
        });
        connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(group_, &QComboBox::currentIndexChanged, this, [this] { filter(); });
        connect(model_, &QSqlTableModel::dataChanged, this, [this] { refreshEnabled(); });
        refreshEnabled();
        log(QString("[DB] %1 | записей: %2").arg(db_.databaseName()).arg(contactCount(db_)));
        resize(760, 520);
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (model_->isDirty() && QMessageBox::question(this, "Выход",
                "Закрыть без сохранения правок?", QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No) != QMessageBox::Yes)
            event->ignore();
        else
            event->accept();
    }

private:
    void log(const QString &text) { log_->appendPlainText(text); qInfo().noquote() << text; }
    void error(const QString &text) { log("[ERROR] " + text); QMessageBox::warning(this, "Ошибка", text); }
    void refreshEnabled()
    {
        const bool clean = !model_->isDirty();
        search_->setEnabled(clean);
        group_->setEnabled(clean);
        if (!clean)
            log("[EDIT] есть несохранённые правки");
    }

    bool clean()
    {
        if (!model_->isDirty())
            return true;
        error("Сохраните или отмените правки в таблице.");
        return false;
    }

    void filter()
    {
        const auto text = search_->text().trimmed();
        QStringList conditions;
        if (!text.isEmpty()) {
            // LIKE в SQLite регистронезависим только для ASCII. Для кириллицы
            // приводим обе стороны к нижнему регистру средствами Qt.
            QStringList ids;
            QSqlQuery query(db_);
            if (query.exec("SELECT id, name FROM contacts")) {
                while (query.next()) {
                    if (query.value(1).toString().contains(text, Qt::CaseInsensitive))
                        ids.append(QString::number(query.value(0).toLongLong()));
                }
            }
            conditions << (ids.isEmpty() ? QStringLiteral("0") : "id IN (" + ids.join(',') + ")");
        }
        if (group_->currentIndex() > 0)
            conditions << "category = '" + QString(group_->currentText()).replace("'", "''") + "'";
        model_->setFilter(conditions.join(" AND "));
        if (!model_->select())
            log("[ERROR] " + model_->lastError().text());
        log("[FILTER] " + model_->filter());
    }

    void add()
    {
        if (!clean())
            return;
        QDialog dialog(this);
        dialog.setWindowTitle("Новый контакт");
        auto *form = new QFormLayout(&dialog);
        auto *name = new QLineEdit;
        auto *phone = new QLineEdit;
        auto *email = new QLineEdit;
        email->setPlaceholderText("Необязательно");
        auto *group = new QComboBox;
        group->addItems({"Друзья", "Работа", "Семья", "Тест"});
        form->addRow("Имя", name);
        form->addRow("Телефон", phone);
        form->addRow("Эл. почта", email);
        form->addRow("Группа", group);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            const auto title = name->text().trimmed(), number = phone->text().trimmed();
            if (title.isEmpty() || number.isEmpty()) { error("Заполните имя и телефон."); return; }
            QString message;
            if (!insertContact(db_, title, number, group->currentText(), email->text().trimmed(), message)) {
                error(message);
                return;
            }
            dialog.accept();
        });
        if (dialog.exec() == QDialog::Accepted)
            filter();
    }

    void submit()
    {
        if (!db_.transaction()) { error(db_.lastError().text()); return; }
        if (!model_->submitAll() || !db_.commit()) {
            const auto message = model_->lastError().isValid() ? model_->lastError().text() : db_.lastError().text();
            db_.rollback();
            model_->revertAll();
            model_->select();
            error(message);
        } else {
            log("[EDIT] правки сохранены");
            filter();
        }
        refreshEnabled();
    }

    void removeSelected()
    {
        if (!clean())
            return;
        const auto rows = table_->selectionModel()->selectedRows(0);
        if (rows.isEmpty() || QMessageBox::question(this, "Удаление", "Удалить выбранные контакты?",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        if (!db_.transaction()) { error(db_.lastError().text()); return; }
        QSqlQuery query(db_);
        bool ok = query.prepare("DELETE FROM contacts WHERE id = ?");
        for (const auto &row : rows) {
            if (!ok) break;
            query.bindValue(0, row.data());
            ok = query.exec();
        }
        if (!ok || !db_.commit()) {
            const auto message = ok ? db_.lastError().text() : query.lastError().text();
            db_.rollback();
            error(message);
        } else {
            log(QString("[DELETE] %1").arg(rows.size()));
            filter();
        }
    }

    void batch(bool rollback)
    {
        if (!clean())
            return;
        QString message;
        if (demoBatch(db_, rollback, message)) { log(message); filter(); }
        else error(message);
    }

    QSqlDatabase db_;
    QSqlTableModel *model_ = new QSqlTableModel(this, db_);
    QTableView *table_ = new QTableView;
    QLineEdit *search_ = new QLineEdit;
    QComboBox *group_ = new QComboBox;
    QPlainTextEdit *log_ = new QPlainTextEdit;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("QtLabPhoneBook");
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    int status = 1;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "phonebook");
        db.setDatabaseName(QDir(data).filePath("phonebook.sqlite"));
        QString error;
        if (QDir().mkpath(data) && db.open() && createPhoneBook(db, error)) {
            {
                Window window(db);
                window.show();
                status = app.exec();
            }
            db.close();
            qInfo() << "[DB] connection closed";
        } else {
            QMessageBox::critical(nullptr, "SQLite", error.isEmpty() ? db.lastError().text() : error);
        }
    }
    QSqlDatabase::removeDatabase("phonebook");
    return status;
}
