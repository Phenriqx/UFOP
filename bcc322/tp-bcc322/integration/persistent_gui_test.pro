include(gestao_persistent_gui.pro)

QT += testlib
CONFIG += console
TARGET = persistent_gui_test
SOURCES -= main_qt.cpp
SOURCES += test/persistent_gui_test.cpp
OBJECTS_DIR = persistent_gui_test_build/obj
MOC_DIR = persistent_gui_test_build/moc
UI_DIR = persistent_gui_test_build/ui
RCC_DIR = persistent_gui_test_build/rcc
