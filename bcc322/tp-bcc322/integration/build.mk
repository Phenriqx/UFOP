INTEGRATION_FLAGS = -Iintegration -Ipersistence/include

.PHONY: build_persistent_gui run_persistent_gui build_persistent_gui_test \
        run_persistent_gui_test run_persistent_stock_test clean_persistent_gui

bin/persistent_stock_test$(EXE): integration/test/persistent_stock_test.cpp \
        integration/test/persistent_scenario_stock.hpp test/acceptance/scenarios.cpp \
        test/acceptance/scenarios.hpp test/shared/test_support.hpp \
        integration/persistent_stock_service.cpp integration/persistent_stock_service.hpp \
        $(PERSIST_LIB) build_dll | bin
	$(COMPILE) $(INTEGRATION_FLAGS) -DGI_SHARED -DGI_PERSISTENCE_SHARED -DGI_TEST_PERSISTENT_RF01 \
		integration/test/persistent_stock_test.cpp integration/persistent_stock_service.cpp test/acceptance/scenarios.cpp \
		-Lbin -lgestao -lgestao_persistence $(RPATH) $(LDLIBS) -o $@

run_persistent_stock_test: bin/persistent_stock_test$(EXE)
	$(call run,persistent_stock_test)

build_persistent_gui: build_dll build_persistence_dll
	$(QMAKE) -o bin/Makefile.persistent_gui integration/gestao_persistent_gui.pro
	$(MAKE) -C bin -f Makefile.persistent_gui

run_persistent_gui: build_persistent_gui
	$(call run,gestao_persistent_gui)

build_persistent_gui_test: build_dll build_persistence_dll
	$(QMAKE) -o bin/Makefile.persistent_gui_test integration/persistent_gui_test.pro
	$(MAKE) -C bin -f Makefile.persistent_gui_test

run_persistent_gui_test: build_persistent_gui_test
	$(call run,persistent_gui_test) -platform offscreen

ifeq ($(OS),Windows_NT)
clean_persistent_gui:
	@if exist bin\persistent_gui rmdir /S /Q bin\persistent_gui
	@if exist bin\persistent_gui_test_build rmdir /S /Q bin\persistent_gui_test_build
	@if exist bin\Makefile.persistent_gui del /Q bin\Makefile.persistent_gui
	@if exist bin\Makefile.persistent_gui_test del /Q bin\Makefile.persistent_gui_test
else
clean_persistent_gui:
	rm -rf bin/persistent_gui bin/persistent_gui_test_build bin/Makefile.persistent_gui bin/Makefile.persistent_gui_test
	@if [ -d bin/persistent_gui_test ]; then rm -rf bin/persistent_gui_test; fi
endif

clean: clean_persistent_gui
