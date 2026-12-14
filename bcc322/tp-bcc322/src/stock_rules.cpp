#include "estoque/stock_rules.hpp"
#include "stock_validation.hpp"

#include <algorithm>
#include <stdexcept>

RequiredStockCode validateRequiredStockCode(const std::string& code) {
    const std::optional<std::string> normalized = detail::trim(code);
    if (!normalized) {
        return {std::nullopt, OperationStatus::INVALID_CODE};
    }
    if (normalized->empty()) {
        return {std::nullopt, OperationStatus::CODE_REQUIRED};
    }
    if (!detail::isValidCode(*normalized)) {
        return {std::nullopt, OperationStatus::INVALID_CODE};
    }

    return {normalized, std::nullopt};
}

namespace detail::rf01 {

bool authorize(const StockPermissionCheck& permission, const std::string& actor, StockAction action) {
    const std::optional<std::string> name = trim(actor);
    return name && !name->empty() && permission(actor, action);
}

Product normalizeProduct(const Product& product) {
    const RequiredStockCode code = validateRequiredStockCode(product.code);
    const std::optional<std::string> name = trim(product.name);
    if (code.error || !name || name->empty() || containsControlCharacter(*name) ||
        !hasValidMetadata(product)) {
        throw std::invalid_argument("Dados do produto invalidos");
    }

    return {*code.value, *name, product.unitOfMeasure, product.decimalPlaces};
}

Product normalizeStockSnapshot(const Product& product, std::int64_t balance) {
    Product normalized = normalizeProduct(product);
    if (balance < 0 || balance > MAX_THOUSANDTHS || (normalized.decimalPlaces == 0 && balance % 1000 != 0)) {
        throw std::invalid_argument("Saldo armazenado invalido para a unidade");
    }

    return normalized;
}

std::string movementTimestamp(const StockClockUtc& clock) {
    std::string timestamp;
    if (clock) {
        timestamp = clock();
    } else {
        timestamp = currentUtcTimestamp();
    }
    if (!isValidUtcTimestamp(timestamp)) {
        throw std::runtime_error("Data/hora UTC invalida");
    }

    return timestamp;
}

MovementDecision receipt(const ReceiptData& data, int decimalPlaces, std::int64_t balance) {
    const std::optional<std::int64_t> amount = quantity(data.receivedQuantity, decimalPlaces);
    if (!amount || *amount == 0 || *amount > MAX_THOUSANDTHS - balance) {
        return {OperationStatus::INVALID_QUANTITY};
    }
    const std::optional<std::string> reference = trim(data.fiscalReference);
    if (!reference || reference->empty()) {
        return {OperationStatus::REFERENCE_REQUIRED};
    }

    return {OperationStatus::SUCCESS, balance + *amount, *reference};
}

MovementDecision adjustment(const AdjustmentData& data, int decimalPlaces, std::int64_t balance) {
    const std::optional<std::int64_t> count = quantity(data.physicalCount, decimalPlaces);
    if (!count) {
        return {OperationStatus::INVALID_COUNT};
    }
    if (*count == balance) {
        return {OperationStatus::NO_CHANGE, balance};
    }
    const std::optional<std::string> justification = trim(data.justification);
    if (!justification || justification->empty()) {
        return {OperationStatus::JUSTIFICATION_REQUIRED};
    }

    return {OperationStatus::SUCCESS, *count, "inventario", justification};
}

WithdrawalCheck prepareWithdrawal(const WithdrawalData& data, const std::string& code, int decimalPlaces,
                                  std::int64_t balance) {
    const std::optional<std::int64_t> amount = quantity(data.withdrawnQuantity, decimalPlaces);
    if (!amount || *amount == 0) {
        return {OperationStatus::INVALID_QUANTITY};
    }
    const std::optional<std::string> reference = trim(data.reference);
    if (!reference || reference->empty()) {
        return {OperationStatus::REFERENCE_REQUIRED};
    }
    if (data.purpose != WithdrawalPurpose::ORDER && data.purpose != WithdrawalPurpose::INTERNAL_USE) {
        throw std::invalid_argument("Finalidade fora do tipo declarado");
    }
    if (*amount > balance) {
        return {OperationStatus::INSUFFICIENT_BALANCE};
    }

    return {OperationStatus::SUCCESS, *amount,
            WithdrawalData{code, toUnits(*amount), *reference, data.purpose}};
}

MovementDecision finishWithdrawal(const WithdrawalCheck& prepared, std::int64_t balance, bool allowed) {
    if (prepared.status != OperationStatus::SUCCESS) {
        return {prepared.status};
    }
    if (prepared.quantity > balance) {
        return {OperationStatus::INSUFFICIENT_BALANCE};
    }
    if (!allowed) {
        return {OperationStatus::WITHDRAWAL_RULE_REJECTED};
    }

    return {OperationStatus::SUCCESS, balance - prepared.quantity, prepared.normalized->reference,
            std::nullopt, prepared.normalized->purpose};
}

OperationResult movementResult(const MovementDecision& decision, std::int64_t previousBalance) {
    if (decision.status == OperationStatus::SUCCESS || decision.status == OperationStatus::NO_CHANGE) {
        return {true, decision.status, toUnits(previousBalance), toUnits(decision.newBalance), std::nullopt};
    }

    return {false, decision.status, {}, {}, {}};
}

QueryFilter prepareQuery(const StockFilter& filter) {
    const std::optional<std::string> code = trim(filter.code);
    if (!code || (!code->empty() && !isValidCode(*code))) {
        return {QueryStatus::INVALID_CODE};
    }
    const std::optional<std::string> name = trim(filter.partialName);
    if (!name) {
        return {QueryStatus::INVALID_FILTER};
    }
    if (code->empty() && name->empty()) {
        return {QueryStatus::FILTER_REQUIRED};
    }
    if (containsControlCharacter(*name)) {
        return {QueryStatus::INVALID_FILTER};
    }
    if (name->empty()) {
        return {QueryStatus::SUCCESS, *code};
    }

    return {QueryStatus::SUCCESS, *code, toLowercase(*name)};
}

void appendMatchingPosition(const QueryFilter& filter, const Product& product, std::int64_t balance,
                            std::vector<StockPosition>& matches) {
    if (!filter.code.empty() && filter.code != product.code) {
        return;
    }
    if (!filter.searchName.empty() &&
        toLowercase(product.name).find(filter.searchName) == std::string::npos) {
        return;
    }

    matches.push_back({product.code, product.name, product.unitOfMeasure, toUnits(balance)});
}

QueryResult<StockPosition> queryResult(std::vector<StockPosition> matches) {
    if (matches.empty()) {
        return {QueryStatus::NOT_FOUND, {}};
    }
    std::sort(matches.begin(), matches.end(), [](const StockPosition& left, const StockPosition& right) {
        return left.code < right.code;
    });
    QueryResult<StockPosition> result{QueryStatus::SUCCESS, {}};
    for (const StockPosition& item : matches) {
        result.items.add(item);
    }

    return result;
}

} // namespace detail::rf01
