/**
 * @file types.hpp
 * @brief Data, results, limits, and statuses in the public inventory contract.
 */
#ifndef STOCK_TYPES_HPP
#define STOCK_TYPES_HPP

#include "collection.hpp"
#include "export.hpp"

#include <optional>
#include <string>
#include <utility>

/**
 * @brief Inclusive upper bound for quantity, physical count, and balance (one billion).
 * @details The API accepts double but calculates in integer thousandths. Quantities
 * must be finite and respect product precision, without rounding
 * extra decimal places. Receipts and withdrawals require strictly positive values.
 */
inline constexpr double MAX_QUANTITY = 1000000000.0;

/**
 * @brief Product metadata supplied by the application when building the catalog.
 * @details Codes accept groups of ASCII letters and digits separated by
 * hyphens and are case-sensitive after trimming surrounding whitespace.
 */
struct Product {
    std::string code; ///< Unique identifier such as cimento-cp2; must not be empty.
    std::string name; ///< Nonempty UTF-8 name without control characters after trimming.
    std::string unitOfMeasure; ///< Supported unit: saco (bag), unidade (unit), or kg.
    int decimalPlaces = 0; ///< Zero for saco/unidade; three for kg.
};

/// @brief Snapshot of product details and recorded balance at query time.
struct StockPosition {
    std::string code; ///< Product identifier.
    std::string name; ///< Registered product name.
    std::string unitOfMeasure; ///< Unit used to express the balance.
    double recordedBalance = 0.0; ///< Available balance in the snapshot; does not reserve stock.
};

/// @brief Type of balance change recorded in the history.
enum class MovementType {
    Receipt, ///< Increase due to a receipt.
    Withdrawal, ///< Withdrawal of available stock.
    Adjustment ///< Reconciliation with a physical count.
};

/// @brief Required typed purpose of a withdrawal.
enum class WithdrawalPurpose {
    ORDER, ///< Withdrawal associated with an order.
    INTERNAL_USE ///< Withdrawal for internal store use.
};

/// @brief Record of a balance change committed by the service.
struct StockMovement {
    std::string id; ///< MOV-n identifier, unique within the service instance.
    std::string code; ///< Code of the affected product.
    MovementType type = MovementType::Receipt; ///< Movement type.
    double difference = 0.0; ///< Signed difference: newBalance minus previousBalance.
    double previousBalance = 0.0; ///< Balance immediately before the movement.
    double newBalance = 0.0; ///< Balance after the movement.
    std::string actor; ///< Authorized identity that requested the operation.
    std::string utcTimestamp; ///< UTC timestamp in YYYY-MM-DDTHH:MM:SSZ format.
    std::string reference; ///< Supplied reference; inventario for adjustments.
    std::optional<std::string> justification; ///< Populated for adjustments with a balance difference.
    std::optional<WithdrawalPurpose> purpose; ///< Populated only for withdrawals.
};

/// @brief Data for recording a receipt for an existing product.
struct ReceiptData {
    std::string code; ///< Required code of a registered product.
    double receivedQuantity = 0.0; ///< Positive value in the product's unit and precision.
    std::string fiscalReference; ///< Nonempty fiscal reference after trimming.
};

/// @brief Data for withdrawing stock with a required reference and purpose.
struct WithdrawalData {
    std::string code; ///< Required code of a registered product.
    double withdrawnQuantity; ///< Positive value at product precision, not exceeding available balance.
    std::string reference; ///< Nonempty order or internal-use reference after trimming.
    WithdrawalPurpose purpose; ///< ORDER or INTERNAL_USE; invalid casts are rejected by the service.

    /**
     * @brief Constructs the data object with a mandatory purpose.
     * @param productCode Code of the product to withdraw.
     * @param quantity Requested quantity in the product's unit.
     * @param withdrawalReference Order or internal-use reference.
     * @param reason Typed withdrawal purpose.
     * @note Only stores values; validation takes place in the service.
     */
    WithdrawalData(std::string productCode, double quantity, std::string withdrawalReference,
                   WithdrawalPurpose reason)
        : code(std::move(productCode)), withdrawnQuantity(quantity),
          reference(std::move(withdrawalReference)), purpose(reason) {
    }
};

/// @brief Data for replacing the recorded balance with a physical count.
struct AdjustmentData {
    std::string code; ///< Required code of a registered product.
    double physicalCount = 0.0; ///< Nonnegative count within limits and at product precision.
    std::string justification; ///< Required after trimming only if there is a balance difference.
};

/**
 * @brief Query criteria combined with logical AND; at least one is required.
 * @details Both undergo Unicode trimming. Invalid UTF-8 is rejected. The name must not
 * contain control characters; searching preserves accents without canonical normalization.
 */
struct StockFilter {
    std::string code; ///< Exact case-sensitive code; empty disables this criterion.
    std::string partialName; ///< Case-insensitive name substring; empty disables this criterion.
};

/// @brief Business status returned by inventory movement operations.
enum class OperationStatus {
    SUCCESS, ///< Movement recorded and balance updated.
    NO_CHANGE, ///< Physical count equals the balance; success without a new movement.
    ACCESS_DENIED, ///< Missing, invalid, or unauthorized actor.
    CODE_REQUIRED, ///< Empty product code after trimming.
    INVALID_CODE, ///< Product code has an invalid format or invalid UTF-8.
    CODE_NOT_FOUND, ///< Product not registered.
    INVALID_QUANTITY, ///< Nonpositive, nonfinite, imprecise, or out-of-range quantity.
    INVALID_COUNT, ///< Negative, nonfinite, imprecise, or out-of-range count.
    INSUFFICIENT_BALANCE, ///< Requested withdrawal exceeds available balance.
    REFERENCE_REQUIRED, ///< Reference missing after trimming or containing invalid UTF-8.
    JUSTIFICATION_REQUIRED, ///< Adjustment with a difference but no valid nonempty justification.
    WITHDRAWAL_RULE_REJECTED ///< Withdrawal rejected by an optional policy beyond RF01 rules.
};

/// @brief Business status returned by inventory queries.
enum class QueryStatus {
    SUCCESS, ///< At least one matching product found.
    NOT_FOUND, ///< Valid filter with no matching products.
    ACCESS_DENIED, ///< Missing, invalid, or unauthorized actor.
    INVALID_CODE, ///< Supplied product code has an invalid format or invalid UTF-8.
    FILTER_REQUIRED, ///< Both code and name are empty after trimming.
    INVALID_FILTER ///< Name contains invalid UTF-8 or control characters.
};

/**
 * @brief Converts a movement status into its symbolic name.
 * @param code Status to represent.
 * @return Static name string, or DESCONHECIDO for an unrecognized value.
 */
GI_API const char* statusCodeName(OperationStatus code) noexcept;

/**
 * @brief Converts a query status into its symbolic name.
 * @param code Status to represent.
 * @return Static name string, or DESCONHECIDO for an unrecognized value.
 */
GI_API const char* statusCodeName(QueryStatus code) noexcept;

/**
 * @brief Result of an inventory movement or an adjustment without a difference.
 * @details Business rejections have success=false and all optionals empty.
 * NO_CHANGE has success=true, equal balances, and no identifier.
 * Technical failures throw exceptions instead of returning business statuses.
 */
struct OperationResult {
    bool success = false; ///< true for SUCCESS and NO_CHANGE.
    OperationStatus status = OperationStatus::CODE_NOT_FOUND; ///< Detailed operation status.
    std::optional<double> previousBalance; ///< Previous balance, present only for successful results.
    std::optional<double> newBalance; ///< New balance, present only for successful results.
    std::optional<std::string> movementId; ///< Identifier present only when a movement was recorded.
};

/**
 * @brief Query result owning a copy of the matching elements.
 * @tparam T Type of each returned element.
 * @details Only SUCCESS contains items; no matches and errors have an empty collection.
 */
template <typename T> struct QueryResult {
    QueryStatus status = QueryStatus::NOT_FOUND; ///< Detailed query status.
    Collection<T> items; ///< Copy of results; modifications do not affect the service.
};

/// @brief Action supplied to the authorization callback before inventory access.
enum class StockAction {
    Query, ///< Query inventory positions.
    Receipt, ///< Record a receipt; corresponds to the MOVIMENTAR permission.
    Withdrawal, ///< Record a withdrawal; corresponds to the MOVIMENTAR permission.
    Adjustment ///< Reconcile inventory; corresponds to the AJUSTAR permission.
};

#endif
