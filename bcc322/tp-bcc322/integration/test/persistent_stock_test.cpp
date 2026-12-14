#include "persistent_scenario_stock.hpp"
#include "../../test/acceptance/scenarios.hpp"

#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace gp = gestao::persistence;
namespace gi = gestao::integration;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool permit(const std::string& actor, StockAction action) {
    if (action == StockAction::Query) {
        return actor == "leitor";
    }
    if (action == StockAction::Adjustment) {
        return actor == "gestor";
    }
    return actor == "estoquista";
}

namespace {

class UnavailableStorage final : public gp::PersistenceFactory {
public:
    gp::UnitOfWorkHandle createUnitOfWork() const override {
        throw gp::ConnectionError("O armazenamento nao deve ser acessado");
    }

    void destroy() noexcept override {
        delete this;
    }
};

class CommitFaultUnit final : public gp::UnitOfWork {
public:
    CommitFaultUnit(gp::UnitOfWorkHandle work, bool& failNextCommit, bool commitFirst)
        : work_(std::move(work)), failNextCommit_(failNextCommit), commitFirst_(commitFirst) {}

    gp::StockRepository& stock() override {
        return work_->stock();
    }

    void commit() override {
        if (!failNextCommit_) {
            work_->commit();
            return;
        }
        failNextCommit_ = false;
        if (commitFirst_) {
            work_->commit();
        } else {
            work_->rollback();
        }
        throw gp::CommitOutcomeUnknownError("Falha injetada no retorno do commit");
    }

    void rollback() override {
        work_->rollback();
    }

    void destroy() noexcept override {
        delete this;
    }

private:
    gp::UnitOfWorkHandle work_;
    bool& failNextCommit_;
    bool commitFirst_;
};

class CommitFaultStorage final : public gp::PersistenceFactory {
public:
    CommitFaultStorage(gp::FactoryHandle storage, bool& failNextCommit, bool commitFirst)
        : storage_(std::move(storage)), failNextCommit_(failNextCommit), commitFirst_(commitFirst) {}

    gp::UnitOfWorkHandle createUnitOfWork() const override {
        if (opensBeforeOneFailure == 0) {
            opensBeforeOneFailure = -1;
            throw gp::ConnectionError("Falha injetada na abertura da unidade");
        }
        if (opensBeforeOneFailure > 0) {
            --opensBeforeOneFailure;
        }
        if (unavailableAfterCommit && !failNextCommit_) {
            throw gp::ConnectionError("Falha injetada na consulta de confirmacao");
        }
        return gp::UnitOfWorkHandle{
            new CommitFaultUnit(storage_->createUnitOfWork(), failNextCommit_, commitFirst_)};
    }

    bool unavailableAfterCommit = false;
    mutable int opensBeforeOneFailure = -1;

    void destroy() noexcept override {
        delete this;
    }

private:
    gp::FactoryHandle storage_;
    bool& failNextCommit_;
    bool commitFirst_;
};

void authorizationAndFiltersPrecedeStorage() {
    gi::PersistentStockService stock(gp::FactoryHandle{new UnavailableStorage}, permit);
    require(stock.recordReceipt({"piso", 1, "NF"}, "visitante").status == OperationStatus::ACCESS_DENIED,
            "Entrada negada acessou o armazenamento");
    require(stock.query({"piso", ""}, "visitante").status == QueryStatus::ACCESS_DENIED,
            "Consulta negada acessou o armazenamento");
    require(stock.recordReceipt({"@", 1, "NF"}, "estoquista").status == OperationStatus::INVALID_CODE,
            "Codigo invalido acessou o armazenamento");
    require(stock.query({"", ""}, "leitor").status == QueryStatus::FILTER_REQUIRED,
            "Consulta sem filtros acessou o armazenamento");
}

void clockKeepsStateBetweenMovements() {
    const ScenarioDatabase database;
    StockClockUtc clock = [tick = 0]() mutable {
        return "2026-12-09T12:00:0" + std::to_string(++tick) + "Z";
    };
    gi::PersistentStockService stock(gp::createSqliteFactory(database.config()), permit, std::move(clock));
    stock.registerProduct({"piso", "Piso", "unidade", 0});
    require(stock.recordReceipt({"piso", 1, "NF 1"}, "estoquista").success, "Primeira entrada falhou");
    require(stock.adjustInventory({"piso", 1, ""}, "gestor").status == OperationStatus::NO_CHANGE,
            "Contagem igual deveria ser no-change");
    require(stock.recordReceipt({"piso", 1, "NF 2"}, "estoquista").success, "Segunda entrada falhou");

    const std::vector<StockMovement> history = stock.history();
    require(history.size() == 2 && history[0].utcTimestamp == "2026-12-09T12:00:01Z" &&
                history[1].utcTimestamp == "2026-12-09T12:00:02Z",
            "O relogio deve avancar apenas nas movimentacoes");
}

void queryMatchesAcrossPages() {
    const ScenarioDatabase database;
    const gp::FactoryHandle factory = gp::createSqliteFactory(database.config());
    const gp::UnitOfWorkHandle seed = factory->createUnitOfWork();
    for (int index = 0; index < 1000; ++index) {
        seed->stock().add({"a-" + std::to_string(index), "Areia", "kg", 3, 1000, 0});
    }
    seed->stock().add({"z-1", "Piso \xC3\x81gata", "unidade", 0, 3000, 0});
    seed->commit();

    gi::PersistentStockService stock(gp::createSqliteFactory(database.config()), permit);
    const QueryResult<StockPosition> result = stock.query({"", "\xC3\xA1GATA"}, "leitor");
    require(result.status == QueryStatus::SUCCESS && result.items.size() == 1 &&
                result.items.at(0).code == "z-1",
            "Consulta Unicode deve encontrar itens em paginas posteriores");
    require(stock.query({"z-1", "agata"}, "leitor").status == QueryStatus::NOT_FOUND,
            "Consulta RF01 deve preservar acentos");
}

void invalidStoredBalanceCannotBeMoved() {
    const ScenarioDatabase database;
    const gp::FactoryHandle factory = gp::createSqliteFactory(database.config());
    const gp::UnitOfWorkHandle seed = factory->createUnitOfWork();
    seed->stock().add({"piso", "Piso", "unidade", 0, 500, 0});
    seed->commit();

    gi::PersistentStockService stock(gp::createSqliteFactory(database.config()), permit);
    bool rejected = false;
    try {
        stock.recordReceipt({"piso", 1, "NF"}, "estoquista");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected && stock.history().empty(), "Saldo armazenado fora da precisao RF01 deve ser rejeitado");
}

class AdjustDuringWithdrawal final : public Rule<WithdrawalData> {
public:
    explicit AdjustDuringWithdrawal(StockService& writer) : writer_(writer) {}

    bool allows(const WithdrawalData&) const override {
        require(writer_.adjustInventory({"piso", 1, "contagem"}, "gestor").success,
                "Ajuste concorrente falhou");
        return true;
    }

private:
    StockService& writer_;
};

void conflictReevaluatesWithdrawal() {
    const ScenarioDatabase database;
    gi::PersistentStockService writer(gp::createSqliteFactory(database.config()), permit);
    writer.registerProduct({"piso", "Piso", "unidade", 0});
    require(writer.recordReceipt({"piso", 10, "NF"}, "estoquista").success, "Entrada inicial falhou");
    int authorizationCalls = 0;
    gi::PersistentStockService stock(
        gp::createSqliteFactory(database.config()), [&](const std::string& actor, StockAction action) {
            ++authorizationCalls;
            return permit(actor, action);
        });
    stock.addWithdrawalRule(std::make_shared<AdjustDuringWithdrawal>(writer));
    const OperationResult result = stock.recordWithdrawal({"piso", 5, "pedido", WithdrawalPurpose::ORDER},
                                                          "estoquista");
    require(result.status == OperationStatus::INSUFFICIENT_BALANCE && !result.movementId &&
                authorizationCalls == 2 && stock.history().size() == 2,
            "Retirada deve reavaliar autorizacao e saldo apos conflito");
}

void reconcileUnknownCommit(bool commitFirst) {
    const ScenarioDatabase database;
    bool failNextCommit = false;
    gi::PersistentStockService stock(
        gp::FactoryHandle{new CommitFaultStorage(gp::createSqliteFactory(database.config()),
                                                failNextCommit, commitFirst)},
        permit);
    stock.registerProduct({"piso", "Piso", "unidade", 0});
    failNextCommit = true;
    bool unknown = false;
    try {
        const OperationResult result = stock.recordReceipt({"piso", 1, "NF"}, "estoquista");
        require(commitFirst && result.success && result.movementId == "MOV-1",
                "Commit confirmado deveria ser recuperado pelo operationId");
    } catch (const gp::CommitOutcomeUnknownError&) {
        unknown = true;
    }
    require(unknown != commitFirst && stock.history().size() == (commitFirst ? 1U : 0U),
            "Commit incerto nao deve provocar uma nova escrita");
}

void retryAfterUnavailableConfirmation(bool commitFirst) {
    const ScenarioDatabase database;
    bool failNextCommit = false;
    CommitFaultStorage* faults =
        new CommitFaultStorage(gp::createSqliteFactory(database.config()), failNextCommit, commitFirst);
    gi::PersistentStockService stock(gp::FactoryHandle{faults}, permit);
    stock.registerProduct({"piso", "Piso", "unidade", 0});
    const ReceiptData receipt{"piso", 1, "NF"};

    failNextCommit = true;
    faults->unavailableAfterCommit = true;
    for (int attempt = 0; attempt < 2; ++attempt) {
        bool unknown = false;
        try {
            stock.recordReceipt(receipt, "estoquista");
        } catch (const gp::CommitOutcomeUnknownError&) {
            unknown = true;
        }
        require(unknown, "Reenvio com confirmacao indisponivel precisa continuar incerto");
    }

    faults->unavailableAfterCommit = false;
    require(stock.recordReceipt({"piso", 2, "NF"}, "estoquista").success,
            "Uma quantidade diferente deve ser tratada como nova entrada");
    const OperationResult retried = stock.recordReceipt(receipt, "estoquista");
    std::string expectedId = "MOV-2";
    double expectedBalance = 3;
    if (commitFirst) {
        expectedId = "MOV-1";
        expectedBalance = 1;
    }
    require(retried.success && retried.movementId == expectedId && retried.newBalance == expectedBalance &&
                stock.history().size() == 2 && stock.query({"piso", ""}, "leitor").items.at(0).recordedBalance == 3,
            "Reenvio deve recuperar a entrada original ou reaplicar apenas a entrada revertida");
    require(stock.recordReceipt(receipt, "estoquista").movementId == "MOV-3" && stock.history().size() == 3,
            "Uma entrada identica apos confirmacao deve continuar permitida");
}

void recoverAdjustmentBeforeCheckingBalance() {
    const ScenarioDatabase database;
    bool failNextCommit = false;
    CommitFaultStorage* faults =
        new CommitFaultStorage(gp::createSqliteFactory(database.config()), failNextCommit, true);
    gi::PersistentStockService stock(gp::FactoryHandle{faults}, permit);
    stock.registerProduct({"piso", "Piso", "unidade", 0});
    const AdjustmentData adjustment{"piso", 5, "contagem"};

    failNextCommit = true;
    faults->unavailableAfterCommit = true;
    bool unknown = false;
    try {
        stock.adjustInventory(adjustment, "gestor");
    } catch (const gp::CommitOutcomeUnknownError&) {
        unknown = true;
    }
    require(unknown, "A confirmacao do ajuste deve falhar no primeiro envio");

    faults->unavailableAfterCommit = false;
    const OperationResult recovered = stock.adjustInventory(adjustment, "gestor");
    require(recovered.status == OperationStatus::SUCCESS && recovered.movementId == "MOV-1" &&
                recovered.newBalance == 5 && stock.history().size() == 1,
            "Reenvio deve confirmar o ajuste original mesmo quando o saldo ja foi atualizado");
    require(stock.adjustInventory(adjustment, "gestor").status == OperationStatus::NO_CHANGE,
            "Ajuste identico apos confirmacao deve ser avaliado normalmente");
}

void recoverAfterServiceRestart(bool commitFirst) {
    const ScenarioDatabase database;
    const ReceiptData receipt{"piso", 2, "NF \"1\""};
    bool failNextCommit = false;
    {
        CommitFaultStorage* faults =
            new CommitFaultStorage(gp::createSqliteFactory(database.config()), failNextCommit, commitFirst);
        gi::PersistentStockService stock(gp::FactoryHandle{faults}, permit);
        stock.registerProduct({"piso", "Piso", "unidade", 0});
        failNextCommit = true;
        faults->unavailableAfterCommit = true;
        bool unknown = false;
        try {
            stock.recordReceipt(receipt, "estoquista");
        } catch (const gp::CommitOutcomeUnknownError&) {
            unknown = true;
        }
        require(unknown, "Injecao da falha deve impedir a confirmacao antes da reabertura");
    }

    gi::PersistentStockService reopened(gp::createSqliteFactory(database.config()), permit);
    const OperationResult result = reopened.recordReceipt(receipt, "estoquista");
    require(result.success && result.movementId == "MOV-1" && result.previousBalance == 0 &&
                result.newBalance == 2 && reopened.history().size() == 1,
            "Reabertura deve recuperar ou reaplicar a entrada com uma unica movimentacao");
    require(reopened.recordReceipt(receipt, "estoquista").movementId == "MOV-2",
            "Uma nova entrada igual deve produzir movimento depois da confirmacao");
}

void acknowledgementFailurePreservesConfirmedResult() {
    const ScenarioDatabase database;
    bool failNextCommit = false;
    CommitFaultStorage* faults =
        new CommitFaultStorage(gp::createSqliteFactory(database.config()), failNextCommit, false);
    gi::PersistentStockService stock(gp::FactoryHandle{faults}, permit);
    stock.registerProduct({"piso", "Piso", "unidade", 0});
    const ReceiptData receipt{"piso", 1, "NF"};

    faults->opensBeforeOneFailure = 1;
    require(stock.recordReceipt(receipt, "estoquista").movementId == "MOV-1" &&
                faults->opensBeforeOneFailure == -1,
            "Falha ao limpar o marcador nao deve invalidar o resultado confirmado");
    require(stock.recordReceipt(receipt, "estoquista").movementId == "MOV-2" && stock.history().size() == 2,
            "Nova entrada identica deve ser gravada depois da limpeza do marcador anterior");
}

} // namespace

int main() {
    authorizationAndFiltersPrecedeStorage();
    clockKeepsStateBetweenMovements();
    queryMatchesAcrossPages();
    invalidStoredBalanceCannotBeMoved();
    conflictReevaluatesWithdrawal();
    reconcileUnknownCommit(true);
    reconcileUnknownCommit(false);
    retryAfterUnavailableConfirmation(true);
    retryAfterUnavailableConfirmation(false);
    recoverAdjustmentBeforeCheckingBalance();
    recoverAfterServiceRestart(true);
    recoverAfterServiceRestart(false);
    acknowledgementFailurePreservesConfirmedResult();
    runAcceptanceScenarios();

    std::random_device random;
    const std::filesystem::path folder = std::filesystem::temp_directory_path() /
        ("gi-persistent-stock-test-" + std::to_string(random()));
    require(std::filesystem::create_directory(folder), "Pasta temporaria ja existe");
    const std::filesystem::path path = folder / "inventory.sqlite";
    std::filesystem::remove(path);

    {
        StockServicePtr service = gi::createPersistentStockService({path.u8string()}, permit);
        gi::PersistentStockService& stock = dynamic_cast<gi::PersistentStockService&>(*service);
        stock.registerProduct({"cimento-cp2", "Cimento CP-II", "saco", 0});
        const OperationResult receipt = stock.recordReceipt({"cimento-cp2", 40, "NF 1"}, "estoquista");
        require(receipt.success && receipt.movementId == "MOV-1", "Entrada nao persistida");
        require(stock.query({"cimento-cp2", ""}, "leitor").items.at(0).recordedBalance == 40,
                "Consulta apos entrada incorreta");
        require(stock.recordReceipt({"cimento-cp2", 2, "NF 2"}, "leitor").status ==
                    OperationStatus::ACCESS_DENIED,
                "Autorizacao da entrada divergente");
        require(stock.recordReceipt({"cimento-cp2", 0, "NF 2"}, "estoquista").status ==
                    OperationStatus::INVALID_QUANTITY,
                "Quantidade invalida foi aceita");
    }

    {
        StockServicePtr service = gi::createPersistentStockService({path.u8string()}, permit);
        gi::PersistentStockService& stock = dynamic_cast<gi::PersistentStockService&>(*service);
        require(stock.query({"cimento-cp2", ""}, "leitor").items.at(0).recordedBalance == 40,
                "Saldo nao sobreviveu a reabertura");
        const OperationResult withdrawal =
            stock.recordWithdrawal({"cimento-cp2", 12, "pedido 1", WithdrawalPurpose::ORDER}, "estoquista");
        require(withdrawal.success && withdrawal.movementId == "MOV-2", "Saida nao persistida");
        const OperationResult adjustment =
            stock.adjustInventory({"cimento-cp2", 25, "contagem"}, "gestor");
        require(adjustment.success && adjustment.movementId == "MOV-3", "Ajuste nao persistido");
        const OperationResult unchanged = stock.adjustInventory({"cimento-cp2", 25, ""}, "gestor");
        require(unchanged.success && unchanged.status == OperationStatus::NO_CHANGE &&
                    !unchanged.movementId,
                "Contagem igual criou movimento");
        require(stock.history().size() == 3, "Historico nao persistido");
        require(stock.query({"", "cimento"}, "leitor").items.at(0).recordedBalance == 25,
                "Consulta por nome incorreta");
        bool duplicateRejected = false;
        try {
            stock.registerProduct({"cimento-cp2", "Duplicado", "saco", 0});
        } catch (const std::invalid_argument&) {
            duplicateRejected = true;
        }
        require(duplicateRejected, "Cadastro duplicado aceito");
    }

    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + "-wal");
    std::filesystem::remove(path.string() + "-shm");
    std::filesystem::remove(folder);
    std::cout << "Estoque persistente: entrada, saida, ajuste e reabertura OK\n";
}
