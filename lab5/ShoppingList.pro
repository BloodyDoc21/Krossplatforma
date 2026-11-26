QT = core gui widgets
CONFIG += c++17 console warn_on
CONFIG -= app_bundle
TARGET = ShoppingList
SOURCES += main.cpp shoppingwindow.cpp listdelegate.cpp
HEADERS += shoppingwindow.h listdelegate.h
