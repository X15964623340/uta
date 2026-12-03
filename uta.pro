QT += core gui qml quick multimedia

CONFIG += c++17 release
TARGET = uta
TEMPLATE = app

HEADERS += \
    src/annotate.h \
    src/annotations.h \
    src/backend.h \
    src/lyrics.h \
    src/song.h \
    src/theme.h \
    src/translator.h \
    src/voice.h

SOURCES += \
    src/main.cpp \
    src/annotate.cpp \
    src/annotations.cpp \
    src/backend.cpp \
    src/lyrics.cpp \
    src/song.cpp \
    src/theme.cpp \
    src/translator.cpp \
    src/voice.cpp

RESOURCES += src/resources.qrc
