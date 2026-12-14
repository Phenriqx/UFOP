// Testes puros: este executável não compila nem vincula SQLite ou o adaptador.
#include "../shared/test_support.hpp"
#include "../../src/validation.hpp"
#include <limits>

using namespace pt;
namespace detail = gp::detail;
namespace {
void configurationBoundaries() {
    detail::validateConfig({u8"dados/estoque-ação.sqlite", 0});
    expect<gp::ContractError>([] {
        detail::validateConfig({""});
    });
    expect<gp::ContractError>([] {
        detail::validateConfig({":memory:"});
    });
    expect<gp::ContractError>([] {
        detail::validateConfig({std::string("db\0other", 8)});
    });
    expect<gp::ContractError>([] {
        detail::validateConfig({"db", -1});
    });
}
void paginationBoundaries() {
    detail::validatePage({1, 0});
    detail::validatePage({1000, 12});
    for (const gp::Page page : {gp::Page{0, 0}, gp::Page{1001, 0}, gp::Page{1, -1}}) {
        expect<gp::ContractError>([&] {
            detail::validatePage(page);
        });
    }
}
void metadataBoundaries() {
    gp::StockRecord stock = product();
    stock.unit = "litro";
    stock.decimalPlaces = 2;
    detail::validateMetadata(stock); // Unidade comercial nova não requer novo driver.
    for (int field = 0; field < 5; ++field) {
        gp::StockRecord invalid = stock;
        if (field == 0) {
            invalid.code.clear();
        }
        if (field == 1) {
            invalid.name.clear();
        }
        if (field == 2) {
            invalid.unit.clear();
        }
        if (field == 3) {
            invalid.decimalPlaces = -1;
        }
        if (field == 4) {
            invalid.decimalPlaces = 4;
        }
        expect<gp::ConstraintError>([&] {
            detail::validateMetadata(invalid);
        });
    }
}
void initialStateBoundaries() {
    gp::StockRecord stock = product();
    stock.balance = 0;
    detail::validateInitialStock(stock);
    stock.balance = std::numeric_limits<std::int64_t>::max();
    detail::validateInitialStock(stock);
    stock.balance = -1;
    expect<gp::ConstraintError>([&] {
        detail::validateInitialStock(stock);
    });
    stock.balance = 0;
    stock.version = 1;
    expect<gp::ConstraintError>([&] {
        detail::validateInitialStock(stock);
    });
}
void versionBoundaries() {
    detail::validateVersion(0);
    detail::validateVersion(std::numeric_limits<std::int64_t>::max() - 1);
    expect<gp::ConstraintError>([] {
        detail::validateVersion(-1);
    });
    expect<gp::ConstraintError>([] {
        detail::validateVersion(std::numeric_limits<std::int64_t>::max());
    });
}
void changeStructure() {
    gp::StockChange valid = change();
    valid.kind = "novo-tipo";
    valid.reference.clear();
    valid.justification.reset();
    detail::validateChange(valid);
    for (int field = 0; field < 6; ++field) {
        gp::StockChange invalid = valid;
        if (field == 0) {
            invalid.operationId.clear();
        }
        if (field == 1) {
            invalid.newBalance = -1;
        }
        if (field == 2) {
            invalid.kind.clear();
        }
        if (field == 3) {
            invalid.actor.clear();
        }
        if (field == 4) {
            invalid.utcTimestamp.clear();
        }
        if (field == 5) {
            invalid.expectedVersion = -1;
        }
        expect<gp::ConstraintError>([&] {
            detail::validateChange(invalid);
        });
    }
}
void moduleOwnedLifetime() {
    struct Resource {
        int& destructions;
        void destroy() noexcept {
            ++destructions;
            delete this;
        }
    };
    int destructions = 0;
    {
        std::unique_ptr<Resource, gp::ModuleDeleter> first(new Resource{destructions});
        std::unique_ptr<Resource, gp::ModuleDeleter> second = std::move(first);
        require(!first && destructions == 0, "Transferencia de propriedade destruiu objeto");
    }
    require(destructions == 1, "Deleter deve invocar destroy exatamente uma vez");
    gp::ModuleDeleter{}(static_cast<Resource*>(nullptr));
}
void junitSerialization() {
    require(xmlEscape("<&\"'\n\t\x01") == "&lt;&amp;&quot;&apos;&#10;&#9;",
            "Relatorio deve escapar XML e remover controles invalidos");
    const std::string xml =
        renderJUnit("suite & teste", {{"sucesso", "unit/main.cpp", 0.25, std::nullopt, false},
                                      {"falha", "unit/main.cpp", 0.5, std::string("a < b & c"), false},
                                      {"erro", "unit/main.cpp", 0.0, std::string(""), true}});
    require(xml.find("failures=\"1\" errors=\"1\"") != std::string::npos &&
                xml.find("time=\"0.750000000\"") != std::string::npos &&
                xml.find("<failure>a &lt; b &amp; c</failure>") != std::string::npos &&
                xml.find("<error></error>") != std::string::npos &&
                xml.find("file=\"unit/main.cpp\"") != std::string::npos,
            "JUnit deve preservar tempos, arquivos e diferentes resultados");
}
} // namespace
int main() {
    return run("Unitarios",
               {{"configuracao sem I/O", configurationBoundaries},
                {"limites de paginacao", paginationBoundaries},
                {"estrutura dos metadados", metadataBoundaries},
                {"saldo e versao iniciais", initialStateBoundaries},
                {"incremento seguro da versao", versionBoundaries},
                {"estrutura sem politica comercial", changeStructure},
                {"propriedade do objeto no modulo", moduleOwnedLifetime},
                {"serializacao de relatorios JUnit", junitSerialization}},
               __FILE__);
}
