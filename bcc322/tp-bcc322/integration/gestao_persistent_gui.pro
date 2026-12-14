QT += widgets
CONFIG += c++17 release
CONFIG -= debug debug_and_release debug_and_release_target
TEMPLATE = app
TARGET = gestao_persistent_gui
DEFINES += GI_SHARED GI_PERSISTENCE_SHARED

INCLUDEPATH += $$PWD $$PWD/../include $$PWD/../persistence/include $$PWD/../gui
DESTDIR = $$OUT_PWD
LIBS += -L$$quote($$PWD/../bin) -lgestao -lgestao_persistence
unix:QMAKE_RPATHDIR += .

SOURCES += main_qt.cpp persistent_stock_service.cpp
SOURCES += ../gui/main_window.cpp ../gui/inventory_controller.cpp
SOURCES += ../gui/quote_controller.cpp ../gui/quote_dialog.cpp
HEADERS += persistent_stock_service.hpp ../gui/main_window.hpp ../gui/inventory_controller.hpp
HEADERS += ../gui/quote_controller.hpp ../gui/quote_dialog.hpp ../gui/theme.hpp
FORMS += ../gui/main_window.ui ../gui/quote_dialog.ui
SOURCES += ../gui/physical_count_dialog.cpp
HEADERS += ../gui/physical_count_dialog.hpp
FORMS += ../gui/physical_count_dialog.ui
RESOURCES += ../gui/resources.qrc

OBJECTS_DIR = persistent_gui/obj
MOC_DIR = persistent_gui/moc
UI_DIR = persistent_gui/ui
RCC_DIR = persistent_gui/rcc
