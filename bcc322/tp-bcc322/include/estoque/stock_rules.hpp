/** @file stock_rules.hpp Validações RF01 compartilhadas entre os serviços. */
#ifndef GI_STOCK_RULES_HPP
#define GI_STOCK_RULES_HPP

#include "export.hpp"
#include "contracts.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct RequiredStockCode {
    std::optional<std::string> value;
    std::optional<OperationStatus> error;
};

/** Normaliza o código exigido por uma operação de estoque.
 * Não consulta armazenamento nem verifica autorização; o serviço mantém
 * a ordem de validação do seu contrato público.
 */
GI_API RequiredStockCode validateRequiredStockCode(const std::string& code);

namespace detail::rf01 {

struct MovementDecision {
    OperationStatus status;
    std::int64_t newBalance = 0;
    std::string reference{};
    std::optional<std::string> justification{};
    std::optional<WithdrawalPurpose> purpose{};
};

struct WithdrawalCheck {
    OperationStatus status;
    std::int64_t quantity = 0;
    std::optional<WithdrawalData> normalized{};
};

struct QueryFilter {
    QueryStatus status;
    std::string code{};
    std::string searchName{};
};

GI_API bool authorize(const StockPermissionCheck& permission, const std::string& actor, StockAction action);
GI_API Product normalizeProduct(const Product& product);
/// Applies the RF01 metadata, precision and balance limits to a stored product.
GI_API Product normalizeStockSnapshot(const Product& product, std::int64_t balance);
GI_API std::string movementTimestamp(const StockClockUtc& clock);

/// Evaluates a previously located product. Balances and computed quantities are in thousandths.
GI_API MovementDecision receipt(const ReceiptData& data, int decimalPlaces, std::int64_t balance);
GI_API MovementDecision adjustment(const AdjustmentData& data, int decimalPlaces, std::int64_t balance);
GI_API WithdrawalCheck prepareWithdrawal(const WithdrawalData& data, const std::string& code,
                                         int decimalPlaces, std::int64_t balance);
/// The caller runs its rule snapshot outside locks and supplies the current balance.
GI_API MovementDecision finishWithdrawal(const WithdrawalCheck& prepared, std::int64_t balance, bool allowed);
GI_API OperationResult movementResult(const MovementDecision& decision, std::int64_t previousBalance);

GI_API QueryFilter prepareQuery(const StockFilter& filter);
GI_API void appendMatchingPosition(const QueryFilter& filter, const Product& product, std::int64_t balance,
                                   std::vector<StockPosition>& matches);
GI_API QueryResult<StockPosition> queryResult(std::vector<StockPosition> matches);

} // namespace detail::rf01

#endif
