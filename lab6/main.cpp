#include "canvas.h"
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QWidget window;
    window.setWindowTitle("Графический редактор");
    auto *root = new QVBoxLayout(&window);
    auto *tools = new QHBoxLayout;
    auto *kind = new QComboBox;
    kind->addItems({"Линия", "Прямоугольник", "Эллипс"});
    auto *color = new QPushButton("Цвет");
    auto *aa = new QCheckBox("Сглаживание");
    aa->setChecked(true);
    auto *clear = new QPushButton("Очистить");
    auto *count = new QLabel("Фигур: 0");
    auto *canvas = new Canvas;
    for (QWidget *widget : QList<QWidget *>{kind, color, aa, clear, count})
        tools->addWidget(widget);
    root->addLayout(tools);
    root->addWidget(canvas, 1);

    QObject::connect(kind, &QComboBox::currentIndexChanged, canvas, [canvas](int index) {
        canvas->setTool(static_cast<Canvas::Tool>(index));
    });
    QObject::connect(color, &QPushButton::clicked, &window, [&window, canvas, color] {
        const QColor selected = QColorDialog::getColor(Qt::blue, &window, "Цвет новых фигур");
        if (selected.isValid()) {
            canvas->setColor(selected);
            color->setText("Цвет: " + selected.name());
        }
    });
    QObject::connect(aa, &QCheckBox::toggled, canvas, &Canvas::setAntialiasing);
    QObject::connect(clear, &QPushButton::clicked, canvas, &Canvas::clear);
    QObject::connect(canvas, &Canvas::countChanged, count, [count](int number) {
        count->setText(QString("Фигур: %1").arg(number));
    });
    window.resize(680, 480);
    window.show();
    return app.exec();
}
