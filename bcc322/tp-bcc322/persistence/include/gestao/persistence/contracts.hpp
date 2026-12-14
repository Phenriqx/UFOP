/** @file contracts.hpp
 * Contratos de armazenamento independentes de SQLite e da apresentação.
 * Quantidades são inteiros em milésimos; políticas de negócio ficam no serviço.
 */
#ifndef GI_PERSISTENCE_CONTRACTS_HPP
#define GI_PERSISTENCE_CONTRACTS_HPP

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace gestao::persistence {

/** Erros públicos: nenhum tipo ou código do driver atravessa esta fronteira. */
class PersistenceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
class ConnectionError : public PersistenceError {
public:
    using PersistenceError::PersistenceError;
};
class ConflictError : public PersistenceError {
public:
    using PersistenceError::PersistenceError;
};
class ConstraintError : public PersistenceError {
public:
    using PersistenceError::PersistenceError;
};
class ContractError : public PersistenceError {
public:
    using PersistenceError::PersistenceError;
};
class SchemaError : public PersistenceError {
public:
    using PersistenceError::PersistenceError;
};
/** Após este erro, consultar operationId antes de decidir reenviar uma operação. */
class CommitOutcomeUnknownError : public PersistenceError {
public:
    using PersistenceError::PersistenceError;
};

/** Snapshot do agregado persistido; não contém comportamento de negócio. */
struct StockRecord {
    std::string code;
    std::string name;
    std::string unit;
    int decimalPlaces = 0;
    std::int64_t balance = 0; ///< Milésimos; saldo inicial não gera movimento.
    std::int64_t version = 0; ///< Gerenciada exclusivamente pelo repositório.
};

/** Alteração já aprovada pelo serviço. O repositório verifica integridade,
 * versão e unicidade, mas não decide permissões ou políticas de movimentação.
 */
struct StockChange {
    std::string operationId; ///< Chave única fornecida pelo chamador para detectar reenvios.
    std::string code;
    std::int64_t expectedVersion = 0;
    std::int64_t newBalance = 0;
    std::string kind; ///< Identificador de negócio, sem enum fechado no armazenamento.
    std::string actor;
    std::string utcTimestamp;
    std::string reference;
    std::optional<std::string> justification;
    std::optional<std::string> purpose;
};

struct MovementRecord {
    std::int64_t id = 0; ///< Identificador persistente, não reutilizado após commit.
    StockChange change;
    std::int64_t previousBalance = 0;
    std::int64_t newVersion = 0;
};

struct MovementCount {
    std::string kind;
    std::int64_t count = 0;
};

/** Paginação estável por código ou identificador; limit deve estar em [1,1000]. */
struct Page {
    int limit = 100;
    int offset = 0;
};

/** Repositório do agregado estoque: não oferece exclusão do histórico.
 * Referências retornadas pela UnitOfWork só valem durante a vida dessa unidade.
 * Qualquer falha de escrita aborta a unidade inteira, evitando commits parciais.
 */
class StockRepository {
public:
    virtual ~StockRepository() = default;
    virtual std::optional<StockRecord> find(const std::string& code) const = 0;
    virtual std::vector<StockRecord> list(Page page = {}) const = 0;
    virtual void add(const StockRecord& stock) = 0;
    virtual void updateMetadata(const StockRecord& stock, std::int64_t expectedVersion) = 0;
    /** Atualiza saldo e acrescenta movimento juntos, ainda sem confirmar a unidade. */
    virtual MovementRecord recordChange(const StockChange& change) = 0;
    virtual std::optional<MovementRecord> findOperation(const std::string& operationId) const = 0;
    virtual std::vector<MovementRecord> history(const std::string& code, Page page = {}) const = 0;
    /** Associa uma solicitação à sua gravação até a confirmação ao chamador. */
    virtual void trackUnconfirmedMovement(const std::string& request, std::int64_t movementId) = 0;
    virtual std::optional<MovementRecord> findUnconfirmedMovement(const std::string& request) const = 0;
    virtual void acknowledgeMovement(std::int64_t movementId) = 0;
    virtual std::vector<MovementCount> movementCounts() const = 0;
};

/** Deleção virtual executada pela DLL que alocou o objeto. */
struct ModuleDeleter {
    template <class T> void operator()(T* object) const noexcept {
        if (object) {
            object->destroy();
        }
    }
};

class UnitOfWork;
using UnitOfWorkHandle = std::unique_ptr<UnitOfWork, ModuleDeleter>;

/** Unidade curta e restrita à thread criadora. Todos os repositórios usam
 * a mesma transação. Sem change tracking: escritas são explícitas e commit
 * confirma o conjunto. Destruição sem commit desfaz as alterações sem lançar.
 */
class UnitOfWork {
public:
    virtual StockRepository& stock() = 0;
    virtual void commit() = 0;
    virtual void rollback() = 0;
    virtual void destroy() noexcept = 0;

protected:
    virtual ~UnitOfWork() = default;
};

/** Factory injetável. Cada unidade tem conexão própria e pode sobreviver à
 * factory. A DLL precisa permanecer carregada enquanto houver handles vivos.
 */
class PersistenceFactory {
public:
    virtual UnitOfWorkHandle createUnitOfWork() const = 0;
    virtual void destroy() noexcept = 0;

protected:
    virtual ~PersistenceFactory() = default;
};
using FactoryHandle = std::unique_ptr<PersistenceFactory, ModuleDeleter>;

} // namespace gestao::persistence
#endif
