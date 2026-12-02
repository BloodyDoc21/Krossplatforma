#include "digitfilter.h"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDebug>
#include <QFile>
#include <QFormLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QShortcut>
#include <QVBoxLayout>

class Window : public QWidget
{
public:
    Window()
    {
        setWindowTitle("Фильтр событий");
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout;
        form->addRow("Только цифры", number_);
        form->addRow("Обычное поле", text_);
        layout->addLayout(form);
        auto *enabled = new QCheckBox("Фильтр включён");
        enabled->setChecked(true);
        layout->addWidget(enabled);
        log_->setReadOnly(true);
        layout->addWidget(log_);
        auto *blocked = new QLabel("Блокировок: 0");
        layout->addWidget(blocked);
        connect(&digits_, &DigitFilter::blocked, this, [this, blocked](const QString &reason) {
            blocked->setText(QString("Блокировок: %1").arg(++blockedCount_));
            log("[BLOCK] " + reason);
        });
        number_->installEventFilter(&digits_);
        number_->setAcceptDrops(false);
        qApp->installEventFilter(this);
        connect(enabled, &QCheckBox::toggled, this, [this](bool on) {
            if (on) {
                number_->clear();
                number_->installEventFilter(&digits_);
            } else {
                number_->removeEventFilter(&digits_);
            }
            number_->setAcceptDrops(!on);
            log(on ? "[FILTER] установлен" : "[FILTER] снят");
        });

        auto *saveKey = new QShortcut(QKeySequence("Ctrl+S"), this);
        auto *newKey = new QShortcut(QKeySequence("Ctrl+N"), this);
        saveKey->setContext(Qt::ApplicationShortcut);
        newKey->setContext(Qt::ApplicationShortcut);
        connect(saveKey, &QShortcut::activated, this, [this] {
            log("[HOTKEY] Ctrl+S");
            save();
        });
        connect(newKey, &QShortcut::activated, this, [this] {
            number_->clear();
            text_->clear();
            number_->setFocus();
            log("[HOTKEY] Ctrl+N");
        });
        log("[FILTER] установлен");
        resize(480, 320);
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::WindowActivate)
            log("[EVENT] окно активировано");
        if (event->type() == QEvent::WindowDeactivate)
            log("[EVENT] окно деактивировано");
        return QWidget::event(event);
    }

    bool eventFilter(QObject *target, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress && QApplication::activeWindow() == this) {
            const auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_F && key->modifiers() == Qt::ControlModifier) {
                if (!key->isAutoRepeat())
                    findText();
                return true;
            }
        }
        return QWidget::eventFilter(target, event);
    }

    void closeEvent(QCloseEvent *event) override
    {
        const auto answer = QMessageBox::question(this, "Выход", "Сохранить сессию?",
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Cancel || (answer == QMessageBox::Yes && !save()))
            event->ignore();
        else
            event->accept();
    }

private:
    void log(const QString &message)
    {
        log_->appendPlainText(message);
        qInfo().noquote() << message;
    }

    bool save()
    {
        QSaveFile file("session.txt");
        const auto data = (number_->text() + '\n' + text_->text() + '\n').toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            log("[SAVE] " + file.errorString());
            return false;
        }
        log("[SAVE] session.txt");
        return true;
    }

    void findText()
    {
        log("[HOTKEY] Ctrl+F");
        bool accepted;
        const auto query = QInputDialog::getText(this, "Поиск", "Что найти:",
                                               QLineEdit::Normal, {}, &accepted);
        if (!accepted || query.isEmpty())
            return;
        for (auto *field : {number_, text_}) {
            const auto position = field->text().indexOf(query, 0, Qt::CaseInsensitive);
            if (position >= 0) {
                field->setFocus();
                field->setSelection(position, query.size());
                return;
            }
        }
        QMessageBox::information(this, "Поиск", "Текст не найден.");
    }

    QLineEdit *number_ = new QLineEdit(this);
    QLineEdit *text_ = new QLineEdit(this);
    QPlainTextEdit *log_ = new QPlainTextEdit(this);
    int blockedCount_ = 0;
    DigitFilter digits_;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Window window;
    window.show();
    return app.exec();
}
