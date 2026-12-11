#include "parser.h"
#include <QtWidgets>
#include <QSaveFile>
#include <QThread>
#include <QFutureWatcher>
#include <QtConcurrentRun>

class Window : public QWidget
{
public:
    Window()
    {
        setWindowTitle("Парсер файла в фоне");
        auto *layout = new QVBoxLayout(this);
        for (QWidget *widget : QList<QWidget *>{pathLabel_, open_, generate_, run_, cancel_, snapshot_, probe_, progress_, status_, top_})
            layout->addWidget(widget);
        cancel_->setEnabled(false);
        run_->setEnabled(false);
        pathLabel_->setTextFormat(Qt::PlainText);
        pathLabel_->setWordWrap(true);
        snapshot_->setEnabled(false);
        probe_->setPlaceholderText("Печатайте здесь при парсинге");
        top_->setWordWrap(true);
        connect(snapshot_, &QPushButton::clicked, this, [this] {
            if (counts_) {
                const auto top = Parser::snapshot(counts_);
                top_->setText(top.isEmpty() ? "Слов пока нет." : top);
            }
        });
        connect(generate_, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getSaveFileName(this, "Тестовый файл", "sample_big.txt", "Текст (*.txt)");
            if (!path.isEmpty())
                generate(path);
        });
        connect(open_, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getOpenFileName(this, "Текстовый файл", {}, "Текст (*.txt);;Все файлы (*)");
            if (!path.isEmpty())
                select(path);
        });
        connect(run_, &QPushButton::clicked, this, [this] { start(); });
        connect(cancel_, &QPushButton::clicked, this, [this] {
            if (thread_)
                thread_->requestInterruption();
            cancel_->setEnabled(false);
        });
        resize(480, 160);
    }

    ~Window() override
    {
        generator_.waitForFinished();
        if (thread_) {
            qInfo() << "[SHUTDOWN] interruption / quit / wait";
            thread_->requestInterruption();
            thread_->quit();
            thread_->wait();
        }
    }

    void select(const QString &path)
    {
        path_ = path;
        pathLabel_->setText(path);
        run_->setEnabled(!path.isEmpty());
    }

    void start()
    {
        if (path_.isEmpty() || thread_ || generator_.isRunning())
            return;
        thread_ = new QThread(this);
        counts_ = QSharedPointer<Parser::WordCounts>::create();
        auto *worker = new Parser(counts_);
        worker->moveToThread(thread_);
        connect(thread_, &QThread::started, worker, [worker, path = path_] { worker->parse(path); },
                Qt::QueuedConnection);
        connect(worker, &Parser::progress, progress_, &QProgressBar::setValue, Qt::QueuedConnection);
        connect(worker, &Parser::result, this, [this](const QString &result) {
            status_->setText(result);
            qInfo() << "[GUI]" << result;
        }, Qt::QueuedConnection);
        connect(worker, &Parser::done, thread_, &QThread::quit, Qt::DirectConnection);
        connect(thread_, &QThread::finished, worker, &QObject::deleteLater);
        connect(thread_, &QThread::finished, this, [this] {
            thread_->deleteLater();
            thread_ = nullptr;
            run_->setEnabled(!path_.isEmpty());
            generate_->setEnabled(true);
            open_->setEnabled(true);
            cancel_->setEnabled(false);
            qInfo() << "[SHUTDOWN] finished";
        });
        progress_->setValue(0);
        status_->setText("Парсинг…");
        open_->setEnabled(false);
        run_->setEnabled(false);
        generate_->setEnabled(false);
        snapshot_->setEnabled(true);
        top_->clear();
        cancel_->setEnabled(true);
        thread_->start();
    }

private:
    void generate(const QString &path)
    {
        generate_->setEnabled(false);
        open_->setEnabled(false);
        run_->setEnabled(false);
        status_->setText("Генерация…");
        qInfo() << "[GEN] start";
        auto *watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, path] {
            const auto error = watcher->result();
            status_->setText(error.isEmpty() ? "Тестовый файл готов." : error);
            if (error.isEmpty())
                select(path);
            else
                run_->setEnabled(!path_.isEmpty());
            qInfo() << "[GEN]" << status_->text();
            generate_->setEnabled(true);
            open_->setEnabled(true);
            watcher->deleteLater();
        });
        generator_ = QtConcurrent::run([path] {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly))
                return file.errorString();
            const auto chunk = QByteArray("alpha beta gamma alpha delta.\n").repeated(2048);
            for (int i = 0; i < 245; ++i) {
                if (file.write(chunk) != chunk.size())
                    return file.errorString();
            }
            return file.commit() ? QString{} : file.errorString();
        });
        watcher->setFuture(generator_);
    }

    QString path_;
    QFuture<QString> generator_;
    QSharedPointer<Parser::WordCounts> counts_;
    QPushButton *generate_ = new QPushButton("Создать тестовый файл");
    QPushButton *snapshot_ = new QPushButton("Снимок топ-слов");
    QLineEdit *probe_ = new QLineEdit;
    QLabel *top_ = new QLabel;
    QThread *thread_ = nullptr;
    QPushButton *open_ = new QPushButton("Выбрать файл");
    QLabel *pathLabel_ = new QLabel("Файл не выбран");
    QPushButton *run_ = new QPushButton("Старт");
    QPushButton *cancel_ = new QPushButton("Отменить");
    QProgressBar *progress_ = new QProgressBar;
    QLabel *status_ = new QLabel("Выберите UTF-8 файл");
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Window window;
    window.show();
    if (app.arguments().size() == 2) {
        window.select(app.arguments().at(1));
        window.start();
    }
    return app.exec();
}
