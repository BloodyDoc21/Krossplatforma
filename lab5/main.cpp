#include "shoppingwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    ShoppingWindow window;
    window.show();
    return app.exec();
}
