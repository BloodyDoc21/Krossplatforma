#include "projectfiles.h"
#include <QtWidgets>
#include <QFileSystemModel>
#include <QFileSystemWatcher>
#include <QStorageInfo>
#include <QSaveFile>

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
        preview_->setReadOnly(true);
        preview_->setPlaceholderText("Выберите «Просмотр текста» для файла UTF-8");
        panel->addWidget(preview_, 1);
        panel->addWidget(new QLabel("Пути в проекте"));
        panel->addWidget(items_, 1);
        log_->setReadOnly(true);
        panel->addWidget(log_, 1);
        split->addWidget(right);
        split->setSizes({355, 545});
        tree_->setModel(model_);
        setRoot(QDir::homePath());
        tree_->setColumnWidth(0, 265);
        tree_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this,
                [this](const QModelIndex &index) {
            preview_->clear();
            showProperties(model_->filePath(index));
        });
        connect(tree_, &QTreeView::customContextMenuRequested, this, [this](const QPoint &point) {
            const auto index = tree_->indexAt(point);
            if (!index.isValid())
                return;
            tree_->setCurrentIndex(index);
            const QString path = model_->filePath(index);
            QMenu menu;
            menu.addAction("Свойства", this, [this, path] { showProperties(path); });
            if (QFileInfo(path).isFile())
                menu.addAction("Просмотр текста", this, [this, path] { showText(path); });
            menu.addAction("Копировать…", this, [this, path] { copy(path); });
            menu.addAction("Переименовать…", this, [this, path] { rename(path); });
            menu.addAction("Удалить…", this, [this, path] { remove(path); });
            menu.exec(tree_->viewport()->mapToGlobal(point));
        });
        auto *actions = new QGridLayout;
        root->addLayout(actions);
        int actionIndex = 0;
        auto add = [this, actions, &actionIndex](const QString &title, auto action) {
            auto *button = new QPushButton(title);
            actions->addWidget(button, actionIndex / 3, actionIndex % 3);
            ++actionIndex;
            connect(button, &QPushButton::clicked, this, action);
        };
        add("Корень…", [this] {
            const QString dir = QFileDialog::getExistingDirectory(this, "Корень дерева", rootDir_);
            if (!dir.isEmpty())
                setRoot(dir);
        });
        add("Просмотр текста", [this] {
            const auto path = model_->filePath(tree_->currentIndex());
            if (!path.isEmpty())
                showText(path);
        });
        add("Создать каталог", [this] {
            auto dir = QDir(watchedDir_.isEmpty() ? rootDir_ : watchedDir_);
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
        add("Удалить путь из проекта", [this] {
            if (items_->currentRow() != -1)
                delete items_->takeItem(items_->currentRow());
        });
        add("Сохранить JSON", [this] { save(ProjectFiles::storePath()); });
        add("Загрузить JSON", [this] { load(ProjectFiles::storePath()); });
        add("Экспорт TXT / BIN", [this] {
            QString filter;
            auto path = QFileDialog::getSaveFileName(this, "Экспорт", {}, "Текст (*.txt);;Бинарный (*.bin)", &filter);
            if (!path.isEmpty()) {
                if (QFileInfo(path).suffix().isEmpty())
                    path += filter.startsWith("Текст") ? ".txt" : ".bin";
                save(path);
            }
        });
        add("Импорт проекта", [this] {
            const auto path = QFileDialog::getOpenFileName(this, "Импорт", {}, "Проект (*.txt *.bin *.fmd *.json)");
            if (!path.isEmpty())
                load(path);
        });
        connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
            log("[WATCH] каталог изменён: " + path);
            if (path == dataDir_)
                watchFile(ProjectFiles::storePath());
        });
        connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
            log("[WATCH] файл изменён: " + path);
            watchFile(path);
        });
        const auto path = ProjectFiles::storePath();
        dataDir_ = QFileInfo(path).absolutePath();
        if (!QDir().mkpath(dataDir_))
            log("[ERROR] каталог данных недоступен");
        else
            watchDirectory(dataDir_);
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

    void watchDirectory(const QString &dir)
    {
        if (!watcher_.directories().contains(dir))
            watcher_.addPath(dir);
    }

    void watchSelection(const QString &dir)
    {
        if (dir == watchedDir_)
            return;
        if (!watchedDir_.isEmpty() && watchedDir_ != dataDir_)
            watcher_.removePath(watchedDir_);
        watchedDir_ = dir;
        watchDirectory(dir);
    }

    void setRoot(const QString &dir)
    {
        rootDir_ = dir;
        tree_->setRootIndex(model_->setRootPath(dir));
        tree_->setCurrentIndex({});
        preview_->clear();
        showProperties(dir);
        log("[ROOT] " + dir);
    }

    void showText(const QString &path)
    {
        preview_->clear();
        if (!QFileInfo(path).isFile()) {
            error("Выберите обычный текстовый файл.");
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            error(file.errorString());
            return;
        }
        // Ограничиваем и число строк, и объём (в том числе для очень длинной строки).
        QByteArray data = file.read(64 * 1024 + 1);
        const bool boundedBytes = data.size() > 64 * 1024;
        if (boundedBytes) {
            data.chop(1);
            // Убираем неполную последнюю строку, чтобы не обрезать символ UTF-8.
            const auto end = data.lastIndexOf('\n');
            if (end != -1)
                data.truncate(end + 1);
            else {
                preview_->setPlainText("Первая строка длиннее 64 КиБ.");
                return;
            }
        }
        QStringDecoder decoder(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
        const QString content = decoder.decode(data);
        if (decoder.hasError() || content.contains(QChar(u'\0'))) {
            error("Файл не является текстом UTF-8.");
            return;
        }
        QString text = content;
        qsizetype end = -1;
        int lineCount = 0;
        while (lineCount < 100 && (end = text.indexOf(u'\n', end + 1)) != -1)
            ++lineCount;
        const bool boundedLines = lineCount == 100 && end + 1 < text.size();
        if (boundedLines)
            text.truncate(end + 1);
        else if (!text.isEmpty() && !text.endsWith(u'\n'))
            ++lineCount;
        if (boundedLines || boundedBytes)
            text.append("\n[Предпросмотр ограничен]");
        preview_->setPlainText(text);
        log(QString("[TEXT] строк: %1").arg(lineCount));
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
        watchSelection(dir);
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
        const QFileInfo targetInfo(target);
        if (targetInfo.isSymLink() || targetInfo.isJunction() ||
            (targetInfo.exists() && !targetInfo.isFile())) {
            error("Нельзя заменять ссылку или каталог.");
            return;
        }
        if (targetInfo.exists() && info == targetInfo) {
            error("Источник и назначение совпадают.");
            return;
        }
        const QStorageInfo disk(targetInfo.absolutePath());
        if (disk.isReady() && disk.bytesAvailable() < info.size()) {
            error("На диске недостаточно места.");
            return;
        }
        QFile file(path);
        if (!targetInfo.exists()) {
            if (file.copy(target)) log("[COPY] " + target);
            else error(file.errorString());
            return;
        }
        if (QMessageBox::question(this, "Перезапись", "Заменить существующий файл?\n" + target,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        if (!file.open(QIODevice::ReadOnly)) { error(file.errorString()); return; }
        QSaveFile output(target);
        if (!output.open(QIODevice::WriteOnly)) { error(output.errorString()); return; }
        while (!file.atEnd()) {
            const auto block = file.read(128 * 1024);
            if (block.isEmpty() || output.write(block) != block.size()) {
                output.cancelWriting();
                error("Не удалось полностью скопировать файл; прежнее назначение не заменено.");
                return;
            }
        }
        if (!output.commit()) { error(output.errorString()); return; }
        log("[COPY] заменён " + target);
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
    QPlainTextEdit *preview_ = new QPlainTextEdit;
    QPlainTextEdit *log_ = new QPlainTextEdit;
    QFileSystemWatcher watcher_;
    QString watchedDir_;
    QString rootDir_;
    QString dataDir_;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("QtLabFileManager");
    Window window;
    window.show();
    return app.exec();
}
