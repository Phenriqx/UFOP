/** Ferramentas de teste sem banco ou adaptador concreto. */
#ifndef GI_PERSISTENCE_TEST_SUPPORT_HPP
#define GI_PERSISTENCE_TEST_SUPPORT_HPP
#include "gestao/persistence/contracts.hpp"
#include "junit_report.hpp"
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <utility>

namespace gp = gestao::persistence;
namespace pt {
inline void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
template <class Error, class Function> void expect(Function function) {
    bool caught = false;
    try {
        function();
    } catch (const Error&) {
        caught = true;
    }
    require(caught, "Excecao esperada nao foi produzida");
}
struct Test {
    const char* first;
    std::function<void()> second;
    const char* file = nullptr;
};
struct FactoryCase {
    const char* first;
    std::function<void(gp::PersistenceFactory&)> second;
    const char* file = nullptr;
};
/** Informa o nome do caso que falhou e calcula a contagem real da suite. */
inline int run(const char* suite, const std::vector<Test>& tests, const char* source) {
    std::size_t passed = 0;
    std::vector<ReportCase> results;
    for (const Test& test : tests) {
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        const char* file = source;
        if (test.file != nullptr) {
            file = test.file;
        }
        ReportCase result{test.first, file, 0, std::nullopt, false};
        try {
            test.second();
            ++passed;
            std::cout << "[OK] " << test.first << '\n';
        } catch (const std::exception& error) {
            std::cerr << "[FALHA] " << suite << " / " << test.first << ": " << error.what() << '\n';
            result.failure = error.what();
        } catch (...) {
            result.failure = "Excecao nao derivada de std::exception";
            result.unexpectedError = true;
            std::cerr << "[ERRO] " << suite << " / " << test.first << '\n';
        }
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        results.push_back(std::move(result));
    }
    if (const char* directory = std::getenv("GI_TEST_REPORT_DIR"); directory && *directory) {
        try {
            const std::string key = std::filesystem::path(source).parent_path().filename().string();
            writeJUnit(std::filesystem::u8path(directory) / (key + ".xml"), suite, results);
        } catch (const std::exception& error) {
            std::cerr << "Falha ao escrever JUnit: " << error.what() << '\n';
            return 1;
        }
    }
    std::cout << suite << ": " << passed << '/' << tests.size() << " aprovados\n";
    if (passed != tests.size()) {
        return 1;
    }

    return 0;
}
inline gp::StockRecord product(std::string code = "cimento") {
    return {std::move(code), u8"Cimento — construção 🚚", "saco", 0, 40000, 0};
}
inline gp::StockChange change(std::string id = "op-1", std::string code = "cimento", std::int64_t version = 0,
                              std::int64_t balance = 100000) {
    return {std::move(id), std::move(code),        version,     balance,      "receipt",
            "estoquista",  "2026-11-25T12:00:00Z", "NF '1523'", std::nullopt, std::nullopt};
}
inline void seed(gp::PersistenceFactory& factory) {
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    unit->stock().add(product());
    unit->commit();
}
inline gp::StockRecord read(gp::PersistenceFactory& factory, const std::string& code = "cimento") {
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    std::optional<gp::StockRecord> found = unit->stock().find(code);
    require(found.has_value(), "Produto deveria existir");
    return *found;
}
} // namespace pt
#endif
