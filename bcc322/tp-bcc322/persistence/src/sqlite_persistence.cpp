// O driver e os detalhes de esquema ficam privados neste adaptador.
#include "gestao/persistence/sqlite_quote_records.hpp"
#include "gestao/persistence/sqlite_physical_counts.hpp"
#include "estoque/types.hpp"
#include "sqlite3.h"
#include "validation.hpp"

#include <limits>
#include <thread>
#include <utility>

namespace gestao::persistence {
namespace {

// Não repassamos mensagens do driver, que podem conter caminhos e dados SQL.
[[noreturn]] void databaseError(int result) {
    switch (result & 0xff) {
        case SQLITE_BUSY:
        case SQLITE_LOCKED:
            throw ConflictError("Conflito de acesso; reinicie a unidade");
        case SQLITE_CONSTRAINT:
            throw ConstraintError("Restricao de integridade violada");
        case SQLITE_CANTOPEN:
            throw ConnectionError("Nao foi possivel abrir o banco");
        default:
            throw PersistenceError("Falha no armazenamento SQLite");
    }
}

void check(int result) {
    if (result != SQLITE_OK) {
        databaseError(result);
    }
}

/** Conexão RAII exclusiva de uma unidade; nunca é compartilhada pelos repositórios
 * de unidades diferentes. FULLMUTEX também torna o cleanup defensivo seguro.
 */
class Connection {
public:
    explicit Connection(const SqliteConfig& config) {
        const int result =
            sqlite3_open_v2(config.path.c_str(), &db_,
                            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
        if (result != SQLITE_OK) {
            sqlite3_close(db_);
            db_ = nullptr;
            throw ConnectionError("Nao foi possivel abrir o banco");
        }
        try {
            check(sqlite3_extended_result_codes(db_, 1));
            check(sqlite3_busy_timeout(db_, config.busyTimeoutMs));
            exec("PRAGMA foreign_keys=ON");
            exec("PRAGMA synchronous=FULL");
        } catch (...) {
            sqlite3_close(db_);
            throw;
        }
    }
    ~Connection() {
        sqlite3_close(db_);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    sqlite3* get() const noexcept {
        return db_;
    }
    void exec(const char* sql) {
        check(sqlite3_exec(db_, sql, nullptr, nullptr, nullptr));
    }
    void rollbackNoThrow() noexcept {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    }

private:
    sqlite3* db_ = nullptr;
};

/** Prepared statements: valores nunca são concatenados ao SQL. */
class Statement {
public:
    Statement(Connection& connection, const char* sql) {
        check(sqlite3_prepare_v2(connection.get(), sql, -1, &statement_, nullptr));
    }
    ~Statement() {
        sqlite3_finalize(statement_);
    }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    void bind(int position, const std::string& value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            throw ContractError("Texto excede o limite de armazenamento");
        }
        check(sqlite3_bind_text(statement_, position, value.data(), static_cast<int>(value.size()),
                                SQLITE_TRANSIENT));
    }
    void bind(int position, std::int64_t value) {
        check(sqlite3_bind_int64(statement_, position, value));
    }
    void bind(int position, const std::optional<std::string>& value) {
        if (value) {
            bind(position, *value);
        } else {
            check(sqlite3_bind_null(statement_, position));
        }
    }
    bool next() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) {
            return true;
        }
        if (result == SQLITE_DONE) {
            return false;
        }
        databaseError(result);
    }
    std::int64_t integer(int column) const {
        return sqlite3_column_int64(statement_, column);
    }
    std::optional<std::int64_t> optionalInteger(int column) const {
        if (sqlite3_column_type(statement_, column) == SQLITE_NULL) {
            return std::nullopt;
        }
        return integer(column);
    }
    double real(int column) const {
        return sqlite3_column_double(statement_, column);
    }
    std::string text(int column) const {
        const unsigned char* data = sqlite3_column_text(statement_, column);
        const int size = sqlite3_column_bytes(statement_, column);
        if (data == nullptr) {
            return {};
        }

        return std::string(reinterpret_cast<const char*>(data), size);
    }
    std::optional<std::string> optionalText(int column) const {
        if (sqlite3_column_type(statement_, column) == SQLITE_NULL) {
            return std::nullopt;
        }
        return text(column);
    }

private:
    sqlite3_stmt* statement_ = nullptr;
};

// Leitores centralizados evitam divergência entre consultas do mesmo registro.
StockRecord readStock(const Statement& row) {
    return {row.text(0),    row.text(1),   row.text(2), static_cast<int>(row.integer(3)),
            row.integer(4), row.integer(5)};
}

MovementRecord readMovement(const Statement& row) {
    MovementRecord record;
    record.id = row.integer(0);
    record.change = {row.text(1), row.text(2), row.integer(3), row.integer(4),      row.text(5),
                     row.text(6), row.text(7), row.text(8),    row.optionalText(9), row.optionalText(10)};
    record.previousBalance = row.integer(11);
    record.newVersion = row.integer(12);
    return record;
}

using detail::validateMetadata;
using detail::validatePage;
using detail::validateVersion;

/** Migração inicial transacional. Não abrimos um esquema futuro silenciosamente.
 * Identificador de aplicação evita tratar outro banco SQLite como nosso banco.
 */
void migrate(Connection& connection) {
    connection.exec("BEGIN IMMEDIATE");
    try {
        int version = 0;
        int application = 0;
        {
            Statement row(connection, "PRAGMA user_version");
            row.next();
            version = static_cast<int>(row.integer(0));
        }
        {
            Statement row(connection, "PRAGMA application_id");
            row.next();
            application = static_cast<int>(row.integer(0));
        }
        if (version < 0 || version > 4 || (version != 0 && application != 1195987796) ||
            (application != 0 && application != 1195987796)) {
            throw SchemaError("Banco pertence a outro aplicativo ou versao de esquema");
        }
        if (version == 0) {
            // Nunca adota silenciosamente tabelas pré-existentes de outro sistema.
            Statement tables(
                connection,
                "SELECT 1 FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' LIMIT 1");
            if (tables.next()) {
                throw SchemaError("Banco nao vazio sem versao reconhecida");
            }
            connection.exec("CREATE TABLE stock("
                            "code TEXT PRIMARY KEY NOT NULL CHECK(length(code)>0),"
                            "name TEXT NOT NULL CHECK(length(name)>0),"
                            "unit TEXT NOT NULL CHECK(length(unit)>0),"
                            "decimal_places INTEGER NOT NULL CHECK(decimal_places BETWEEN 0 AND 3),"
                            "balance INTEGER NOT NULL CHECK(balance>=0),"
                            "version INTEGER NOT NULL CHECK(version>=0)) STRICT;"
                            "CREATE TABLE movements("
                            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                            "operation_id TEXT NOT NULL UNIQUE CHECK(length(operation_id)>0),"
                            "code TEXT NOT NULL REFERENCES stock(code),"
                            "expected_version INTEGER NOT NULL CHECK(expected_version>=0),"
                            "new_balance INTEGER NOT NULL CHECK(new_balance>=0),"
                            "kind TEXT NOT NULL CHECK(length(kind)>0),"
                            "actor TEXT NOT NULL CHECK(length(actor)>0),"
                            "utc_timestamp TEXT NOT NULL CHECK(length(utc_timestamp)>0),"
                            "reference TEXT NOT NULL, justification TEXT, purpose TEXT,"
                            "previous_balance INTEGER NOT NULL CHECK(previous_balance>=0),"
                            "new_version INTEGER NOT NULL CHECK(new_version=expected_version+1),"
                            "UNIQUE(code,new_version)) STRICT;"
                            "CREATE INDEX movement_product_order ON movements(code,id);"
                            "PRAGMA application_id=1195987796;");
        }
        if (version < 2) {
            connection.exec("CREATE TABLE unconfirmed_movements("
                            "request TEXT PRIMARY KEY NOT NULL,"
                            "movement_id INTEGER NOT NULL UNIQUE REFERENCES movements(id)) STRICT;"
                            "CREATE INDEX movement_kind ON movements(kind);"
                            "PRAGMA user_version=2;");
        }
        if (version < 3) {
            connection.exec("CREATE TABLE quote_records("
                            "number INTEGER PRIMARY KEY AUTOINCREMENT CHECK(number BETWEEN 1 AND 2147483647),"
                            "requested_at INTEGER NOT NULL CHECK(requested_at>=0),"
                            "pdf_version INTEGER NOT NULL DEFAULT 0 CHECK(pdf_version BETWEEN 0 AND 2147483647),"
                            "issued_at INTEGER, first_sent_at INTEGER,"
                            "CHECK((pdf_version=0 AND issued_at IS NULL) OR "
                            "(pdf_version>0 AND issued_at IS NOT NULL AND issued_at>=requested_at)),"
                            "CHECK(first_sent_at IS NULL OR (issued_at IS NOT NULL AND first_sent_at>=issued_at))) STRICT;"
                            "CREATE INDEX quote_request_date ON quote_records(requested_at);"
                            "PRAGMA user_version=3;");
        }
        if (version < 4) {
            connection.exec("CREATE TABLE inventory_count_sessions("
                            "month TEXT PRIMARY KEY NOT NULL, opened_at INTEGER NOT NULL CHECK(opened_at>=0),"
                            "closed_at INTEGER CHECK(closed_at>=opened_at)) STRICT;"
                            "CREATE TABLE inventory_count_plan("
                            "month TEXT NOT NULL REFERENCES inventory_count_sessions(month),"
                            "code TEXT NOT NULL REFERENCES stock(code), PRIMARY KEY(month,code)) STRICT;"
                            "CREATE TABLE inventory_counts("
                            "month TEXT NOT NULL, code TEXT NOT NULL,"
                            "stock_version INTEGER NOT NULL CHECK(stock_version>=0),"
                            "reference_balance INTEGER NOT NULL CHECK(reference_balance>=0),"
                            "physical_balance INTEGER NOT NULL CHECK(physical_balance>=0),"
                            "recorded_at INTEGER NOT NULL CHECK(recorded_at>=0),"
                            "actor TEXT NOT NULL CHECK(length(actor)>0),"
                            "revision INTEGER NOT NULL CHECK(revision>0), PRIMARY KEY(month,code),"
                            "FOREIGN KEY(month,code) REFERENCES inventory_count_plan(month,code)) STRICT;"
                            "PRAGMA user_version=4;");
        }
        connection.exec("COMMIT");
    } catch (...) {
        connection.rollbackNoThrow();
        throw;
    }
}

/** Uma unidade possui seu único repositório por composição da implementação.
 * Novos agregados poderão compartilhar a conexão sem expô-la no contrato.
 */
class SqliteUnit final : public UnitOfWork, private StockRepository {
public:
    explicit SqliteUnit(const SqliteConfig& config)
        : connection_(config), owner_(std::this_thread::get_id()) {
        connection_.exec("BEGIN DEFERRED");
    }
    ~SqliteUnit() override {
        if (active_) {
            connection_.rollbackNoThrow();
        }
    }
    void destroy() noexcept override {
        delete this;
    }
    StockRepository& stock() override {
        ensureActive();
        return *this;
    }
    void commit() override {
        ensureActive();
        const int result = sqlite3_exec(connection_.get(), "COMMIT", nullptr, nullptr, nullptr);
        if (result == SQLITE_OK) {
            active_ = false;
            return;
        }
        abort();
        const int primary = result & 0xff;
        if (primary == SQLITE_BUSY || primary == SQLITE_LOCKED || primary == SQLITE_CONSTRAINT) {
            databaseError(result);
        }
        // Erros de I/O no commit não autorizam um reenvio cego.
        throw CommitOutcomeUnknownError("Resultado de commit desconhecido; consulte operationId");
    }
    void rollback() override {
        ensureActive();
        try {
            connection_.exec("ROLLBACK");
        } catch (...) {
            active_ = false;
            throw;
        }
        active_ = false;
    }

private:
    void ensureActive() const {
        if (owner_ != std::this_thread::get_id()) {
            throw ContractError("Unidade restrita a thread criadora");
        }
        if (!active_) {
            throw ContractError("Unidade ja encerrada");
        }
    }
    void abort() noexcept {
        connection_.rollbackNoThrow();
        active_ = false;
    }
    std::optional<StockRecord> find(const std::string& code) const override {
        ensureActive();
        Statement row(connection_,
                      "SELECT code,name,unit,decimal_places,balance,version FROM stock WHERE code=?");
        row.bind(1, code);
        if (!row.next()) {
            return std::nullopt;
        }
        return readStock(row);
    }
    std::vector<StockRecord> list(Page page) const override {
        ensureActive();
        validatePage(page);
        Statement row(connection_, "SELECT code,name,unit,decimal_places,balance,version FROM stock ORDER BY "
                                   "code COLLATE BINARY LIMIT ? OFFSET ?");
        row.bind(1, page.limit);
        row.bind(2, page.offset);
        std::vector<StockRecord> records;
        while (row.next()) {
            records.push_back(readStock(row));
        }
        return records;
    }
    void add(const StockRecord& stock) override {
        ensureActive();
        try {
            detail::validateInitialStock(stock);
            Statement insert(
                connection_,
                "INSERT INTO stock(code,name,unit,decimal_places,balance,version) VALUES(?,?,?,?,?,0)");
            insert.bind(1, stock.code);
            insert.bind(2, stock.name);
            insert.bind(3, stock.unit);
            insert.bind(4, stock.decimalPlaces);
            insert.bind(5, stock.balance);
            insert.next();
        } catch (...) {
            abort();
            throw;
        }
    }
    void updateMetadata(const StockRecord& stock, std::int64_t expectedVersion) override {
        ensureActive();
        try {
            validateMetadata(stock);
            validateVersion(expectedVersion);
            Statement update(connection_, "UPDATE stock SET name=?,unit=?,decimal_places=?,version=version+1 "
                                          "WHERE code=? AND version=?");
            update.bind(1, stock.name);
            update.bind(2, stock.unit);
            update.bind(3, stock.decimalPlaces);
            update.bind(4, stock.code);
            update.bind(5, expectedVersion);
            update.next();
            if (sqlite3_changes(connection_.get()) != 1) {
                throw ConflictError("Produto ausente ou versao desatualizada");
            }
        } catch (...) {
            abort();
            throw;
        }
    }
    MovementRecord recordChange(const StockChange& change) override {
        ensureActive();
        try {
            detail::validateChange(change);
            const std::optional<StockRecord> previous = find(change.code);
            if (!previous || previous->version != change.expectedVersion) {
                throw ConflictError("Produto ausente ou versao desatualizada");
            }
            // Prepara o resultado antes das escritas; qualquer exceção aborta tudo.
            MovementRecord record{0, change, previous->balance, change.expectedVersion + 1};
            Statement update(connection_,
                             "UPDATE stock SET balance=?,version=version+1 WHERE code=? AND version=?");
            update.bind(1, change.newBalance);
            update.bind(2, change.code);
            update.bind(3, change.expectedVersion);
            update.next();
            if (sqlite3_changes(connection_.get()) != 1) {
                throw ConflictError("Saldo alterado por outra operacao");
            }
            Statement insert(
                connection_,
                "INSERT INTO "
                "movements(operation_id,code,expected_version,new_balance,kind,actor,utc_timestamp,reference,"
                "justification,purpose,previous_balance,new_version) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)");
            insert.bind(1, change.operationId);
            insert.bind(2, change.code);
            insert.bind(3, change.expectedVersion);
            insert.bind(4, change.newBalance);
            insert.bind(5, change.kind);
            insert.bind(6, change.actor);
            insert.bind(7, change.utcTimestamp);
            insert.bind(8, change.reference);
            insert.bind(9, change.justification);
            insert.bind(10, change.purpose);
            insert.bind(11, previous->balance);
            insert.bind(12, record.newVersion);
            insert.next();
            record.id = sqlite3_last_insert_rowid(connection_.get());
            return record;
        } catch (...) {
            abort();
            throw;
        }
    }
    std::optional<MovementRecord> findOperation(const std::string& operationId) const override {
        ensureActive();
        Statement row(
            connection_,
            "SELECT "
            "id,operation_id,code,expected_version,new_balance,kind,actor,utc_timestamp,reference,"
            "justification,purpose,previous_balance,new_version FROM movements WHERE operation_id=?");
        row.bind(1, operationId);
        if (!row.next()) {
            return std::nullopt;
        }
        return readMovement(row);
    }
    std::vector<MovementRecord> history(const std::string& code, Page page) const override {
        ensureActive();
        validatePage(page);
        Statement row(connection_, "SELECT "
                                   "id,operation_id,code,expected_version,new_balance,kind,actor,utc_"
                                   "timestamp,reference,justification,purpose,previous_balance,new_version "
                                   "FROM movements WHERE code=? ORDER BY id LIMIT ? OFFSET ?");
        row.bind(1, code);
        row.bind(2, page.limit);
        row.bind(3, page.offset);
        std::vector<MovementRecord> records;
        while (row.next()) {
            records.push_back(readMovement(row));
        }
        return records;
    }

    void trackUnconfirmedMovement(const std::string& request, std::int64_t movementId) override {
        ensureActive();
        try {
            Statement insert(connection_, "INSERT INTO unconfirmed_movements(request,movement_id) VALUES(?,?)");
            insert.bind(1, request);
            insert.bind(2, movementId);
            insert.next();
        } catch (...) {
            abort();
            throw;
        }
    }

    std::optional<MovementRecord> findUnconfirmedMovement(const std::string& request) const override {
        ensureActive();
        Statement row(connection_, "SELECT id,operation_id,code,expected_version,new_balance,kind,actor,"
                                   "utc_timestamp,reference,justification,purpose,previous_balance,new_version "
                                   "FROM movements JOIN unconfirmed_movements ON id=movement_id WHERE request=?");
        row.bind(1, request);
        if (!row.next()) {
            return std::nullopt;
        }

        return readMovement(row);
    }

    void acknowledgeMovement(std::int64_t movementId) override {
        ensureActive();
        try {
            Statement remove(connection_, "DELETE FROM unconfirmed_movements WHERE movement_id=?");
            remove.bind(1, movementId);
            remove.next();
        } catch (...) {
            abort();
            throw;
        }
    }

    std::vector<MovementCount> movementCounts() const override {
        ensureActive();
        Statement row(connection_, "SELECT kind, COUNT(*) FROM movements GROUP BY kind");
        std::vector<MovementCount> counts;
        while (row.next()) {
            counts.push_back({row.text(0), row.integer(1)});
        }

        return counts;
    }

    mutable Connection connection_;
    std::thread::id owner_;
    bool active_ = true;
};

class SqliteFactory final : public PersistenceFactory {
public:
    explicit SqliteFactory(SqliteConfig config) : config_(std::move(config)) {
        detail::validateConfig(config_);
        Connection connection(config_);
        // Valida a identidade antes de alterar o modo de journal de um arquivo.
        migrate(connection);
        // WAL permite leitores durante a escrita. O retorno também precisa ser WAL.
        {
            Statement mode(connection, "PRAGMA journal_mode=WAL");
            if (!mode.next() || mode.text(0) != "wal") {
                throw ConnectionError("Banco nao suporta o modo WAL requerido");
            }
        }
    }
    UnitOfWorkHandle createUnitOfWork() const override {
        return UnitOfWorkHandle(new SqliteUnit(config_));
    }
    void destroy() noexcept override {
        delete this;
    }

private:
    SqliteConfig config_;
};

class SqliteQuoteRecords final : public quotes::QuoteRecords {
public:
    explicit SqliteQuoteRecords(const SqliteConfig& config) : config_(config) {
        detail::validateConfig(config_);
        Connection connection(config_);
        migrate(connection);
    }

    int allocate(quotes::QuoteTime requestedAt) override {
        Connection connection(config_);
        Statement insert(connection, "INSERT INTO quote_records(requested_at) VALUES(?)");
        insert.bind(1, requestedAt);
        insert.next();
        return static_cast<int>(sqlite3_last_insert_rowid(connection.get()));
    }

    std::optional<quotes::QuoteRecord> find(int number) const override {
        Connection connection(config_);
        Statement row(connection, "SELECT number, requested_at, pdf_version, issued_at, first_sent_at "
                                  "FROM quote_records WHERE number=?");
        row.bind(1, number);
        if (!row.next()) {
            return std::nullopt;
        }
        return quotes::QuoteRecord{static_cast<int>(row.integer(0)), row.integer(1),
                                   static_cast<int>(row.integer(2)), row.optionalInteger(3),
                                   row.optionalInteger(4)};
    }

    bool recordIssue(int number, int previousVersion, quotes::QuoteTime issuedAt) override {
        Connection connection(config_);
        Statement update(connection, "UPDATE quote_records SET pdf_version=pdf_version+1, issued_at=?1 "
                                     "WHERE number=?2 AND pdf_version=?3 AND requested_at<=?1 "
                                     "AND first_sent_at IS NULL");
        update.bind(1, issuedAt);
        update.bind(2, number);
        update.bind(3, previousVersion);
        update.next();
        return sqlite3_changes(connection.get()) == 1;
    }

    std::optional<quotes::QuoteTime> recordFirstSend(int number, int version, quotes::QuoteTime sentAt,
                                                    quotes::QuoteTime now) override {
        if (sentAt > now) {
            return std::nullopt;
        }
        Connection connection(config_);
        Statement update(connection, "UPDATE quote_records SET first_sent_at=COALESCE(first_sent_at,?1) "
                                     "WHERE number=?2 AND pdf_version=?3 AND issued_at<=?1 "
                                     "RETURNING first_sent_at");
        update.bind(1, sentAt);
        update.bind(2, number);
        update.bind(3, version);
        if (!update.next()) {
            return std::nullopt;
        }
        const quotes::QuoteTime firstSend = update.integer(0);
        update.next(); // Completes the write before reporting success.
        return firstSend;
    }

    quotes::QuoteTiming summarize(quotes::QuoteTime from, quotes::QuoteTime until,
                                 quotes::QuoteTime cutoff) const override {
        Connection connection(config_);
        Statement row(connection, "WITH cohort AS (SELECT CASE WHEN first_sent_at<=?3 "
                                  "THEN first_sent_at-requested_at END AS elapsed "
                                  "FROM quote_records WHERE requested_at>=?1 AND requested_at<?2 "
                                  "AND requested_at<=?3) "
                                  "SELECT COUNT(elapsed), COUNT(*)-COUNT(elapsed), AVG(elapsed) FROM cohort");
        row.bind(1, from);
        row.bind(2, until);
        row.bind(3, cutoff);
        row.next();
        quotes::QuoteTiming timing{row.integer(0), row.integer(1), std::nullopt};
        if (timing.sent > 0) {
            timing.averageSeconds = row.real(2);
        }
        return timing;
    }

private:
    SqliteConfig config_;
};

class CountTransaction {
public:
    explicit CountTransaction(Connection& connection) : connection_(connection) {
        connection_.exec("BEGIN IMMEDIATE");
    }
    CountTransaction(const CountTransaction&) = delete;
    CountTransaction& operator=(const CountTransaction&) = delete;
    ~CountTransaction() {
        if (active_) {
            connection_.rollbackNoThrow();
        }
    }
    void commit() {
        connection_.exec("COMMIT");
        active_ = false;
    }

private:
    Connection& connection_;
    bool active_ = true;
};

bool validCountMonth(const std::string& month) {
    return month.size() == 7 && month[4] == '-' &&
           month.find_first_not_of("0123456789", 0) == 4 &&
           month.find_first_not_of("0123456789", 5) == std::string::npos &&
           month.substr(0, 4) != "0000" && month.substr(5) >= "01" && month.substr(5) <= "12";
}

std::optional<inventory::CountSession> readCountSession(Connection& connection, const std::string& month) {
    Statement row(connection, "SELECT s.month,s.opened_at,s.closed_at,COUNT(p.code),COUNT(c.code),"
                              "COUNT(CASE WHEN c.physical_balance=c.reference_balance THEN 1 END) "
                              "FROM inventory_count_sessions s LEFT JOIN inventory_count_plan p USING(month) "
                              "LEFT JOIN inventory_counts c ON c.month=p.month AND c.code=p.code "
                              "WHERE s.month=? GROUP BY s.month");
    row.bind(1, month);
    if (!row.next()) {
        return std::nullopt;
    }
    return inventory::CountSession{row.text(0), row.integer(1), row.optionalInteger(2),
                                   row.integer(3), row.integer(4), row.integer(5)};
}

std::optional<inventory::CountProduct> readCountProduct(Connection& connection, const std::string& month,
                                                        const std::string& code) {
    Statement row(connection, "SELECT s.code,s.name,s.unit,s.decimal_places,s.balance,s.version,"
                              "c.reference_balance,c.physical_balance,c.stock_version,c.recorded_at,c.actor,c.revision "
                              "FROM inventory_count_plan p JOIN stock s ON s.code=p.code "
                              "LEFT JOIN inventory_counts c ON c.month=p.month AND c.code=p.code "
                              "WHERE p.month=? AND p.code=?");
    row.bind(1, month);
    row.bind(2, code);
    if (!row.next()) {
        return std::nullopt;
    }
    inventory::CountProduct product{row.text(0), row.text(1), row.text(2), static_cast<int>(row.integer(3)),
                                    row.integer(4), row.integer(5), std::nullopt};
    if (row.optionalInteger(11)) {
        product.observation = inventory::CountObservation{row.integer(6), row.integer(7), row.integer(8),
                                                           row.integer(9), row.text(10), row.integer(11)};
    }
    return product;
}

class SqlitePhysicalCounts final : public inventory::PhysicalCounts {
public:
    explicit SqlitePhysicalCounts(const SqliteConfig& config) : config_(config) {
        detail::validateConfig(config_);
        Connection connection(config_);
        migrate(connection);
    }

    inventory::CountSession openSession(const std::string& month, std::int64_t openedAt) override {
        if (!validCountMonth(month) || openedAt < 0) {
            throw ContractError("Periodo ou horario de contagem invalido");
        }
        Connection connection(config_);
        CountTransaction work(connection);
        Statement open(connection, "INSERT INTO inventory_count_sessions(month,opened_at) VALUES(?,?) "
                                   "ON CONFLICT(month) DO NOTHING");
        open.bind(1, month);
        open.bind(2, openedAt);
        open.next();
        if (sqlite3_changes(connection.get()) == 1) {
            Statement plan(connection, "INSERT INTO inventory_count_plan(month,code) SELECT ?,code FROM stock");
            plan.bind(1, month);
            plan.next();
        }
        const inventory::CountSession session = readCountSession(connection, month).value();
        work.commit();
        return session;
    }

    std::optional<inventory::CountSession> findSession(const std::string& month) const override {
        Connection connection(config_);
        return readCountSession(connection, month);
    }

    std::optional<inventory::CountProduct> findProduct(const std::string& month,
                                                       const std::string& code) const override {
        Connection connection(config_);
        return readCountProduct(connection, month, code);
    }

    std::optional<std::string> nextPending(const std::string& month) const override {
        Connection connection(config_);
        Statement row(connection, "SELECT p.code FROM inventory_count_plan p "
                                  "WHERE p.month=? AND NOT EXISTS (SELECT 1 FROM inventory_counts c "
                                  "WHERE c.month=p.month AND c.code=p.code) ORDER BY p.code LIMIT 1");
        row.bind(1, month);
        if (!row.next()) {
            return std::nullopt;
        }
        return row.text(0);
    }

    inventory::CountStatus confirm(const inventory::CountConfirmation& confirmation) override {
        using inventory::CountStatus;
        if (confirmation.previousRevision < 0 ||
            confirmation.previousRevision == std::numeric_limits<std::int64_t>::max() ||
            confirmation.recordedAt < 0 || confirmation.actor.empty()) {
            throw ContractError("Dados de confirmacao invalidos");
        }
        Connection connection(config_);
        CountTransaction work(connection);
        const std::optional<inventory::CountProduct> product =
            readCountProduct(connection, confirmation.month, confirmation.code);
        if (!product) {
            return CountStatus::ProductNotPlanned;
        }
        const std::int64_t quantity = confirmation.physicalBalance;
        std::int64_t revision = 0;
        if (product->observation) {
            const inventory::CountObservation& existing = *product->observation;
            revision = existing.revision;
            // A retry can arrive after a stock movement or after the session closes.
            if (revision == confirmation.previousRevision + 1 && existing.actor == confirmation.actor &&
                existing.stockVersion == confirmation.stockVersion && existing.physicalBalance == quantity) {
                return CountStatus::AlreadyRecorded;
            }
        }
        {
            Statement session(connection, "SELECT closed_at FROM inventory_count_sessions WHERE month=?");
            session.bind(1, confirmation.month);
            if (!session.next() || session.optionalInteger(0)) {
                return CountStatus::SessionClosed;
            }
        }
        if (product->stockVersion != confirmation.stockVersion) {
            return CountStatus::StockChanged;
        }
        if (revision != confirmation.previousRevision) {
            return CountStatus::CountChanged;
        }
        constexpr int stepByPrecision[] = {1000, 100, 10, 1};
        if (quantity < 0 || quantity > static_cast<std::int64_t>(MAX_QUANTITY) * 1000 ||
            quantity % stepByPrecision[product->decimalPlaces] != 0) {
            return CountStatus::InvalidQuantity;
        }

        Statement record(connection, "INSERT INTO inventory_counts(month,code,stock_version,reference_balance,"
                                     "physical_balance,recorded_at,actor,revision) VALUES(?,?,?,?,?,?,?,?) "
                                     "ON CONFLICT(month,code) DO UPDATE SET stock_version=excluded.stock_version,"
                                     "reference_balance=excluded.reference_balance,physical_balance=excluded.physical_balance,"
                                     "recorded_at=excluded.recorded_at,actor=excluded.actor,revision=excluded.revision");
        record.bind(1, confirmation.month);
        record.bind(2, confirmation.code);
        record.bind(3, product->stockVersion);
        record.bind(4, product->balance);
        record.bind(5, quantity);
        record.bind(6, confirmation.recordedAt);
        record.bind(7, confirmation.actor);
        record.bind(8, revision + 1);
        record.next();
        work.commit();
        return CountStatus::Saved;
    }

    bool closeSession(const std::string& month, std::int64_t closedAt) override {
        Connection connection(config_);
        Statement close(connection, "UPDATE inventory_count_sessions SET closed_at=? WHERE month=? AND closed_at IS NULL");
        close.bind(1, closedAt);
        close.bind(2, month);
        close.next();
        return sqlite3_changes(connection.get()) == 1;
    }

private:
    SqliteConfig config_;
};

} // namespace

FactoryHandle createSqliteFactory(const SqliteConfig& config) {
    return FactoryHandle(new SqliteFactory(config));
}
std::shared_ptr<quotes::QuoteRecords> createSqliteQuoteRecords(const SqliteConfig& config) {
    return std::make_shared<SqliteQuoteRecords>(config);
}
std::shared_ptr<inventory::PhysicalCounts> createSqlitePhysicalCounts(const SqliteConfig& config) {
    return std::make_shared<SqlitePhysicalCounts>(config);
}
} // namespace gestao::persistence
