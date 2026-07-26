QT += core gui network widgets

CONFIG += c++11
TEMPLATE = app
TARGET = IPSwitcher

SOURCES += \
    main.cpp \
    mainwindow.cpp

HEADERS += \
    mainwindow.h \
    version.h

RESOURCES += \
    app.qrc

win32:RC_FILE = app.rc
win32:CONFIG -= embed_manifest_exe
