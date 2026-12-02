#include "projectfiles.h"
#include <QtWidgets>
#include <QFileSystemModel>
#include <QFileSystemWatcher>
#include <QStorageInfo>

class Window : public QWidget
{
public:
    Window()
    {
        setWindowTitle("Файловый менеджер");
        auto *root = new QVBoxLayout(this);
        auto *split = new QSplitter;
        root->addWidget(split, 1);
        split->addWidget(tree_);
        auto *right = new QWidget;
        auto *panel = new QVBoxLayout(right);
        properties_->setWordWrap(true);
        properties_->setTextFormat(Qt::PlainText);
        panel->addWidget(properties_);
        panel->addWidget(new QLabel("Пути в проекте"));
        panel->addWidget(items_, 1);
        log_->setReadOnly(true);
        panel->addWidget(log_, 1);
        split->addWidget(right);
        split->setSizes({355, 545});
        tree_->setModel(model_);
        tree_->setRootIndex(model_->setRootPath(QDir::homePath()));
        tree_->setColumnWidth(0, 265);
        tree_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this,
                [this](const QModelIndex &index) { showProperties(model_->filePath(index)); });
        connect(tree_, &QTreeView::customContextMenuRequested, this, [this](const QPoint &point) {
            const auto index = tree_->indexAt(point);
            if (!index.isValid())
                return;
            tree_->setCurrentIndex(index);
            const QString path = model_->filePath(index);
            QMenu menu;
            menu.addAction("Свойства", this, [this, path] { showProperties(path); });
            menu.addAction("Копировать…", this, [this, path] { copy(path); });
            menu.addAction("Переименовать…", this, [this, path] { rename(path); });
            menu.addAction("Удалить…", this, [this, path] { remove(path); });
            menu.exec(tree_->viewport()->mapToGlobal(point));
        });
        auto add = [this, root](const QString &title, auto action) {
            auto *button = new QPushButton(title);
            root->addWidget(button);
            connect(button, &QPushButton::clicked, this, action);
        };
        add("Создать каталог", [this] {
            auto dir = QDir(watchedDir_.isEmpty() ? QDir::homePath() : watchedDir_);
            const auto name = askName("Каталог");
            if (name.isEmpty())
                return;
            if (!dir.mkdir(name))
                error("Не удалось создать каталог: проверьте имя и права.");
            else
                log("[MKDIR] " + dir.filePath(name));
        });
        add("Добавить выбранный путь в проект", [this] {
            const auto index = tree_->currentIndex();
            if (index.isValid())
                items_->addItem(model_->filePath(index));
        });
        add("Сохранить проект", [this] { save(ProjectFiles::storePath()); });
        add("Экспорт TXT / FMD", [this] {
            QString filter;
            auto path = QFileDialog::getSaveFileName(this, "Экспорт", {}, "Текст (*.txt);;Бинарный (*.fmd)", &filter);
            if (!path.isEmpty()) {
                if (QFileInfo(path).suffix().isEmpty())
                    path += filter.startsWith("Текст") ? ".txt" : ".fmd";
                save(path);
            }
        });
        add("Импорт проекта", [this] {
            const auto path = QFileDialog::getOpenFileName(this, "Импорт", {}, "Проект (*.txt *.fmd *.json)");
            if (!path.isEmpty())
                load(path);
        });
        connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
            log("[WATCH] каталог изменён: " + path);
        });
        connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
            log("[WATCH] файл изменён: " + path);
            watchFile(path);
        });
        const auto path = ProjectFiles::storePath();
        if (!QDir().mkpath(QFileInfo(path).absolutePath()))
            log("[ERROR] каталог данных недоступен");
        if (QFile::exists(path))
            load(path);
        log("[PROJECT] " + path);
        watchFile(path);
        resize(900, 600);
    }

private:
    void log(const QString &text) { log_->appendPlainText(text); qInfo().noquote() << text; }
    void error(const QString &text) { log("[ERROR] " + text); QMessageBox::warning(this, "Ошибка", text); }

    void watchFile(const QString &path)
    {
        if (QFile::exists(path) && !watcher_.files().contains(path))
            watcher_.addPath(path);
    }

    void showProperties(const QString &path)
    {
        if (path.isEmpty())
            return;
        const QFileInfo info(path);
        if (!info.exists()) {
            properties_->setText("Путь больше не существует.");
            return;
        }
        const QStorageInfo disk(info.absoluteFilePath());
        properties_->setText(QString("%1\n%2\n%3 байт | права %4\nСоздан: %5\nИзменён: %6\nСвободно: %7 МБ")
            .arg(info.fileName(), info.absoluteFilePath()).arg(info.size())
            .arg(int(info.permissions()), 0, 16)
            .arg(info.birthTime().toString(Qt::ISODate), info.lastModified().toString(Qt::ISODate))
            .arg(disk.bytesAvailable() / (1024 * 1024)));
        const auto dir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
        if (dir != watchedDir_) {
            if (watcher_.directories().contains(watchedDir_))
                watcher_.removePath(watchedDir_);
            watchedDir_ = dir;
            if (watcher_.addPath(dir))
                log("[WATCH] " + dir);
        }
    }

    QString askName(const QString &title)
    {
        bool ok;
        const auto name = QInputDialog::getText(this, title, "Имя:", QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || name.isEmpty())
            return {};
        if (name == "." || name == ".." || name.contains(u'/') || name.contains(u'\\')) {
            error("Введите имя без компонентов пути.");
            return {};
        }
        return name;
    }

    void copy(const QString &path)
    {
        const QFileInfo info(path);
        if (!info.isFile()) { error("Для копирования выберите файл."); return; }
        const auto target = QFileDialog::getSaveFileName(this, "Куда копировать", info.absolutePath(),
                                                         {}, nullptr, QFileDialog::DontConfirmOverwrite);
        if (target.isEmpty())
            return;
        if (QFileInfo::exists(target)) { error("Файл назначения уже существует."); return; }
        const QStorageInfo disk(QFileInfo(target).absolutePath());
        if (disk.isReady() && disk.bytesAvailable() < info.size()) { error("На диске недостаточно места."); return; }
        QFile file(path);
        if (file.copy(target)) log("[COPY] " + target);
        else error(file.errorString());
    }

    void rename(const QString &path)
    {
        const auto name = askName("Переименование");
        if (name.isEmpty())
            return;
        QDir dir(QFileInfo(path).absolutePath());
        if (dir.exists(name) || !dir.rename(QFileInfo(path).fileName(), name))
            error("Не удалось переименовать: проверьте новый путь и права.");
        else
            log("[RENAME] " + dir.filePath(name));
    }

    void remove(const QString &path)
    {
        if (QMessageBox::question(this, "Удаление", "Удалить выбранный путь и его содержимое?\n" + path,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        const QFileInfo info(path);
        const bool ok = info.isDir() && !info.isSymLink() && !info.isJunction()
                        ? QDir(path).removeRecursively() : QFile::remove(path);
        if (ok) log("[DELETE] " + path);
        else error("Не удалось полностью удалить выбранный путь.");
    }

    void save(const QString &path)
    {
        QStringList paths;
        for (int i = 0; i < items_->count(); ++i)
            paths.append(items_->item(i)->text());
        QString message;
        if (!ProjectFiles::save(path, paths, message)) { error(message); return; }
        log("[PROJECT] записан " + path);
        if (path == ProjectFiles::storePath())
            watchFile(path);
    }

    void load(const QString &path)
    {
        QStringList paths;
        QString message;
        if (!ProjectFiles::load(path, paths, message)) { error(message); return; }
        items_->clear();
        items_->addItems(paths);
        log("[PROJECT] восстановлен " + path);
    }

    QTreeView *tree_ = new QTreeView;
    QFileSystemModel *model_ = new QFileSystemModel(this);
    QLabel *properties_ = new QLabel("Выберите файл или каталог");
    QListWidget *items_ = new QListWidget;
    QPlainTextEdit *log_ = new QPlainTextEdit;
    QFileSystemWatcher watcher_;
    QString watchedDir_;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("QtLabFileManager");
    Window window;
    window.show();
    return app.exec();
}
