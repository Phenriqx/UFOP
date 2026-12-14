QT += widgets
CONFIG += c++17 release
CONFIG -= debug debug_and_release debug_and_release_target
TEMPLATE = app
DEFINES += GI_SHARED
INCLUDEPATH += $$PWD/../include $$PWD
DESTDIR = $$OUT_PWD
LIBS += -L$$quote($$PWD/../bin) -lgestao
unix:QMAKE_RPATHDIR += .

SOURCES += main_window.cpp inventory_controller.cpp demo_stock.cpp quote_controller.cpp quote_dialog.cpp
HEADERS += main_window.hpp inventory_controller.hpp demo_stock.hpp theme.hpp quote_controller.hpp quote_dialog.hpp
FORMS += main_window.ui quote_dialog.ui
SOURCES += physical_count_dialog.cpp
HEADERS += physical_count_dialog.hpp
FORMS += physical_count_dialog.ui
RESOURCES += resources.qrc

contains(CONFIG, gui_test) {
    QT += testlib
    CONFIG += console
    TARGET = gui_qt_test
    SOURCES += ../test/gui/qt_window_test.cpp
    OBJECTS_DIR = qt_test/obj
    MOC_DIR = qt_test/moc
    UI_DIR = qt_test/ui
    RCC_DIR = qt_test/rcc
} else {
    TARGET = gestao_gui
    SOURCES += main_qt.cpp
    OBJECTS_DIR = qt_gui/obj
    MOC_DIR = qt_gui/moc
    UI_DIR = qt_gui/ui
    RCC_DIR = qt_gui/rcc
}
