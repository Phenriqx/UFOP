/**
 * @file contracts.hpp
 * @brief Public interfaces for inventory queries, rules, and movements.
 */
#ifndef STOCK_CONTRACTS_HPP
#define STOCK_CONTRACTS_HPP

#include "types.hpp"

#include <functional>
#include <memory>

/**
 * @brief Authorizes an action for the original actor identity supplied by the application.
 * @details The callback must support concurrent calls. Its exceptions propagate
 * through the service. The application is responsible for authentication.
 */
using StockPermissionCheck = std::function<bool(const std::string&, StockAction)>;

/**
 * @brief Produces a UTC timestamp in YYYY-MM-DDTHH:MM:SSZ format.
 * @details The in-memory service calls the clock under its mutex. The callback
 * must not call operations on the same service instance.
 */
using StockClockUtc = std::function<std::string()>;

/**
 * @brief Storage-independent contract for authorized queries.
 * @tparam T Type of returned elements.
 * @tparam F Type of the input filter.
 */
template <typename T, typename F> class Query {
public:
    /// @brief Allows implementations to be destroyed through the interface.
    virtual ~Query() = default;

    /**
     * @brief Queries elements according to the filter and the actor's authorization.
     * @param filter Selection criteria defined by type F.
     * @param actor Identity previously authenticated by the application.
     * @return Result containing the query status and the element collection.
     * @note Receiving an identity does not authenticate the user; the implementation
     * must check authorization before disclosing data.
     */
    virtual QueryResult<T> query(const F& filter, const std::string& actor) const = 0;
};

/**
 * @brief Optional policy for approving an operation.
 * @tparam T Type of the evaluated data.
 */
template <typename T> class Rule {
public:
    /// @brief Allows rules to be destroyed through the interface.
    virtual ~Rule() = default;

    /**
     * @brief Checks whether the data satisfy the policy.
     * @param data Operation data to evaluate.
     * @return true to approve; false to reject.
     * @note Shared rules must support concurrent calls.
     * Rule exceptions are propagated by the invoking service.
     */
    virtual bool allows(const T& data) const = 0;
};

/**
 * @brief Storage-independent contract for RF01 inventory operations.
 *
 * The actor identity must come from a trusted application after authentication.
 * Authorization precedes validation and data disclosure. Business rejections
 * return OperationResult without changing balance or history or exposing balances
 * or identifiers. Technical failures are propagated as exceptions.
 *
 * The inherited query takes StockFilter and returns a consistent copy sorted
 * by product code without reserving stock. No matches and errors return an empty collection.
 * @see InMemoryStockService
 */
class StockService : public Query<StockPosition, StockFilter> {
public:
    /// @brief Allows the service to be destroyed through its public contract.
    ~StockService() override = default;

    /**
     * @brief Adds the received quantity and records the inventory movement.
     * @param data Product code, positive quantity, and required fiscal reference.
     * @param actor Authenticated identity with receipt permission.
     * @return SUCCESS with balances and identifier; or ACCESS_DENIED,
     * CODE_REQUIRED, INVALID_CODE, CODE_NOT_FOUND,
     * INVALID_QUANTITY or REFERENCE_REQUIRED in OperationResult::status.
     * @details Precision must follow Product::decimalPlaces. Both the
     * quantity and resulting balance must respect MAX_QUANTITY.
     */
    virtual OperationResult recordReceipt(const ReceiptData& data, const std::string& actor) = 0;

    /**
     * @brief Withdraws an available quantity and records the movement.
     * @param data Product code, positive quantity, reference, and typed purpose.
     * @param actor Authenticated identity with withdrawal permission.
     * @return SUCCESS with balances and identifier; or ACCESS_DENIED,
     * CODE_REQUIRED, INVALID_CODE, CODE_NOT_FOUND,
     * INVALID_QUANTITY, REFERENCE_REQUIRED, INSUFFICIENT_BALANCE
     * or WITHDRAWAL_RULE_REJECTED in OperationResult::status.
     * @throws std::invalid_argument If the purpose is an invalid enum value
     * and execution reaches validation of that field.
     * @details Applies optional rules and prevents negative balances. An earlier rejection,
     * such as denied authorization, takes precedence over the purpose.
     */
    virtual OperationResult recordWithdrawal(const WithdrawalData& data, const std::string& actor) = 0;

    /**
     * @brief Reconciles the recorded balance with the reported physical count.
     * @param data Product code, nonnegative count, and justification for any difference.
     * @param actor Authenticated identity with adjustment permission.
     * @return SUCCESS with a movement; NO_CHANGE with equal balances and no
     * identifier; or ACCESS_DENIED, CODE_REQUIRED, INVALID_CODE,
     * CODE_NOT_FOUND, INVALID_COUNT or JUSTIFICATION_REQUIRED
     * in OperationResult::status.
     * @details A justification is required only when there is a difference. A count
     * equal to the balance creates no movement and returns success=true.
     */
    virtual OperationResult adjustInventory(const AdjustmentData& data, const std::string& actor) = 0;

    /**
     * @brief Adds an optional policy for approving future withdrawals.
     * @param rule Non-null rule shared with the service.
     * @throws std::invalid_argument If the rule is null.
     * @note This is not one of the four mandatory RF01 operations. The rule must
     * be safe for concurrent calls. An in-progress withdrawal may use
     * the rule configuration captured before this addition.
     */
    virtual void addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule) = 0;
};

#endif
