#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QStringListModel;

class ShoppingWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ShoppingWindow(QWidget *parent = nullptr);

private slots:
    void addPurchase();
    void removeSelected();
    void clearPurchases();
    void updateStatus();

private:
    QStringListModel *model_;
    QListView *view_;
    QLineEdit *input_;
    QPushButton *remove_;
    QPushButton *clear_;
    QLabel *status_;
};
