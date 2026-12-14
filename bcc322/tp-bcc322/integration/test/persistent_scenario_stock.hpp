#ifndef GI_PERSISTENT_SCENARIO_STOCK_HPP
#define GI_PERSISTENT_SCENARIO_STOCK_HPP

#include "../persistent_stock_service.hpp"

#include <cmath>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <system_error>
#include <utility>

class ScenarioDatabase {
public:
    ScenarioDatabase()
        : folder_(std::filesystem::temp_directory_path() /
                  ("gi-rf01-" + std::to_string(std::random_device{}()))) {
        if (!std::filesystem::create_directory(folder_)) {
            throw std::runtime_error("Pasta de teste ja existe");
        }
    }

    ~ScenarioDatabase() {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
    }

    ScenarioDatabase(const ScenarioDatabase&) = delete;
    ScenarioDatabase& operator=(const ScenarioDatabase&) = delete;

    gestao::persistence::SqliteConfig config() const {
        return {(folder_ / "inventory.sqlite").u8string()};
    }

private:
    std::filesystem::path folder_;
};

class PersistentScenarioStock {
public:
    explicit PersistentScenarioStock(StockPermissionCheck permit)
        : service_(gestao::persistence::createSqliteFactory(database_.config()), std::move(permit)) {
    }

    OperationResult recordReceipt(const ReceiptData& data, const std::string& actor) {
        return service_.recordReceipt(data, actor);
    }

    OperationResult recordWithdrawal(const WithdrawalData& data, const std::string& actor) {
        return service_.recordWithdrawal(data, actor);
    }

    OperationResult adjustInventory(const AdjustmentData& data, const std::string& actor) {
        return service_.adjustInventory(data, actor);
    }

    QueryResult<StockPosition> query(const StockFilter& filter, const std::string& actor) const {
        return service_.query(filter, actor);
    }

    std::vector<StockMovement> history() const {
        return service_.history();
    }

    // Seed the scenario without generating a movement, as in the in-memory fixture.
    void registerProduct(const Product& product, double initialBalance) {
        const gestao::persistence::FactoryHandle factory =
            gestao::persistence::createSqliteFactory(database_.config());
        const gestao::persistence::UnitOfWorkHandle work = factory->createUnitOfWork();
        work->stock().add({product.code, product.name, product.unitOfMeasure, product.decimalPlaces,
                           std::llround(initialBalance * 1000), 0});
        work->commit();
    }

private:
    ScenarioDatabase database_;
    gestao::integration::PersistentStockService service_;
};

#endif
