#include "digitfilter.h"
#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QInputMethodEvent>
#include <QKeyEvent>

static bool digitsOnly(const QString &text)
{
    for (QChar character : text) {
        if (character < u'0' || character > u'9')
            return false;
    }
    return true;
}

bool DigitFilter::eventFilter(QObject *target, QEvent *event)
{
    switch (event->type()) {
    case QEvent::ContextMenu:
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop:
        emit blocked("меню или перетаскивание");
        return true;
    case QEvent::MouseButtonPress:
        if (static_cast<QMouseEvent *>(event)->button() == Qt::MiddleButton) {
            emit blocked("средняя кнопка");
            return true;
        }
        qInfo() << "[MOUSE] press" << static_cast<QMouseEvent *>(event)->position();
        return false;
    case QEvent::InputMethod:
        if (!digitsOnly(static_cast<QInputMethodEvent *>(event)->commitString())) {
            emit blocked("метод ввода");
            return true;
        }
        return false;
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        // Проверяем содержимое буфера до того, как QLineEdit вставит его.
        const bool paste = key->matches(QKeySequence::Paste);
        if (!paste && (key->matches(QKeySequence::Copy) || key->matches(QKeySequence::Cut)
                       || key->matches(QKeySequence::SelectAll)
                       || key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo)))
            return false;
        const QString text = paste ? QApplication::clipboard()->text() : key->text();
        if (!paste && (key->key() == Qt::Key_Backspace || key->key() == Qt::Key_Delete
                       || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter
                       || key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab
                       || key->key() == Qt::Key_Escape))
            return false;
        if (!digitsOnly(text)) {
            emit blocked((paste ? QStringLiteral("вставка: ") : QStringLiteral("клавиша: ")) + text);
            return true;
        }
        return false;
    }
    default:
        return QObject::eventFilter(target, event);
    }
}
