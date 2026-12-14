# Incluído pelo Makefile raiz. Contratos e consumidores não incluem o driver.
PERSIST_FLAGS = -Ipersistence/include
PERSIST_SQLITE_FLAGS = $(PERSIST_FLAGS) -Ipersistence/vendor/sqlite
PERSIST_SRC = persistence/src/sqlite_persistence.cpp
PERSIST_HEADERS = $(wildcard persistence/include/gestao/persistence/*.hpp) persistence/src/validation.hpp \
                  include/quotes/quote_records.hpp include/inventory/physical_counts.hpp include/estoque/types.hpp
PERSIST_TEST_HEADERS = $(wildcard persistence/test/shared/*.hpp) $(wildcard persistence/test/*/*cases.hpp)
PERSIST_OBJECT = bin/persistence_sqlite.o
PERSIST_ADAPTER = bin/persistence_adapter.o
PERSIST_CONTRACT = persistence/test/contract/contract_cases.cpp
PERSIST_BUSINESS = persistence/test/functional/business_cases.cpp

ifeq ($(OS),Windows_NT)
PERSIST_LIB = bin/gestao_persistence.dll
PERSIST_SHARED = -Wl,--out-implib,bin/libgestao_persistence.dll.a
PERSIST_PIC =
PERSIST_PROCESS_CLEAN = if exist bin\persistence-process.sqlite* del /Q bin\persistence-process.sqlite*
else
PERSIST_LIB = bin/libgestao_persistence.so
PERSIST_SHARED = -fPIC
PERSIST_PIC = -fPIC
PERSIST_PROCESS_CLEAN = rm -f bin/persistence-process.sqlite bin/persistence-process.sqlite-wal bin/persistence-process.sqlite-shm
endif

.PHONY: build_persistence run_persistence build_persistence_dll run_persistence_dll test_persistence \
        run_persistence_unit run_persistence_contract run_persistence_integration \
        run_persistence_functional run_persistence_acceptance

$(PERSIST_OBJECT): persistence/vendor/sqlite/sqlite3.c persistence/vendor/sqlite/sqlite3.h | bin
	$(CC) $(CPPFLAGS) -std=c11 -O2 $(PERSIST_PIC) -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 -c $< -o $@

$(PERSIST_ADAPTER): $(PERSIST_SRC) $(PERSIST_HEADERS) persistence/vendor/sqlite/sqlite3.h | bin
	$(COMPILE) $(PERSIST_SQLITE_FLAGS) $(PERSIST_PIC) -c $(PERSIST_SRC) -o $@

# Unitários não possuem objetos do driver/adaptador no link.
bin/persistence_unit_testes$(EXE): persistence/test/unit/main.cpp $(PERSIST_HEADERS) $(PERSIST_TEST_HEADERS) | bin
	$(COMPILE) $(PERSIST_FLAGS) $< $(LDLIBS) -o $@

bin/persistence_contract_testes$(EXE): persistence/test/contract/main.cpp $(PERSIST_CONTRACT) $(PERSIST_HEADERS) $(PERSIST_TEST_HEADERS) $(PERSIST_ADAPTER) $(PERSIST_OBJECT)
	$(COMPILE) $(PERSIST_FLAGS) $< $(PERSIST_CONTRACT) $(PERSIST_ADAPTER) $(PERSIST_OBJECT) $(LDLIBS) -o $@

# Apenas integração acessa o driver para preparar esquemas e falhas reais.
bin/persistence_integration_testes$(EXE): persistence/test/integration/main.cpp $(PERSIST_HEADERS) $(PERSIST_TEST_HEADERS) $(PERSIST_ADAPTER) $(PERSIST_OBJECT)
	$(COMPILE) $(PERSIST_SQLITE_FLAGS) $< $(PERSIST_ADAPTER) $(PERSIST_OBJECT) $(LDLIBS) -o $@

bin/persistence_functional_testes$(EXE): persistence/test/functional/main.cpp $(PERSIST_BUSINESS) $(PERSIST_HEADERS) $(PERSIST_TEST_HEADERS) $(PERSIST_ADAPTER) $(PERSIST_OBJECT)
	$(COMPILE) $(PERSIST_FLAGS) $< $(PERSIST_BUSINESS) $(PERSIST_ADAPTER) $(PERSIST_OBJECT) $(LDLIBS) -o $@

bin/persistence_acceptance_testes$(EXE): persistence/test/acceptance/main.cpp $(PERSIST_HEADERS) $(PERSIST_TEST_HEADERS) $(PERSIST_ADAPTER) $(PERSIST_OBJECT)
	$(COMPILE) $(PERSIST_FLAGS) $< $(PERSIST_ADAPTER) $(PERSIST_OBJECT) $(LDLIBS) -o $@

build_persistence: $(foreach suite,unit contract integration functional acceptance,bin/persistence_$(suite)_testes$(EXE))

run_persistence_unit: bin/persistence_unit_testes$(EXE)
	$(call run,persistence_unit_testes)
run_persistence_contract: bin/persistence_contract_testes$(EXE)
	$(call run,persistence_contract_testes)
run_persistence_integration: bin/persistence_integration_testes$(EXE)
	$(call run,persistence_integration_testes)
run_persistence_functional: bin/persistence_functional_testes$(EXE)
	$(call run,persistence_functional_testes)
run_persistence_acceptance: bin/persistence_acceptance_testes$(EXE)
	$(call run,persistence_acceptance_testes)
	@$(PERSIST_PROCESS_CLEAN)
	$(call run,persistence_acceptance_testes) --seed bin/persistence-process.sqlite
	$(call run,persistence_acceptance_testes) --verify bin/persistence-process.sqlite
	@$(PERSIST_PROCESS_CLEAN)

run_persistence: run_persistence_unit run_persistence_contract run_persistence_integration run_persistence_functional run_persistence_acceptance

$(PERSIST_LIB): $(PERSIST_SRC) $(PERSIST_HEADERS) $(PERSIST_OBJECT)
	$(COMPILE) $(PERSIST_SQLITE_FLAGS) -DGI_PERSISTENCE_SHARED -DGI_PERSISTENCE_BUILD -shared $(PERSIST_SHARED) $(PERSIST_SRC) $(PERSIST_OBJECT) $(LDLIBS) -o $@

build_persistence_dll: $(PERSIST_LIB)

# Consumidor importa a DLL, sem fontes/objetos de produção ou SQLite.
bin/persistence_dll_testes$(EXE): persistence/test/dll/main.cpp $(PERSIST_CONTRACT) $(PERSIST_BUSINESS) $(PERSIST_TEST_HEADERS) $(PERSIST_HEADERS) $(PERSIST_LIB)
	$(COMPILE) $(PERSIST_FLAGS) -DGI_PERSISTENCE_SHARED $< $(PERSIST_CONTRACT) $(PERSIST_BUSINESS) -Lbin -lgestao_persistence $(RPATH) $(LDLIBS) -o $@

run_persistence_dll: bin/persistence_dll_testes$(EXE)
	$(call run,persistence_dll_testes)

test_persistence: run_persistence run_persistence_dll

# Fixture de diagnóstico do runner, sem driver; não integra os casos do produto.
.PHONY: build_persistence_report_fixture
build_persistence_report_fixture: bin/persistence_report_fixture$(EXE)
bin/persistence_report_fixture$(EXE): persistence/test/reporting/main.cpp $(PERSIST_TEST_HEADERS) $(PERSIST_HEADERS) | bin
	$(COMPILE) $(PERSIST_FLAGS) $< $(LDLIBS) -o $@
