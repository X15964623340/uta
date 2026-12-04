QT += core gui quick quickcontrols2 multimedia testlib
CONFIG += c++17 testcase
TARGET = uta_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/annotate.h ../src/backend.h ../src/lyrics.h ../src/recorder.h ../src/song.h ../src/stt.h ../src/alignments.h ../src/annotations.h ../src/theme.h ../src/translator.h ../src/voice.h

SOURCES += uta_tests.cpp \
    ../src/annotate.cpp \
    ../src/backend.cpp \
    ../src/lyrics.cpp \
    ../src/recorder.cpp ../src/song.cpp ../src/stt.cpp \
    ../src/alignments.cpp ../src/annotations.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp \
    ../src/voice.cpp

RESOURCES += ../src/resources.qrc
