#include "persistent_stock_service.hpp"
#include "estoque/withdrawal_rule_group.hpp"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>
#include <random>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace gestao::integration {
namespace rf01 = ::detail::rf01;

namespace {

std::string newOperationId() {
    std::random_device random;
    std::ostringstream identifier;
    identifier << std::hex << std::setfill('0');
    for (int part = 0; part < 4; ++part) {
        identifier << std::setw(8) << random();
    }

    return identifier.str();
}

std::string movementId(std::int64_t id) {
    return "MOV-" + std::to_string(id);
}

std::string movementKind(MovementType type) {
    switch (type) {
        case MovementType::Receipt:
            return "receipt";
        case MovementType::Withdrawal:
            return "withdrawal";
        case MovementType::Adjustment:
            return "adjustment";
    }
    throw std::invalid_argument("Tipo de movimentacao invalido");
}

MovementType movementType(const std::string& kind) {
    if (kind == "receipt") {
        return MovementType::Receipt;
    }
    if (kind == "withdrawal") {
        return MovementType::Withdrawal;
    }
    if (kind == "adjustment") {
        return MovementType::Adjustment;
    }
    throw persistence::SchemaError("Tipo de movimento armazenado invalido");
}

std::optional<WithdrawalPurpose> movementPurpose(const std::optional<std::string>& purpose) {
    if (!purpose) {
        return std::nullopt;
    }
    if (*purpose == "order") {
        return WithdrawalPurpose::ORDER;
    }
    if (*purpose == "internal_use") {
        return WithdrawalPurpose::INTERNAL_USE;
    }
    throw persistence::SchemaError("Finalidade armazenada invalida");
}

StockMovement movementOf(const persistence::MovementRecord& saved) {
    return {movementId(saved.id),
            saved.change.code,
            movementType(saved.change.kind),
            static_cast<double>(saved.change.newBalance - saved.previousBalance) / 1000.0,
            static_cast<double>(saved.previousBalance) / 1000.0,
            static_cast<double>(saved.change.newBalance) / 1000.0,
            saved.change.actor,
            saved.change.utcTimestamp,
            saved.change.reference,
            saved.change.justification,
            movementPurpose(saved.change.purpose)};
}

std::optional<std::string> storedPurpose(const std::optional<WithdrawalPurpose>& purpose) {
    if (!purpose) {
        return std::nullopt;
    }
    if (*purpose == WithdrawalPurpose::ORDER) {
        return "order";
    }
    return "internal_use";
}

bool sameMovement(const persistence::MovementRecord& saved, const persistence::MovementRecord& recovered) {
    const persistence::StockChange& expected = saved.change;
    const persistence::StockChange& actual = recovered.change;
    return saved.id == recovered.id && saved.previousBalance == recovered.previousBalance &&
           saved.newVersion == recovered.newVersion && expected.operationId == actual.operationId &&
           expected.code == actual.code && expected.expectedVersion == actual.expectedVersion &&
           expected.newBalance == actual.newBalance && expected.kind == actual.kind &&
           expected.actor == actual.actor && expected.utcTimestamp == actual.utcTimestamp &&
           expected.reference == actual.reference && expected.justification == actual.justification &&
           expected.purpose == actual.purpose;
}

Product productOf(const persistence::StockRecord& record) {
    Product product =
        rf01::normalizeStockSnapshot({record.code, record.name, record.unit, record.decimalPlaces}, record.balance);
    if (product.code != record.code) {
        throw persistence::SchemaError("Codigo armazenado fora do formato canonico");
    }

    return product;
}

} // namespace

PersistentStockService::PersistentStockService(persistence::FactoryHandle storage,
                                               StockPermissionCheck permissionCheck, StockClockUtc clock)
    : storage_(std::move(storage)), permissionCheck_(std::move(permissionCheck)), clock_(std::move(clock)) {
    if (!storage_ || !permissionCheck_) {
        throw std::invalid_argument("Persistencia e autorizacao obrigatorias");
    }
}

bool PersistentStockService::MovementRequest::operator==(const MovementRequest& other) const {
    return code == other.code && actor == other.actor && type == other.type && quantity == other.quantity &&
           reference == other.reference && purpose == other.purpose;
}

std::string PersistentStockService::MovementRequest::key() const {
    std::ostringstream key;
    key.imbue(std::locale::classic());
    double canonicalQuantity = quantity;
    if (canonicalQuantity == 0.0) {
        canonicalQuantity = 0.0;
    }
    key << movementKind(type) << ' ' << std::quoted(code) << ' ' << std::quoted(actor) << ' '
        << std::setprecision(std::numeric_limits<double>::max_digits10) << canonicalQuantity << ' '
        << std::quoted(reference);
    if (purpose) {
        key << ' ' << static_cast<int>(*purpose);
    }

    return key.str();
}

bool PersistentStockService::isCommitted(const persistence::MovementRecord& saved) const {
    std::optional<persistence::MovementRecord> committed;
    try {
        const persistence::UnitOfWorkHandle check = storage_->createUnitOfWork();
        committed = check->stock().findOperation(saved.change.operationId);
    } catch (const persistence::PersistenceError&) {
        throw persistence::CommitOutcomeUnknownError("Nao foi possivel confirmar a movimentacao");
    }
    if (!committed) {
        return false;
    }
    if (!sameMovement(saved, *committed)) {
        throw persistence::CommitOutcomeUnknownError("A movimentacao encontrada diverge da gravacao original");
    }

    return true;
}

void PersistentStockService::acknowledgeMovement(std::int64_t id) const {
    const persistence::UnitOfWorkHandle work = storage_->createUnitOfWork();
    work->stock().acknowledgeMovement(id);
    work->commit();
}

OperationResult PersistentStockService::finishCommitted(std::list<PendingMovement>::iterator pending) {
    OperationResult result = pending->result;
    pending->confirmed = true;
    try {
        acknowledgeMovement(pending->saved.id);
        pendingMovements_.erase(pending);
    } catch (const persistence::PersistenceError&) {
        // A falha ao limpar o marcador nao torna a gravacao do estoque incerta.
    }

    return result;
}

std::optional<OperationResult> PersistentStockService::recoverPending(const MovementRequest& request,
                                                                      std::string& operationId) {
    const std::list<PendingMovement>::iterator pending =
        std::find_if(pendingMovements_.begin(), pendingMovements_.end(), [&](const PendingMovement& movement) {
            return movement.request == request;
        });
    if (pending == pendingMovements_.end()) {
        return std::nullopt;
    }
    if (pending->confirmed) {
        acknowledgeMovement(pending->saved.id);
        pendingMovements_.erase(pending);
        return std::nullopt;
    }
    if (isCommitted(pending->saved)) {
        return finishCommitted(pending);
    }

    operationId = pending->saved.change.operationId;
    pendingMovements_.erase(pending);
    return std::nullopt;
}

OperationResult PersistentStockService::record(
    const MovementRequest& request, StockAction action,
    const std::function<rf01::MovementDecision(const persistence::StockRecord&)>& evaluate) {
    std::string operationId;
    std::string requestKey;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!rf01::authorize(permissionCheck_, request.actor, action)) {
            return {false, OperationStatus::ACCESS_DENIED, {}, {}, {}};
        }
        const RequiredStockCode normalized = validateRequiredStockCode(request.code);
        if (normalized.error) {
            return {false, *normalized.error, {}, {}, {}};
        }
        if (requestKey.empty()) {
            requestKey = request.key();
        }

        persistence::UnitOfWorkHandle work;
        {
            const std::lock_guard<std::mutex> lock(movementMutex_);
            if (std::optional<OperationResult> recovered = recoverPending(request, operationId)) {
                return std::move(*recovered);
            }
            work = storage_->createUnitOfWork();
            const std::optional<persistence::MovementRecord> unconfirmed =
                work->stock().findUnconfirmedMovement(requestKey);
            if (unconfirmed) {
                work.reset();
                const rf01::MovementDecision decision{OperationStatus::SUCCESS, unconfirmed->change.newBalance};
                OperationResult result = rf01::movementResult(decision, unconfirmed->previousBalance);
                result.movementId = movementId(unconfirmed->id);
                const std::list<PendingMovement>::iterator pending =
                    pendingMovements_.insert(pendingMovements_.end(), {request, *unconfirmed, std::move(result)});
                return finishCommitted(pending);
            }
        }

        persistence::StockRepository& repository = work->stock();
        const std::optional<persistence::StockRecord> current = repository.find(*normalized.value);
        if (!current) {
            return {false, OperationStatus::CODE_NOT_FOUND, {}, {}, {}};
        }

        const Product product = productOf(*current);
        const rf01::MovementDecision decision = evaluate(*current);
        OperationResult result = rf01::movementResult(decision, current->balance);
        if (decision.status == OperationStatus::WITHDRAWAL_RULE_REJECTED) {
            // A rejection also needs a current balance, but does not attempt a versioned write.
            const persistence::UnitOfWorkHandle check = storage_->createUnitOfWork();
            const std::optional<persistence::StockRecord> latest = check->stock().find(current->code);
            if (!latest || latest->version != current->version) {
                continue;
            }
        }
        if (decision.status != OperationStatus::SUCCESS) {
            return result;
        }

        std::string timestamp;
        {
            std::lock_guard<std::mutex> lock(clockMutex_);
            timestamp = rf01::movementTimestamp(clock_);
        }

        const std::lock_guard<std::mutex> lock(movementMutex_);
        // A matching movement may have become uncertain while the rules were running.
        if (std::optional<OperationResult> recovered = recoverPending(request, operationId)) {
            return std::move(*recovered);
        }
        if (operationId.empty()) {
            operationId = newOperationId();
        }
        const persistence::StockChange change{operationId, product.code, current->version,
                                              decision.newBalance, movementKind(request.type), request.actor, timestamp,
                                              decision.reference, decision.justification,
                                              storedPurpose(decision.purpose)};
        try {
            persistence::MovementRecord saved = repository.recordChange(change);
            repository.trackUnconfirmedMovement(requestKey, saved.id);
            result.movementId = movementId(saved.id);
            const std::list<PendingMovement>::iterator pending =
                pendingMovements_.insert(pendingMovements_.end(), {request, std::move(saved), result});
            try {
                work->commit();
            } catch (const persistence::CommitOutcomeUnknownError&) {
                work.reset();
                if (!isCommitted(pending->saved)) {
                    throw;
                }
            } catch (...) {
                pendingMovements_.erase(pending);
                throw;
            }

            work.reset();
            return finishCommitted(pending);
        } catch (const persistence::ConflictError&) {
            if (attempt == 1) {
                throw;
            }
        }
    }

    throw persistence::ConflictError("Conflito de estoque nao resolvido");
}

OperationResult PersistentStockService::recordReceipt(const ReceiptData& data, const std::string& actor) {
    return record({data.code, actor, MovementType::Receipt, data.receivedQuantity, data.fiscalReference, {}},
                  StockAction::Receipt,
                  [&](const persistence::StockRecord& current) {
                      return rf01::receipt(data, current.decimalPlaces, current.balance);
                  });
}

rf01::MovementDecision PersistentStockService::evaluateWithdrawal(
    const WithdrawalData& data, const persistence::StockRecord& current) const {
    const rf01::WithdrawalCheck prepared =
        rf01::prepareWithdrawal(data, current.code, current.decimalPlaces, current.balance);
    if (prepared.status != OperationStatus::SUCCESS) {
        return {prepared.status};
    }

    WithdrawalRuleGroup::RuleList snapshot;
    {
        std::lock_guard<std::mutex> lock(rulesMutex_);
        snapshot = rules_;
    }
    const WithdrawalRuleGroup group(std::move(snapshot));
    const bool allowed = group.allows(*prepared.normalized);

    return rf01::finishWithdrawal(prepared, current.balance, allowed);
}

OperationResult PersistentStockService::recordWithdrawal(const WithdrawalData& data,
                                                         const std::string& actor) {
    return record({data.code, actor, MovementType::Withdrawal, data.withdrawnQuantity, data.reference, data.purpose},
                  StockAction::Withdrawal,
                  [&](const persistence::StockRecord& current) {
                      return evaluateWithdrawal(data, current);
                  });
}

OperationResult PersistentStockService::adjustInventory(const AdjustmentData& data,
                                                        const std::string& actor) {
    return record({data.code, actor, MovementType::Adjustment, data.physicalCount, data.justification, {}},
                  StockAction::Adjustment,
                  [&](const persistence::StockRecord& current) {
                      return rf01::adjustment(data, current.decimalPlaces, current.balance);
                  });
}

QueryResult<StockPosition> PersistentStockService::query(const StockFilter& filter,
                                                        const std::string& actor) const {
    if (!rf01::authorize(permissionCheck_, actor, StockAction::Query)) {
        return {QueryStatus::ACCESS_DENIED, {}};
    }
    const rf01::QueryFilter prepared = rf01::prepareQuery(filter);
    if (prepared.status != QueryStatus::SUCCESS) {
        return {prepared.status, {}};
    }

    const persistence::UnitOfWorkHandle work = storage_->createUnitOfWork();
    persistence::StockRepository& repository = work->stock();
    std::vector<StockPosition> matches;
    if (!prepared.code.empty()) {
        const std::optional<persistence::StockRecord> record = repository.find(prepared.code);
        if (record) {
            rf01::appendMatchingPosition(prepared, productOf(*record), record->balance, matches);
        }
    } else {
        const int pageSize = 1000;
        for (int offset = 0;; offset += pageSize) {
            const std::vector<persistence::StockRecord> page = repository.list({pageSize, offset});
            for (const persistence::StockRecord& record : page) {
                rf01::appendMatchingPosition(prepared, productOf(record), record.balance, matches);
            }
            if (page.size() < pageSize) {
                break;
            }
        }
    }

    return rf01::queryResult(std::move(matches));
}

void PersistentStockService::addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>> rule) {
    if (!rule) {
        throw std::invalid_argument("Regra de saida obrigatoria");
    }
    std::lock_guard<std::mutex> lock(rulesMutex_);
    rules_.push_back(std::move(rule));
}

void PersistentStockService::registerProduct(const Product& product) {
    const Product normalized = rf01::normalizeProduct(product);
    persistence::UnitOfWorkHandle work = storage_->createUnitOfWork();
    try {
        work->stock().add({normalized.code, normalized.name, normalized.unitOfMeasure,
                           normalized.decimalPlaces, 0, 0});
        work->commit();
    } catch (const persistence::ConstraintError&) {
        throw std::invalid_argument("Codigo duplicado");
    }
}

std::vector<StockMovement> PersistentStockService::history() const {
    persistence::UnitOfWorkHandle work = storage_->createUnitOfWork();
    std::vector<StockMovement> result;
    for (int offset = 0;; offset += 1000) {
        const std::vector<persistence::StockRecord> stocks = work->stock().list({1000, offset});
        for (const persistence::StockRecord& stock : stocks) {
            for (int movementOffset = 0;; movementOffset += 1000) {
                const std::vector<persistence::MovementRecord> movements =
                    work->stock().history(stock.code, {1000, movementOffset});
                for (const persistence::MovementRecord& saved : movements) {
                    result.push_back(movementOf(saved));
                }
                if (movements.size() < 1000) {
                    break;
                }
            }
        }
        if (stocks.size() < 1000) {
            break;
        }
    }
    std::sort(result.begin(), result.end(), [](const StockMovement& left, const StockMovement& right) {
        return std::stoll(left.id.substr(4)) < std::stoll(right.id.substr(4));
    });
    return result;
}

QueryResult<StockMovement> PersistentStockService::historyPage(const std::string& code,
                                                              const std::string& actor,
                                                              persistence::Page page) const {
    if (!rf01::authorize(permissionCheck_, actor, StockAction::Query)) {
        return {QueryStatus::ACCESS_DENIED, {}};
    }
    const rf01::QueryFilter filter = rf01::prepareQuery({code, ""});
    if (filter.status != QueryStatus::SUCCESS) {
        return {filter.status, {}};
    }

    const persistence::UnitOfWorkHandle work = storage_->createUnitOfWork();
    persistence::StockRepository& repository = work->stock();
    if (!repository.find(filter.code)) {
        return {QueryStatus::NOT_FOUND, {}};
    }

    QueryResult<StockMovement> result{QueryStatus::SUCCESS, {}};
    for (const persistence::MovementRecord& saved : repository.history(filter.code, page)) {
        result.items.add(movementOf(saved));
    }

    return result;
}

QueryResult<StockMovement> readPersistentHistory(const StockService& stock, const std::string& code,
                                                 const std::string& actor, int limit, int offset) {
    return dynamic_cast<const PersistentStockService&>(stock).historyPage(code, actor, {limit, offset});
}

MovementTotals PersistentStockService::movementTotals() const {
    const persistence::UnitOfWorkHandle work = storage_->createUnitOfWork();
    MovementTotals totals;
    for (const persistence::MovementCount& group : work->stock().movementCounts()) {
        const std::size_t count = static_cast<std::size_t>(group.count);
        switch (movementType(group.kind)) {
            case MovementType::Receipt:
                totals.receipts = count;
                break;
            case MovementType::Withdrawal:
                totals.withdrawals = count;
                break;
            case MovementType::Adjustment:
                totals.adjustments = count;
                break;
        }
        totals.total += count;
    }

    return totals;
}

StockServicePtr createPersistentStockService(const persistence::SqliteConfig& config,
                                             StockPermissionCheck permissionCheck, StockClockUtc clock) {
    persistence::FactoryHandle storage = persistence::createSqliteFactory(config);
    return StockServicePtr{new PersistentStockService(std::move(storage), std::move(permissionCheck),
                                                     std::move(clock))};
}

} // namespace gestao::integration
