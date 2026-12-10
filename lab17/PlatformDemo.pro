QT += widgets svg
CONFIG += c++17 console
TARGET = PlatformDemo
SOURCES += main.cpp
RESOURCES += resources.qrc
linux {
  QT += dbus
  DEFINES += USE_DBUS_NOTIFICATIONS
}
win32-msvc*: QMAKE_CXXFLAGS += /utf-8
