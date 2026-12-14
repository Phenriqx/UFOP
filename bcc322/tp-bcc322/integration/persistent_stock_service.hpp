#ifndef GI_PERSISTENT_STOCK_SERVICE_HPP
#define GI_PERSISTENT_STOCK_SERVICE_HPP

#include "estoque/stock_factory.hpp"
#include "estoque/stock_rules.hpp"
#include "gestao/persistence/sqlite_factory.hpp"

#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <vector>

namespace gestao::integration {

struct MovementTotals {
    std::size_t receipts = 0;
    std::size_t withdrawals = 0;
    std::size_t adjustments = 0;
    std::size_t total = 0;
};

/** Adapta o contrato RF01 existente a unidades de trabalho persistentes.
 * A fábrica e a DLL de persistência devem permanecer vivas durante o serviço.
 */
class PersistentStockService final : public StockService {
public:
    PersistentStockService(persistence::FactoryHandle storage, StockPermissionCheck permissionCheck,
                           StockClockUtc clock = {});

    OperationResult recordReceipt(const ReceiptData& data, const std::string& actor) override;
    OperationResult recordWithdrawal(const WithdrawalData& data, const std::string& actor) override;
    OperationResult adjustInventory(const AdjustmentData& data, const std::string& actor) override;
    QueryResult<StockPosition> query(const StockFilter& filter, const std::string& actor) const override;
    void addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule) override;

    void registerProduct(const Product& product);
    std::vector<StockMovement> history() const;
    QueryResult<StockMovement> historyPage(const std::string& code, const std::string& actor,
                                          persistence::Page page) const;
    MovementTotals movementTotals() const;

private:
    struct MovementRequest {
        std::string code;
        std::string actor;
        MovementType type;
        double quantity;
        std::string reference;
        std::optional<WithdrawalPurpose> purpose;

        bool operator==(const MovementRequest& other) const;
        std::string key() const;
    };

    struct PendingMovement {
        MovementRequest request;
        persistence::MovementRecord saved;
        OperationResult result;
        bool confirmed = false;
    };

    OperationResult record(
        const MovementRequest& request, StockAction action,
        const std::function<::detail::rf01::MovementDecision(const persistence::StockRecord&)>& evaluate);
    bool isCommitted(const persistence::MovementRecord& saved) const;
    void acknowledgeMovement(std::int64_t movementId) const;
    OperationResult finishCommitted(std::list<PendingMovement>::iterator pending);
    // Both the recovery lookup and the write share movementMutex_.
    std::optional<OperationResult> recoverPending(const MovementRequest& request, std::string& operationId);
    ::detail::rf01::MovementDecision evaluateWithdrawal(const WithdrawalData& data,
                                                         const persistence::StockRecord& current) const;

    persistence::FactoryHandle storage_;
    StockPermissionCheck permissionCheck_;
    StockClockUtc clock_;
    std::mutex clockMutex_;
    std::mutex movementMutex_;
    std::list<PendingMovement> pendingMovements_;
    mutable std::mutex rulesMutex_;
    std::vector<std::shared_ptr<const Rule<WithdrawalData>>> rules_;
};

StockServicePtr createPersistentStockService(const persistence::SqliteConfig& config,
                                             StockPermissionCheck permissionCheck,
                                             StockClockUtc clock = {});
QueryResult<StockMovement> readPersistentHistory(const StockService& stock, const std::string& code,
                                                 const std::string& actor, int limit, int offset);

} // namespace gestao::integration

#endif
