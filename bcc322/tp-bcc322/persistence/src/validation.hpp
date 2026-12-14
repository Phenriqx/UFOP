/** @file validation.hpp Validações estruturais puras, internas ao adaptador.
 * Não incluem driver, conexão ou políticas comerciais; podem ser testadas sem banco.
 */
#ifndef GI_PERSISTENCE_VALIDATION_HPP
#define GI_PERSISTENCE_VALIDATION_HPP
#include "gestao/persistence/sqlite_factory.hpp"
#include <limits>

namespace gestao::persistence::detail {
inline void validateConfig(const SqliteConfig& config) {
    if (config.path.empty() || config.path == ":memory:" || config.path.find('\0') != std::string::npos ||
        config.busyTimeoutMs < 0) {
        throw ContractError("Configuracao SQLite invalida");
    }
}
inline void validatePage(Page page) {
    if (page.limit < 1 || page.limit > 1000 || page.offset < 0) {
        throw ContractError("Paginacao invalida");
    }
}
inline void validateMetadata(const StockRecord& stock) {
    if (stock.code.empty() || stock.name.empty() || stock.unit.empty() || stock.decimalPlaces < 0 ||
        stock.decimalPlaces > 3) {
        throw ConstraintError("Metadados de armazenamento invalidos");
    }
}
inline void validateInitialStock(const StockRecord& stock) {
    validateMetadata(stock);
    if (stock.balance < 0 || stock.version != 0) {
        throw ConstraintError("Saldo ou versao inicial invalida");
    }
}
inline void validateVersion(std::int64_t version) {
    if (version < 0 || version == std::numeric_limits<std::int64_t>::max()) {
        throw ConstraintError("Versao fora do intervalo");
    }
}
inline void validateChange(const StockChange& change) {
    validateVersion(change.expectedVersion);
    if (change.operationId.empty() || change.newBalance < 0 || change.kind.empty() || change.actor.empty() ||
        change.utcTimestamp.empty()) {
        throw ConstraintError("Movimentacao incompleta");
    }
}
} // namespace gestao::persistence::detail
#endif
