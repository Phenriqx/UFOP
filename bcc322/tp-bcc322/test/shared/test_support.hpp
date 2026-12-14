#ifndef GI_TEST_SUPPORT_HPP
#define GI_TEST_SUPPORT_HPP

#if defined(GI_TEST_PERSISTENT_RF01)
#include "../../integration/test/persistent_scenario_stock.hpp"
#else
#include "estoque/in_memory_stock_service.hpp"
#endif

#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

inline void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Service> struct StockFixture {
    Service inMemoryStock;
    double initial;
    std::string code;

    explicit StockFixture(double initialBalance = 40, std::string id = "cimento-cp2")
        : inMemoryStock([](const std::string& user, StockAction action) {
              if (action == StockAction::Query) {
                  return user == "leitor" || user == "estoquista" || user == "gestor";
              }
              if (action == StockAction::Adjustment) {
                  return user == "gestor";
              }
              return user == "estoquista";
          }),
          initial(initialBalance), code(std::move(id)) {
        const bool internalUse = code == "material-interno";
        std::string productName = "Cimento CP-II";
        std::string unit = "saco";
        if (internalUse) {
            productName = "Material interno";
            unit = "unidade";
        }

        inMemoryStock.registerProduct({code, productName, unit, 0}, initial);
    }

    double balance() const {
        const QueryResult<StockPosition> result = inMemoryStock.query({code, ""}, "leitor");
        check(result.status == QueryStatus::SUCCESS && result.items.size() == 1, "consulta do saldo");
        return result.items.at(0).recordedBalance;
    }

    void fail(const OperationResult& result, OperationStatus expected) const {
        check(!result.success && result.status == expected, "situacao de recusa");
        check(!result.previousBalance && !result.newBalance && !result.movementId,
              "recusa nao deve expor saldos/id");
        check(balance() == initial && inMemoryStock.history().empty(), "recusa alterou estado");
    }

    void queryResult(QueryStatus expected, const StockFilter& filter, std::size_t size = 0,
                     const std::string& user = "leitor") const {
        const QueryResult<StockPosition> result = inMemoryStock.query(filter, user);
        check(result.status == expected && result.items.size() == size, "situacao/itens da consulta");
        check(balance() == initial && inMemoryStock.history().empty(), "consulta alterou estoque");
    }

    void success(const OperationResult& result, double newBalance, double difference) const {
        check(result.success && result.status == OperationStatus::SUCCESS, "operacao deveria ter sucesso");
        check(result.previousBalance == initial && result.newBalance == newBalance && result.movementId,
              "retorno de sucesso");
        check(balance() == newBalance, "saldo resultante");

        const std::vector<StockMovement> history = inMemoryStock.history();
        check(history.size() == 1, "quantidade de movimentos");
        const StockMovement& movement = history.front();
        check(movement.difference == difference && movement.previousBalance == initial &&
                  movement.newBalance == newBalance && movement.id == *result.movementId &&
                  movement.code == code && !movement.reference.empty() && !movement.actor.empty() &&
                  movement.utcTimestamp.size() == 20 && movement.utcTimestamp.back() == 'Z',
              "auditoria incompleta");
    }
};

#if defined(GI_TEST_PERSISTENT_RF01)
using TestFixtureBase = StockFixture<PersistentScenarioStock>;
#else
using TestFixtureBase = StockFixture<InMemoryStockService>;
#endif
struct TestFixture : TestFixtureBase {
    using TestFixtureBase::TestFixtureBase;
};

#endif // GI_TEST_SUPPORT_HPP
