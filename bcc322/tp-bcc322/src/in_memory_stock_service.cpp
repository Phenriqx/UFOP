#include "estoque/in_memory_stock_service.hpp"
#include "estoque/stock_rules.hpp"
#include "estoque/withdrawal_rule_group.hpp"
#include "stock_validation.hpp"

#include <cstdint>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace rf01 = detail::rf01;

namespace {

OperationResult reject(OperationStatus status) noexcept {
    return {false, status, {}, {}, {}};
}

} // namespace

class InMemoryStockService::Body final : public detail::ReferenceCountedBody {
public:
    Body(PermissionCheck permissionCheck, ClockUtc clock);
    void registerProduct(const Product& product, double initialBalance);
    OperationResult recordReceipt(const ReceiptData& data, const std::string& actor);
    OperationResult recordWithdrawal(const WithdrawalData& data, const std::string& actor);
    OperationResult adjustInventory(const AdjustmentData& data, const std::string& actor);
    QueryResult<StockPosition> query(const StockFilter& filter, const std::string& actor) const;
    void addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule);
    std::vector<StockMovement> history() const;

private:
    struct Item {
        Product product;
        std::int64_t balance = 0; // Balance in thousandths.
    };

    OperationResult recordMovement(Item& item, MovementType type, const std::string& actor,
                                   rf01::MovementDecision decision);

    PermissionCheck permissionCheck_;
    ClockUtc clock_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, Item> items_;
    std::vector<StockMovement> history_;
    std::shared_ptr<const WithdrawalRuleGroup> withdrawalRules_;
    std::uint64_t nextId_ = 1;
};

InMemoryStockService::InMemoryStockService(PermissionCheck permissionCheck, ClockUtc clock)
    : body_(std::in_place, std::move(permissionCheck), std::move(clock)) {
}

InMemoryStockService::~InMemoryStockService() = default;

void InMemoryStockService::registerProduct(const Product& product, double initialBalance) {
    body_->registerProduct(product, initialBalance);
}

OperationResult InMemoryStockService::recordReceipt(const ReceiptData& data, const std::string& actor) {
    return body_->recordReceipt(data, actor);
}

OperationResult InMemoryStockService::recordWithdrawal(const WithdrawalData& data, const std::string& actor) {
    return body_->recordWithdrawal(data, actor);
}

OperationResult InMemoryStockService::adjustInventory(const AdjustmentData& data, const std::string& actor) {
    return body_->adjustInventory(data, actor);
}

QueryResult<StockPosition> InMemoryStockService::query(const StockFilter& filter,
                                                       const std::string& actor) const {
    return body_->query(filter, actor);
}

void InMemoryStockService::addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule) {
    body_->addWithdrawalRule(std::move(rule));
}

std::vector<StockMovement> InMemoryStockService::history() const {
    return body_->history();
}

InMemoryStockService::Body::Body(PermissionCheck permissionCheck, ClockUtc clock)
    : permissionCheck_(std::move(permissionCheck)), clock_(std::move(clock)) {
    if (!clock_) {
        clock_ = detail::currentUtcTimestamp;
    }

    if (!permissionCheck_) {
        throw std::invalid_argument("Verificacao de permissao obrigatoria");
    }
}

void InMemoryStockService::Body::registerProduct(const Product& product, double initialBalance) {
    Product normalized = rf01::normalizeProduct(product);
    const std::optional<std::int64_t> balance = detail::quantity(initialBalance, product.decimalPlaces);
    if (!balance) {
        throw std::invalid_argument("Saldo inicial invalido para a unidade");
    }

    const std::string code = normalized.code;
    std::lock_guard<std::mutex> stockLock(mutex_);
    if (!items_.emplace(code, Item{std::move(normalized), *balance}).second) {
        throw std::invalid_argument("Codigo duplicado");
    }
}

OperationResult InMemoryStockService::Body::recordMovement(Item& item, MovementType type,
                                                           const std::string& actor,
                                                           rf01::MovementDecision decision) {
    OperationResult result = rf01::movementResult(decision, item.balance);
    if (decision.status != OperationStatus::SUCCESS) {
        return result;
    }
    // Prepares the movement record under the mutex before updating state.
    static_assert(std::is_nothrow_move_constructible<StockMovement>::value);
    static_assert(std::is_nothrow_move_constructible<OperationResult>::value);

    if (nextId_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Identificadores de movimentacao esgotados");
    }

    const std::string timestamp = rf01::movementTimestamp(clock_);
    result.movementId = "MOV-" + std::to_string(nextId_);
    const std::int64_t newBalance = decision.newBalance;
    const std::int64_t previousBalance = item.balance;
    StockMovement movement{*result.movementId,
                           item.product.code,
                           type,
                           detail::toUnits(newBalance - previousBalance),
                           detail::toUnits(previousBalance),
                           detail::toUnits(newBalance),
                           actor,
                           timestamp,
                           std::move(decision.reference),
                           std::move(decision.justification),
                           decision.purpose};

    history_.push_back(std::move(movement));
    item.balance = newBalance;
    ++nextId_;

    return result;
}

OperationResult InMemoryStockService::Body::recordReceipt(const ReceiptData& data, const std::string& actor) {
    if (!rf01::authorize(permissionCheck_, actor, StockAction::Receipt)) {
        return reject(OperationStatus::ACCESS_DENIED);
    }

    const RequiredStockCode code = validateRequiredStockCode(data.code);
    if (code.error) {
        return reject(*code.error);
    }

    std::lock_guard<std::mutex> stockLock(mutex_);
    const std::unordered_map<std::string, Item>::iterator it = items_.find(*code.value);
    if (it == items_.end()) {
        return reject(OperationStatus::CODE_NOT_FOUND);
    }

    Item& item = it->second;
    return recordMovement(item, MovementType::Receipt, actor,
                          rf01::receipt(data, item.product.decimalPlaces, item.balance));
}

OperationResult InMemoryStockService::Body::recordWithdrawal(const WithdrawalData& data,
                                                             const std::string& actor) {
    if (!rf01::authorize(permissionCheck_, actor, StockAction::Withdrawal)) {
        return reject(OperationStatus::ACCESS_DENIED);
    }

    const RequiredStockCode code = validateRequiredStockCode(data.code);
    if (code.error) {
        return reject(*code.error);
    }

    // A retired snapshot may release many rule pointers. Unlock before destroying it.
    std::shared_ptr<const WithdrawalRuleGroup> rules;
    std::unique_lock<std::mutex> stockLock(mutex_);
    std::unordered_map<std::string, Item>::iterator it = items_.find(*code.value);
    if (it == items_.end()) {
        return reject(OperationStatus::CODE_NOT_FOUND);
    }

    const rf01::WithdrawalCheck prepared =
        rf01::prepareWithdrawal(data, *code.value, it->second.product.decimalPlaces, it->second.balance);
    if (prepared.status != OperationStatus::SUCCESS) {
        return reject(prepared.status);
    }

    // Keeps the captured group alive while rules run outside the lock and may query the inventory.
    rules = withdrawalRules_;
    stockLock.unlock();
    const bool allowed = !rules || rules->allows(*prepared.normalized);
    stockLock.lock();

    // Rechecks the balance, which may have changed while rules were running.
    Item& item = items_.find(*code.value)->second;
    return recordMovement(item, MovementType::Withdrawal, actor,
                          rf01::finishWithdrawal(prepared, item.balance, allowed));
}

OperationResult InMemoryStockService::Body::adjustInventory(const AdjustmentData& data,
                                                            const std::string& actor) {
    if (!rf01::authorize(permissionCheck_, actor, StockAction::Adjustment)) {
        return reject(OperationStatus::ACCESS_DENIED);
    }

    const RequiredStockCode code = validateRequiredStockCode(data.code);
    if (code.error) {
        return reject(*code.error);
    }

    std::lock_guard<std::mutex> stockLock(mutex_);
    const std::unordered_map<std::string, Item>::iterator it = items_.find(*code.value);
    if (it == items_.end()) {
        return reject(OperationStatus::CODE_NOT_FOUND);
    }

    Item& item = it->second;
    return recordMovement(item, MovementType::Adjustment, actor,
                          rf01::adjustment(data, item.product.decimalPlaces, item.balance));
}

QueryResult<StockPosition> InMemoryStockService::Body::query(const StockFilter& filter,
                                                             const std::string& actor) const {
    if (!rf01::authorize(permissionCheck_, actor, StockAction::Query)) {
        return {QueryStatus::ACCESS_DENIED, {}};
    }

    const rf01::QueryFilter prepared = rf01::prepareQuery(filter);
    if (prepared.status != QueryStatus::SUCCESS) {
        return {prepared.status, {}};
    }

    std::vector<StockPosition> matches;

    {
        std::lock_guard<std::mutex> stockLock(mutex_);
        if (!prepared.code.empty()) {
            const std::unordered_map<std::string, Item>::const_iterator it = items_.find(prepared.code);
            if (it != items_.end()) {
                rf01::appendMatchingPosition(prepared, it->second.product, it->second.balance, matches);
            }
        } else {
            for (const std::pair<const std::string, Item>& entry : items_) {
                rf01::appendMatchingPosition(prepared, entry.second.product, entry.second.balance, matches);
            }
        }
    }

    return rf01::queryResult(std::move(matches));
}

void InMemoryStockService::Body::addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule) {
    WithdrawalRuleGroup::requireRule(rule);
    std::lock_guard<std::mutex> stockLock(mutex_);

    // Publish only after construction succeeds. Pending withdrawals keep their original group.
    withdrawalRules_ = WithdrawalRuleGroup::withAddedRule(withdrawalRules_.get(), rule);
}

std::vector<StockMovement> InMemoryStockService::Body::history() const {
    std::lock_guard<std::mutex> stockLock(mutex_);
    return history_;
}
