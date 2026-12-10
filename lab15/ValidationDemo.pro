QT += widgets
CONFIG += c++17
TARGET = ValidationDemo
TEMPLATE = app
DEFINES += QT_MESSAGELOGCONTEXT
SOURCES += main.cpp
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
