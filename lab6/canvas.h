#pragma once
#include <QColor>
#include <QList>
#include <QWidget>

class QPainter;

class Canvas : public QWidget
{
    Q_OBJECT
public:
    enum Tool { Line, Rectangle, Ellipse };
    explicit Canvas(QWidget *parent = nullptr);
    void setTool(Tool tool);
    void setColor(const QColor &color);
    void setAntialiasing(bool enabled);
    void clear();

signals:
    void countChanged(int count);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct Shape { Tool tool; QPoint start; QPoint end; QColor color; };
    static void draw(QPainter &painter, const Shape &shape);
    QList<Shape> shapes_;
    Shape preview_{};
    Tool tool_ = Line;
    QColor color_ = Qt::blue;
    bool dragging_ = false;
    bool antialiasing_ = true;
};
