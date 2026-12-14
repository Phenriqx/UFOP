.DEFAULT_GOAL := build
CXX = g++
CC = gcc
DOXYGEN ?= doxygen
CPPFLAGS += -Iinclude
CXXFLAGS += -std=c++17 -Wall -Wextra -Wpedantic -pthread
LDLIBS += -pthread
SRC = $(filter-out src/main.cpp,$(wildcard src/*.cpp))
COMPILE = $(CXX) $(CPPFLAGS) $(CXXFLAGS)

# Comandos que mudam entre Windows e Linux.
ifeq ($(OS),Windows_NT)
# As rotinas Unicode existentes usam flags disponíveis a partir do Windows Vista.
CPPFLAGS += -DWINVER=0x0600 -D_WIN32_WINNT=0x0600
SHELL := cmd.exe
EXE = .exe
MKDIR = if not exist "$@" mkdir "$@"
run = .\bin\$(1)$(EXE)
LIB = bin/gestao.dll
SHARED = -Wl,--out-implib,bin/libgestao.dll.a
RPATH =
CLEAN = if exist bin del /Q bin\*.exe bin\*.dll bin\*.dll.a bin\*.o
else
SHELL := /bin/sh
EXE =
MKDIR = mkdir -p "$@"
run = ./bin/$(1)$(EXE)
LIB = bin/libgestao.so
SHARED = -fPIC
RPATH = -Wl,-rpath,'$$ORIGIN'
CLEAN = rm -f bin/app bin/*_testes bin/persistence_report_fixture bin/libgestao.so bin/libgestao_persistence.so bin/persistence_sqlite.o bin/persistence_adapter.o
endif

.PHONY: build run test test-all build_dll build_dll_app run_dll run_dll_tests docs clean \
        build_unit run_unit build_func run_func build_acceptance run_acceptance

bin:
	@$(MKDIR)

build: | bin
	$(COMPILE) src/*.cpp $(LDLIBS) -o bin/app$(EXE)

run: build
	$(call run,app)

# Cada suite tem seu proprio main; o main da aplicacao fica fora de SRC.
build_unit: | bin
	$(COMPILE) test/unit/*.cpp $(SRC) $(LDLIBS) -o bin/unit_testes$(EXE)

run_unit: build_unit
	$(call run,unit_testes)

build_func: | bin
	$(COMPILE) test/functional/*.cpp $(SRC) $(LDLIBS) -o bin/func_testes$(EXE)

run_func: build_func
	$(call run,func_testes)

build_acceptance: | bin
	$(COMPILE) test/acceptance/*.cpp $(SRC) $(LDLIBS) -o bin/acceptance_testes$(EXE)

run_acceptance: build_acceptance
	$(call run,acceptance_testes)

test: run_unit run_func run_acceptance test_persistence run_persistent_stock_test run_gui_logic_test

# Keep each suite's output and add a summary after success or at the first failure.
define run_test_stage
@echo $(MAKE) $(1)
+@$(MAKE) $(1) || (echo [FALHA] test-all interrompido no alvo $(1). Veja os detalhes acima. 1>&2 && exit 1)
endef

test-all:
	$(call run_test_stage,run_unit)
	$(call run_test_stage,run_func)
	$(call run_test_stage,run_acceptance)
	$(call run_test_stage,test_persistence)
	$(call run_test_stage,run_persistent_stock_test)
	$(call run_test_stage,run_gui_logic_test)
	$(call run_test_stage,run_dll_tests)
	$(call run_test_stage,run_gui_qt_test)
	$(call run_test_stage,run_persistent_gui_test)
	@echo [OK] test-all concluido. Todos os testes passaram.

build_dll: | bin
	$(COMPILE) -DGI_SHARED -DGI_BUILD -shared $(SHARED) $(SRC) $(LDLIBS) -o $(LIB)

build_dll_app: build_dll
	$(COMPILE) -DGI_SHARED src/main.cpp -Lbin -lgestao $(RPATH) $(LDLIBS) -o bin/app$(EXE)

run_dll: build_dll_app
	$(call run,app)

run_dll_tests: build_dll
	$(COMPILE) -DGI_SHARED test/acceptance/*.cpp -Lbin -lgestao $(RPATH) $(LDLIBS) -o bin/acceptance_dll_testes$(EXE)
	$(call run,acceptance_dll_testes)

docs:
	@dot -V
	$(DOXYGEN) Doxyfile

clean: clean_gui
	$(CLEAN)
	@$(PERSIST_PROCESS_CLEAN)

# A GUI Qt e os testes usam a biblioteca compartilhada, sem incorporar os fontes da API.
GUI_SRC = gui/inventory_controller.cpp gui/demo_stock.cpp gui/quote_controller.cpp
QMAKE ?= qmake6

.PHONY: build_gui run_gui build_gui_qt_test run_gui_qt_test clean_gui
build_gui: build_dll
	$(QMAKE) -o bin/Makefile.gui gui/gestao_gui.pro
	$(MAKE) -C bin -f Makefile.gui

run_gui: build_gui
	$(call run,gestao_gui)

build_gui_qt_test: build_dll
	$(QMAKE) -o bin/Makefile.gui_test "CONFIG+=gui_test" gui/gestao_gui.pro
	$(MAKE) -C bin -f Makefile.gui_test

run_gui_qt_test: build_gui_qt_test
	$(call run,gui_qt_test) -platform offscreen

# Limpa somente os artefatos gerados pelo qmake.
ifeq ($(OS),Windows_NT)
clean_gui:
	@if exist bin\qt_gui rmdir /S /Q bin\qt_gui
	@if exist bin\qt_test rmdir /S /Q bin\qt_test
	@if exist bin\Makefile.gui del /Q bin\Makefile.gui
	@if exist bin\Makefile.gui_test del /Q bin\Makefile.gui_test
	@if exist bin\gestao_gui.exe del /Q bin\gestao_gui.exe
	@if exist bin\gui_qt_test.exe del /Q bin\gui_qt_test.exe
else
clean_gui:
	rm -rf bin/qt_gui bin/qt_test bin/Makefile.gui bin/Makefile.gui_test bin/gestao_gui bin/gui_qt_test
endif

.PHONY: run_gui_logic_test
# Testa o controlador usando a mesma biblioteca compartilhada da GUI.
run_gui_logic_test: build_dll
	$(COMPILE) -DGI_SHARED test/gui/main.cpp $(GUI_SRC) -Lbin -lgestao $(RPATH) $(LDLIBS) -o bin/gui_logic_test$(EXE)
	$(call run,gui_logic_test)

include persistence/build.mk
include integration/build.mk
