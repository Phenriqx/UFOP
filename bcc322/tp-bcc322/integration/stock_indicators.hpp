#ifndef GI_STOCK_INDICATORS_HPP
#define GI_STOCK_INDICATORS_HPP

#include "inventory_controller.hpp"
#include "persistent_stock_service.hpp"

namespace gestao::integration {

inline gui::MovementSummary persistentMovementIndicators(const StockService& stock) {
    const MovementTotals totals = dynamic_cast<const PersistentStockService&>(stock).movementTotals();
    return {totals.receipts, totals.withdrawals, totals.adjustments, totals.total};
}

} // namespace gestao::integration

#endif
