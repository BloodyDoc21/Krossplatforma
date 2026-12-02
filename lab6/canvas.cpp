#include "canvas.h"
#include <QDebug>
#include <QMouseEvent>
#include <QPainter>

Canvas::Canvas(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(420, 300);
}

void Canvas::setTool(Tool tool) { tool_ = tool; }
void Canvas::setColor(const QColor &color) { color_ = color; }

void Canvas::setAntialiasing(bool enabled)
{
    antialiasing_ = enabled;
    qDebug() << "[AA]" << enabled;
    update();
}

void Canvas::clear()
{
    shapes_.clear();
    dragging_ = false;
    qDebug() << "[CLEAR]";
    emit countChanged(0);
    update();
}

// Восстанавливаем рисунок по данным при каждой перерисовке.
void Canvas::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::white);
    painter.setRenderHint(QPainter::Antialiasing, antialiasing_);
    for (const auto &shape : shapes_)
        draw(painter, shape);
    if (dragging_)
        draw(painter, preview_);
    qDebug() << "[PAINT] фигур:" << shapes_.size();
}

void Canvas::draw(QPainter &painter, const Shape &shape)
{
    painter.setPen(QPen(shape.color, 2));
    QColor fill = shape.color;
    fill.setAlpha(60);
    painter.setBrush(fill);
    const auto box = QRect(shape.start, shape.end).normalized();
    switch (shape.tool) {
    case Line: painter.drawLine(shape.start, shape.end); break;
    case Rectangle: painter.drawRect(box); break;
    case Ellipse: painter.drawEllipse(box); break;
    }
}

void Canvas::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    const auto point = event->position().toPoint();
    preview_ = {tool_, point, point, color_};
    dragging_ = true;
    qDebug() << "[MOUSE] press" << point;
    update();
}

void Canvas::mouseMoveEvent(QMouseEvent *event)
{
    if (!dragging_ || !(event->buttons() & Qt::LeftButton))
        return;
    preview_.end = event->position().toPoint();
    update();
}

void Canvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (!dragging_ || event->button() != Qt::LeftButton)
        return;
    preview_.end = event->position().toPoint();
    shapes_.append(preview_);
    dragging_ = false;
    qDebug() << "[MOUSE] release" << preview_.end;
    emit countChanged(shapes_.size());
    update();
}
