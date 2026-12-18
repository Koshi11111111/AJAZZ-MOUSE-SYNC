TEMPLATE = lib
CONFIG += plugin c++17 release
QT += core gui widgets

TARGET = OpenRGBMouseSyncPlugin
DESTDIR = $$PWD/build
OBJECTS_DIR = $$PWD/build/obj
MOC_DIR = $$PWD/build/moc

INCLUDEPATH += $$PWD/../sdk $$PWD/../sdk/RGBController

DEFINES += NOMINMAX
LIBS += hid.lib setupapi.lib user32.lib

HEADERS += OpenRGBMouseSyncPlugin.h
SOURCES += OpenRGBMouseSyncPlugin.cpp
DISTFILES += OpenRGBMouseSyncPlugin.json
