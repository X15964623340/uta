QT += core gui qml quick multimedia

CONFIG += c++17 release
TARGET = uta
TEMPLATE = app

HEADERS += \
    src/annotate.h \
    src/alignments.h \
    src/annotations.h \
    src/backend.h \
    src/lyrics.h \
    src/recorder.h \
    src/song.h \
    src/stt.h \
    src/theme.h \
    src/translator.h \
    src/voice.h

SOURCES += \
    src/main.cpp \
    src/annotate.cpp \
    src/alignments.cpp \
    src/annotations.cpp \
    src/backend.cpp \
    src/lyrics.cpp \
    src/recorder.cpp \
    src/song.cpp \
    src/stt.cpp \
    src/theme.cpp \
    src/translator.cpp \
    src/voice.cpp

RESOURCES += src/resources.qrc
