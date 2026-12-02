#include <QtWidgets>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QSequentialAnimationGroup>

class Spinner : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal angle READ angle WRITE setAngle)
    Q_PROPERTY(QColor spinColor READ spinColor WRITE setSpinColor)
public:
    Spinner()
    {
        setMinimumSize(120, 120);
    }

    qreal angle() const { return angle_; }
    void setAngle(qreal value) { angle_ = value; update(); }

    QColor spinColor() const { return color_; }
    void setSpinColor(QColor value) { color_ = value; update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int radius = qMin(width(), height()) / 3;
        p.translate(rect().center());
        p.rotate(angle_);
        for (int i = 0; i < 12; ++i) {
            QColor shade = color_;
            shade.setAlpha(35 + i * 19);
            p.setPen(QPen(shade, 5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(0, -radius, 0, -radius + 12);
            p.rotate(30);
        }
    }

private:
    qreal angle_ = 0;
    QColor color_{"#327cca"};
};

static QPropertyAnimation *animate(QObject *object, const char *property,
                                   const QVariant &start, const QVariant &end,
                                   int duration, QEasingCurve curve)
{
    auto *motion = new QPropertyAnimation(object, property);
    motion->setStartValue(start);
    motion->setEndValue(end);
    motion->setDuration(duration);
    motion->setEasingCurve(curve);
    return motion;
}

class FadeDialog : public QDialog
{
public:
    explicit FadeDialog(QWidget *parent) : QDialog(parent)
    {
        setWindowTitle("Плавный диалог");
        auto *layout = new QVBoxLayout(this);
        layout->addWidget(new QLabel("Диалог появляется и исчезает плавно."));
        auto *button = new QPushButton("Закрыть");
        layout->addWidget(button);
        connect(button, &QPushButton::clicked, this, &QDialog::accept);
        setWindowModality(Qt::WindowModal);
        setWindowOpacity(0);
        show();
        auto *enter = animate(this, "windowOpacity", 0.0, 1.0, 240, QEasingCurve::InOutQuad);
        enter->setParent(this);
        enter->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void done(int result) override
    {
        if (closing_)
            return;
        closing_ = true;
        auto *leave = animate(this, "windowOpacity", windowOpacity(), 0.0, 220, QEasingCurve::InQuad);
        leave->setParent(this);
        connect(leave, &QAbstractAnimation::finished, this, [this, result] {
            QDialog::done(result);
            deleteLater();
        });
        leave->start(QAbstractAnimation::DeleteWhenStopped);
    }

private:
    bool closing_ = false;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QWidget window;
    window.setWindowTitle("Анимации свойств");
    auto *layout = new QVBoxLayout(&window);
    auto *spinner = new Spinner;
    layout->addWidget(spinner);
    auto *spin = new QPushButton("Спиннер: старт / стоп");
    auto *color = new QPushButton("Цвет спиннера");
    auto *probe = new QLineEdit;
    probe->setPlaceholderText("Проверка отзывчивости: печатайте здесь");
    auto *geometry = new QPushButton("Геометрия бокса");
    auto *dialog = new QPushButton("Плавный диалог");
    auto *notification = new QPushButton("Уведомление");
    auto *group = new QPushButton("Параллельная анимация");
    auto *curves = new QComboBox;
    curves->addItems({"Linear", "InOutQuad", "OutBounce", "OutElastic"});
    auto *area = new QWidget;
    area->setMinimumSize(350, 65);
    auto *tile = new QLabel("Qt", area);
    tile->setAlignment(Qt::AlignCenter);
    tile->setStyleSheet("background: #3474bb; color: white; border-radius: 6px;");
    tile->setGeometry(12, 14, 54, 35);
    for (QWidget *item : QList<QWidget *>{spin, dialog, notification, curves, geometry, group, area, color, probe})
        layout->addWidget(item);

    auto *rotation = animate(spinner, "angle", 0.0, 360.0, 900, QEasingCurve::Linear);
    rotation->setParent(spinner);
    rotation->setLoopCount(-1);
    auto *opacity = new QGraphicsOpacityEffect(spinner);
    spinner->setGraphicsEffect(opacity);
    opacity->setOpacity(0);
    QObject::connect(color, &QPushButton::clicked, spinner, [spinner] {
        const QColor red("#d64b57");
        auto *motion = animate(spinner, "spinColor", spinner->spinColor(),
                               spinner->spinColor() == red ? QColor("#327cca") : red,
                               420, QEasingCurve::InOutQuad);
        motion->setParent(spinner);
        qInfo() << "[COLOR]" << motion->endValue();
        motion->start(QAbstractAnimation::DeleteWhenStopped);
    });
    QObject::connect(spin, &QPushButton::clicked, spinner, [rotation, opacity] {
        const bool active = rotation->state() != QAbstractAnimation::Running;
        auto *fade = animate(opacity, "opacity", opacity->opacity(), active ? 1.0 : 0.0,
                             240, QEasingCurve::InOutQuad);
        fade->setParent(opacity);
        fade->start(QAbstractAnimation::DeleteWhenStopped);
        if (rotation->state() == QAbstractAnimation::Running)
            rotation->stop();
        else
            rotation->start();
        qInfo() << "[SPIN]" << rotation->state();
    });
    QObject::connect(dialog, &QPushButton::clicked, &window, [&window] {
        new FadeDialog(&window);
    });
    const QList<QEasingCurve::Type> easing{QEasingCurve::Linear, QEasingCurve::InOutQuad,
                                          QEasingCurve::OutBounce, QEasingCurve::OutElastic};
    QObject::connect(geometry, &QPushButton::clicked, &window, [=] {
        geometry->setEnabled(false);
        group->setEnabled(false);
        QRect target = tile->geometry();
        const bool right = tile->x() < area->width() / 2;
        target.moveLeft(right ? area->width() - 112 : 12);
        target.setWidth(right ? 92 : 54);
        auto *motion = animate(tile, "geometry", tile->geometry(), target, 720,
                               easing.at(curves->currentIndex()));
        motion->setParent(tile);
        QObject::connect(motion, &QAbstractAnimation::finished, tile, [=] {
            geometry->setEnabled(true);
            group->setEnabled(true);
        });
        qInfo() << "[GEOM]" << curves->currentText();
        motion->start(QAbstractAnimation::DeleteWhenStopped);
    });
    QObject::connect(group, &QPushButton::clicked, &window, [=] {
        group->setEnabled(false);
        geometry->setEnabled(false);
        auto *sequence = new QSequentialAnimationGroup(area);
        auto *parallel = new QParallelAnimationGroup;
        const bool right = tile->x() < area->width() / 2;
        const auto curve = easing.at(curves->currentIndex());
        parallel->addAnimation(animate(tile, "pos", tile->pos(),
            QPoint(right ? area->width() - 112 : 12, 14), 720, curve));
        parallel->addAnimation(animate(tile, "size", tile->size(),
            QSize(right ? 92 : 54, 35), 720, curve));
        sequence->addAnimation(parallel);
        sequence->addPause(500);
        auto *back = new QParallelAnimationGroup;
        back->addAnimation(animate(tile, "pos",
            QPoint(right ? area->width() - 112 : 12, 14), tile->pos(), 620, curve));
        back->addAnimation(animate(tile, "size", QSize(right ? 92 : 54, 35),
                                   tile->size(), 620, curve));
        sequence->addAnimation(back);
        QObject::connect(sequence, &QAbstractAnimation::finished, group, [=] {
            geometry->setEnabled(true);
            group->setEnabled(true);
            qInfo() << "[GROUP] finished";
        });
        qInfo() << "[GROUP]" << curves->currentText();
        sequence->start(QAbstractAnimation::DeleteWhenStopped);
    });
    QObject::connect(notification, &QPushButton::clicked, &window, [&window, notification] {
        notification->setEnabled(false);
        auto *toast = new QLabel("  Данные обработаны  ", &window, Qt::ToolTip);
        toast->setStyleSheet("background: #234e75; color: white; padding: 10px;");
        toast->adjustSize();
        const QRect screen = window.screen()->availableGeometry();
        const QPoint end(screen.right() - toast->width() - 16, screen.bottom() - toast->height() - 22);
        toast->move(screen.right() + 1, end.y());
        toast->show();
        auto *sequence = new QSequentialAnimationGroup(toast);
        sequence->addAnimation(animate(toast, "pos", toast->pos(), end, 320, QEasingCurve::OutCubic));
        sequence->addPause(850);
        sequence->addAnimation(animate(toast, "windowOpacity", 1.0, 0.0, 300, QEasingCurve::InQuad));
        QObject::connect(sequence, &QAbstractAnimation::finished, toast, &QObject::deleteLater);
        QObject::connect(sequence, &QAbstractAnimation::finished, notification, [notification] {
            notification->setEnabled(true);
            qInfo() << "[NOTIFY] finished";
        });
        qInfo() << "[NOTIFY] start";
        sequence->start();
    });
    window.resize(420, 400);
    window.show();
    return app.exec();
}

#include "main.moc"
