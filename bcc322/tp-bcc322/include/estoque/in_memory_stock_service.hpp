/**
 * @file in_memory_stock_service.hpp
 * @brief In-memory implementation of the inventory service.
 */
#ifndef IN_MEMORY_STOCK_SERVICE_HPP
#define IN_MEMORY_STOCK_SERVICE_HPP

#include "contracts.hpp"
#include "detail/handle_body.hpp"

#include <memory>
#include <vector>

/**
 * @brief Synchronized RF01 service with an in-memory catalog and movement history.
 * @details Balance, history, and identifier are committed under the same mutex.
 * Resources and the result are prepared before updating state; technical failures
 * before commit preserve the movement state and propagate the exception.
 * The implementation does not persist data after the process exits.
 *
 * Permission checks and rules run outside the inventory lock. Rules receive
 * normalized data and use a snapshot of the configuration; the balance is rechecked
 * under the lock before the withdrawal. Shared callbacks and rules must be safe
 * for concurrent calls. The clock runs under the lock and must not reenter.
 * @note Cannot be copied or moved because it owns a mutex and shared state.
 */
class GI_API InMemoryStockService final : public StockService {
public:
    /**
     * @brief Callback receiving the original actor identity and requested action.
     * @details Returns true to authorize. An empty actor or invalid UTF-8
     * is rejected before invocation. Must be safe for concurrent calls;
     * exceptions are propagated. Does not replace application authentication.
     */
    using PermissionCheck = StockPermissionCheck;

    /**
     * @brief Injectable clock for producing UTC timestamps for movements.
     * @details Returns a valid UTC timestamp in the YYYY-MM-DDTHH:MM:SSZ format.
     * Must provide UTC and must not reenter the service because it runs under the mutex.
     */
    using ClockUtc = StockClockUtc;

    /**
     * @brief Creates a service without products or movements.
     * @param permissionCheck Required authorization callback.
     * @param clock Optional clock; an empty value selects the system UTC clock.
     * @throws std::invalid_argument If permissionCheck is empty.
     * @note Movements may propagate callback and allocation exceptions,
     * std::runtime_error for an invalid timestamp or clock failure, and
     * std::overflow_error when movement identifiers are exhausted.
     */
    explicit InMemoryStockService(PermissionCheck permissionCheck, ClockUtc clock = {});

    /// @brief Releases the in-memory catalog, movement history, and rules.
    ~InMemoryStockService() override;

    /// @brief Copying prohibited: the service owns a mutex and shared state.
    InMemoryStockService(const InMemoryStockService&) = delete;
    /// @brief Copy assignment prohibited.
    InMemoryStockService& operator=(const InMemoryStockService&) = delete;
    /// @brief Moving prohibited: the service owns a mutex and shared state.
    InMemoryStockService(InMemoryStockService&&) = delete;
    /// @brief Move assignment prohibited.
    InMemoryStockService& operator=(InMemoryStockService&&) = delete;

    /**
     * @brief Initializes the catalog and starting balance; not part of the RF01 API.
     * @param product Metadata with a unique code, valid name, and unit.
     * @param initialBalance Balance between zero and MAX_QUANTITY at the product's precision.
     * @throws std::invalid_argument If the data, precision, or balance are
     * invalid, or the product code is already registered.
     * @note Does not check authorization or create a movement. Intended for
     * catalog initialization; does not replace an audited production receipt.
     */
    void registerProduct(const Product& product, double initialBalance = 0.0);

    /// @copydoc StockService::recordReceipt
    OperationResult recordReceipt(const ReceiptData& data, const std::string& actor) override;
    /// @copydoc StockService::recordWithdrawal
    OperationResult recordWithdrawal(const WithdrawalData& data, const std::string& actor) override;
    /// @copydoc StockService::adjustInventory
    OperationResult adjustInventory(const AdjustmentData& data, const std::string& actor) override;

    /**
     * @brief Returns a consistent inventory snapshot without reserving stock.
     * @param filter Exact code and/or partial name, combined with logical AND.
     * @param actor Authenticated identity with query permission.
     * @return SUCCESS with items sorted by code; or NOT_FOUND,
     * ACCESS_DENIED, INVALID_CODE, FILTER_REQUIRED or INVALID_FILTER
     * in QueryResult::status, with an empty collection.
     * @details Trims Unicode whitespace. Product code comparison is
     * case-sensitive; name comparison ignores case and preserves accents without
     * canonical normalization. The filters cannot both be empty.
     * @throws std::runtime_error If the required Unicode comparison support
     * is unavailable. Permission callback exceptions are also propagated.
     */
    QueryResult<StockPosition> query(const StockFilter& filter, const std::string& actor) const override;
    /// @copydoc StockService::addWithdrawalRule
    void addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule) override;

    /**
     * @brief Returns a consistent copy of the history for inspection and testing.
     * @return Movements in recording order; modifying the copy does not change the service.
     * @note Concrete implementation helper without an authorization check.
     * Must not be exposed directly to untrusted clients.
     */
    std::vector<StockMovement> history() const;

private:
    class Body;
    detail::Handle<Body> body_;
};

#endif
