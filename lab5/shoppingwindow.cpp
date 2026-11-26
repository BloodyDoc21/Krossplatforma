#include "shoppingwindow.h"
#include "listdelegate.h"

#include <QDebug>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QStringListModel>
#include <QVBoxLayout>

ShoppingWindow::ShoppingWindow(QWidget *parent)
    : QWidget(parent),
      model_(new QStringListModel({tr("Молоко"), tr("Хлеб"), tr("Яблоки")}, this)),
      view_(new QListView(this)),
      input_(new QLineEdit(this)),
      remove_(new QPushButton(tr("Удалить выделенное"), this)),
      clear_(new QPushButton(tr("Очистить"), this)),
      status_(new QLabel(this))
{
    setWindowTitle(tr("Менеджер списка покупок"));
    resize(520, 360);

    view_->setModel(model_);
    view_->setItemDelegate(new ListDelegate(view_));
    view_->setSelectionMode(QAbstractItemView::SingleSelection);
    view_->setEditTriggers(QAbstractItemView::DoubleClicked);
    input_->setPlaceholderText(tr("Название покупки"));
    auto *add = new QPushButton(tr("Добавить"), this);

    auto *root = new QVBoxLayout(this);
    auto *entry = new QHBoxLayout;
    entry->addWidget(input_, 1);
    entry->addWidget(add);
    root->addLayout(entry);
    root->addWidget(view_, 1);
    auto *actions = new QHBoxLayout;
    actions->addWidget(remove_);
    actions->addWidget(clear_);
    actions->addStretch();
    root->addLayout(actions);
    root->addWidget(status_);

    connect(add, &QPushButton::clicked, this, &ShoppingWindow::addPurchase);
    connect(input_, &QLineEdit::returnPressed, this, &ShoppingWindow::addPurchase);
    connect(remove_, &QPushButton::clicked, this, &ShoppingWindow::removeSelected);
    connect(clear_, &QPushButton::clicked, this, &ShoppingWindow::clearPurchases);
    connect(view_->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &ShoppingWindow::updateStatus);
    connect(model_, &QStringListModel::rowsInserted, this, &ShoppingWindow::updateStatus);
    connect(model_, &QStringListModel::rowsRemoved, this, &ShoppingWindow::updateStatus);
    connect(model_, &QStringListModel::modelReset, this, &ShoppingWindow::updateStatus);
    connect(model_, &QStringListModel::dataChanged, this, [](const QModelIndex &first) {
        qDebug() << "[MODEL] dataChanged" << first.row();
    });

    updateStatus();
    input_->setFocus();
}

void ShoppingWindow::addPurchase()
{
    const QString text = input_->text().trimmed();
    if (text.isEmpty())
        return;

    const int row = model_->rowCount();
    if (model_->insertRow(row)) {
        model_->setData(model_->index(row, 0), text, Qt::EditRole);
        input_->clear();
        input_->setFocus();
        qDebug() << "[CRUD] add" << row << text;
    }
}

void ShoppingWindow::removeSelected()
{
    const auto selection = view_->selectionModel()->selectedIndexes();
    if (!selection.isEmpty()) {
        const int row = selection.first().row();
        if (model_->removeRow(row))
            qDebug() << "[CRUD] remove" << row;
    }
}

void ShoppingWindow::clearPurchases()
{
    model_->setStringList({});
    qDebug() << "[CRUD] clear";
}

void ShoppingWindow::updateStatus()
{
    const bool selected = view_->selectionModel()->hasSelection();
    status_->setText(tr("Элементов в модели: %1 | Выделение: %2")
                         .arg(model_->rowCount()).arg(selected ? tr("есть") : tr("нет")));
    remove_->setEnabled(selected);
    clear_->setEnabled(model_->rowCount() > 0);
}
