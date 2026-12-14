#include "estoque/stock_factory.hpp"
#include "estoque/in_memory_stock_service.hpp"

#include <memory>
#include <utility>

void StockServiceDeleter::operator()(StockService* service) const noexcept {
    delete service;
}

StockServicePtr createInMemoryStockService(StockPermissionCheck permissionCheck,
                                           const std::vector<InitialStockItem>& catalog,
                                           StockClockUtc clock) {
    std::unique_ptr<InMemoryStockService> service =
        std::make_unique<InMemoryStockService>(std::move(permissionCheck), std::move(clock));

    for (const InitialStockItem& item : catalog) {
        service->registerProduct(item.product, item.initialBalance);
    }

    return StockServicePtr{service.release()};
}
