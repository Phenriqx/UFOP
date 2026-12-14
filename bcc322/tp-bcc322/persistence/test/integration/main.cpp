// Testes especificos do SQLite real, incluindo falha induzida por trigger.
#include "../shared/sqlite_fixture.hpp"
#include "gestao/persistence/sqlite_physical_counts.hpp"
#include "gestao/persistence/sqlite_quote_records.hpp"
#include "sqlite3.h"
#include <thread>
using namespace pt;
namespace {
constexpr const char* removeCountSchema =
    "DROP TABLE inventory_counts; DROP TABLE inventory_count_plan; DROP TABLE inventory_count_sessions;";

void sql(const std::string& path, const char* command) {
    sqlite3* db = nullptr;
    const int opened = sqlite3_open(path.c_str(), &db);
    if (opened != SQLITE_OK) {
        sqlite3_close(db);
        throw std::runtime_error("Falha no fixture SQL");
    }
    const int result = sqlite3_exec(db, command, nullptr, nullptr, nullptr);
    sqlite3_close(db);
    require(result == SQLITE_OK, "Falha ao executar fixture SQL");
}

void roundTripAndReopen() {
    TestDatabase db;
    {
        gp::FactoryHandle factory = db.factory();
        seed(*factory);
    }
    gp::FactoryHandle factory = db.factory();
    const gp::StockRecord saved = read(*factory);
    require(saved.name == product().name && saved.balance == 40000 && saved.version == 0,
            "Dados devem sobreviver a reabertura");
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(unit->stock().history("cimento").empty(), "Carga inicial nao cria movimento");
    require(!unit->stock().find("ausente"), "Ausente deve retornar optional vazio");
}

void quoteFirstSendAndTiming() {
    namespace quotes = gestao::quotes;
    TestDatabase db;
    gp::FactoryHandle stock = db.factory();
    seed(*stock);
    sql(db.path(), removeCountSchema);
    sql(db.path(), "DROP TABLE quote_records; PRAGMA user_version=2;");
    constexpr quotes::QuoteTime requested = 10000;
    int first = 0;
    {
        const std::shared_ptr<quotes::QuoteRecords> store = gp::createSqliteQuoteRecords({db.path()});
        first = store->allocate(requested);
        require(!store->recordFirstSend(first, 0, requested, requested),
                "Orcamento sem emissao nao pode ser enviado");
        require(!store->recordIssue(first, 0, requested - 1), "Emissao anterior ao pedido deve ser rejeitada");
        require(store->recordIssue(first, 0, requested + 300), "Primeira versao deve ser gravada");
        require(store->recordIssue(first, 1, requested + 420), "Nova versao deve ser gravada");
        require(!store->recordIssue(first, 1, requested + 480), "Versao concorrente deve ser rejeitada");
    }
    const std::shared_ptr<quotes::QuoteRecords> store = gp::createSqliteQuoteRecords({db.path()});
    const std::optional<quotes::QuoteRecord> issued = store->find(first);
    require(issued && issued->requestedAt == requested && issued->pdfVersion == 2 &&
                issued->issuedAt == requested + 420 && !issued->sentAt,
            "Solicitacao original e ultima versao devem sobreviver a reabertura");
    require(!store->recordFirstSend(first, 1, requested + 600, requested + 1200),
            "Envio de versao anterior deve ser rejeitado");
    require(!store->recordFirstSend(first, 2, requested + 419, requested + 1200),
            "Envio antes da emissao deve ser rejeitado");
    require(!store->recordFirstSend(first, 2, requested + 1201, requested + 1200),
            "Envio futuro deve ser rejeitado");
    require(store->recordFirstSend(first, 2, requested + 600, requested + 1200) == requested + 600,
            "Primeiro envio deve ser gravado");
    require(store->recordFirstSend(first, 2, requested + 660, requested + 1200) == requested + 600,
            "Reenvio preserva o primeiro horario");
    require(!store->recordIssue(first, 2, requested + 660), "Versao enviada deve ficar bloqueada");
    const int second = store->allocate(requested + 1);
    require(second > first && store->recordIssue(second, 0, requested + 300),
            "Proximo numero deve sobreviver a reabertura");
    require(store->recordFirstSend(second, 1, requested + 1201, requested + 1201) == requested + 1201,
            "Segundo envio deve ser gravado");
    store->allocate(requested + 2);
    store->allocate(requested + 3);

    const quotes::QuoteTiming timing = store->summarize(requested, requested + 3, requested + 1201);
    require(timing.sent == 2 && timing.pending == 1 && timing.averageSeconds == 900.0,
            "Apuracao deve filtrar pelo pedido e calcular a media de 15 minutos");
    const quotes::QuoteTiming early = store->summarize(requested, requested + 3, requested + 2);
    require(early.sent == 0 && early.pending == 3 && !early.averageSeconds,
            "Apuracao anterior aos envios deve manter a media indisponivel");
    require(read(*stock).balance == 40000, "Migracao de orcamentos deve preservar estoque existente");
}

void physicalCountsSnapshotAndReopen() {
    namespace inv = gestao::inventory;
    TestDatabase db;
    gp::FactoryHandle stock = db.factory();
    seed(*stock);
    const std::shared_ptr<gestao::quotes::QuoteRecords> quotes = gp::createSqliteQuoteRecords({db.path()});
    const int quote = quotes->allocate(10000);
    sql(db.path(), removeCountSchema);
    sql(db.path(), "PRAGMA user_version=3;");
    const std::shared_ptr<inv::PhysicalCounts> counts = gp::createSqlitePhysicalCounts({db.path()});
    constexpr const char* month = "2026-12";
    require(counts->openSession(month, 11000).planned == 1, "Sessao deve congelar o catalogo");
    {
        gp::UnitOfWorkHandle work = stock->createUnitOfWork();
        work->stock().add({"novo", "Novo", "unidade", 0, 0, 0});
        work->commit();
    }
    require(counts->openSession(month, 11001).planned == 1 && !counts->findProduct(month, "novo"),
            "Reabrir sessao nao deve alterar o catalogo previsto");
    require(counts->findSession(month)->counted == 0 && counts->nextPending(month) == "cimento",
            "Sessao vazia deve listar produto pendente");
    const inv::CountProduct original = counts->findProduct(month, "cimento").value();
    const inv::CountConfirmation first{month, original.code, original.stockVersion, 0, 38000, 11002, "estoquista"};
    inv::CountConfirmation invalid = first;
    invalid.physicalBalance = 38001;
    require(counts->confirm(invalid) == inv::CountStatus::InvalidQuantity, "Precisao original deve ser respeitada");
    require(counts->confirm(first) == inv::CountStatus::Saved, "Divergencia deve ser registrada");
    {
        gp::UnitOfWorkHandle work = stock->createUnitOfWork();
        require(work->stock().history("cimento").empty(), "Contagem nao deve gerar movimento");
        gp::StockChange adjustment = change("ajuste", "cimento", 0, 38000);
        adjustment.kind = "adjustment";
        adjustment.justification = "Contagem";
        work->stock().recordChange(adjustment);
        work->commit();
    }
    const std::shared_ptr<inv::PhysicalCounts> reopened = gp::createSqlitePhysicalCounts({db.path()});
    const inv::CountProduct saved = reopened->findProduct(month, "cimento").value();
    require(saved.balance == 38000 && saved.observation &&
                saved.observation->referenceBalance == 40000 && saved.observation->physicalBalance == 38000 &&
                saved.observation->recordedAt == 11002 && saved.observation->actor == "estoquista",
            "Ajuste deve preservar a observacao original");
    require(reopened->confirm(first) == inv::CountStatus::AlreadyRecorded && !reopened->nextPending(month),
            "Repeticao precisa preservar a contagem unica mesmo apos ajuste");
    inv::CountConfirmation recount = first;
    recount.previousRevision = saved.observation->revision;
    recount.recordedAt = 11003;
    require(reopened->confirm(recount) == inv::CountStatus::StockChanged,
            "Conferencia com versao antiga deve exigir nova leitura");
    recount.stockVersion = saved.stockVersion;
    require(reopened->confirm(recount) == inv::CountStatus::Saved, "Recontagem explicita deve substituir a observacao");
    require(reopened->findSession(month)->matching == 1, "A nova comparacao deve entrar na apuracao");
    require(reopened->closeSession(month, 11004), "Sessao aberta deve encerrar");
    require(reopened->confirm(recount) == inv::CountStatus::AlreadyRecorded,
            "Repeticao apos encerrar deve preservar a observacao");
    ++recount.previousRevision;
    require(reopened->confirm(recount) == inv::CountStatus::SessionClosed &&
                reopened->openSession(month, 11005).closedAt == 11004,
            "Sessao encerrada deve preservar resultado mensal");
    require(quotes->find(quote)->requestedAt == 10000, "Migracao deve preservar os orcamentos da versao anterior");
}

void physicalCountCoverage() {
    namespace inv = gestao::inventory;
    TestDatabase db;
    const gp::FactoryHandle stock = db.factory();
    {
        gp::UnitOfWorkHandle work = stock->createUnitOfWork();
        for (int index = 0; index < 120; ++index) {
            work->stock().add({"produto-" + std::to_string(index), "Produto", "unidade", 0, 0, 0});
        }
        work->commit();
    }
    const std::shared_ptr<inv::PhysicalCounts> counts = gp::createSqlitePhysicalCounts({db.path()});
    constexpr const char* month = "2026-11";
    require(counts->openSession(month, 10000).counted == 0, "A sessao deve comecar sem observacoes");
    for (int index = 0; index < 100; ++index) {
        std::int64_t quantity = 0;
        if (index >= 98) {
            quantity = 1000;
        }
        require(counts->confirm({month, "produto-" + std::to_string(index), 0, 0, quantity, 10001, "estoquista"}) ==
                    inv::CountStatus::Saved, "Contagem de produto previsto deve confirmar");
    }
    const inv::CountSession session = counts->findSession(month).value();
    require(session.matching == 98 && session.counted == 100 && session.planned - session.counted == 20,
            "Acuracia deve usar os contados e cobertura deve usar os previstos");
}

void independentConnectionsAndSnapshots() {
    TestDatabase db;
    gp::FactoryHandle first = db.factory();
    gp::FactoryHandle second = db.factory();
    seed(*first);
    gp::UnitOfWorkHandle stale = second->createUnitOfWork();
    require(stale->stock().find("cimento")->version == 0, "Snapshot inicial incorreto");
    {
        gp::UnitOfWorkHandle writer = first->createUnitOfWork();
        writer->stock().recordChange(change());
        require(stale->stock().find("cimento")->balance == 40000, "Leitor viu escrita nao confirmada");
        writer->commit();
    }
    require(stale->stock().find("cimento")->balance == 40000, "Snapshot deve permanecer consistente");
    expect<gp::ConflictError>([&] {
        stale->stock().recordChange(change("race", "cimento", 0, 0));
    });
    require(read(*second).balance == 100000, "Conflito concorrente perdeu atualizacao");
}

void writerContention() {
    TestDatabase db;
    gp::FactoryHandle factory = db.factory(0);
    seed(*factory);
    gp::UnitOfWorkHandle first = factory->createUnitOfWork();
    first->stock().recordChange(change());
    gp::UnitOfWorkHandle second = factory->createUnitOfWork();
    expect<gp::ConflictError>([&] {
        second->stock().add(product("another"));
    });
    first->commit();
    require(read(*factory).balance == 100000, "Conflito de escritor afetou outra unidade");
}

void failureBetweenBalanceAndHistory() {
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    seed(*factory);
    sql(db.path(),
        "CREATE TRIGGER fail_movement BEFORE INSERT ON movements BEGIN SELECT RAISE(ABORT,'injected'); END;");
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        expect<gp::ConstraintError>([&] {
            unit->stock().recordChange(change());
        });
    }
    require(read(*factory).balance == 40000 && read(*factory).version == 0,
            "Falha de gravacao do historico deixou saldo parcial");
    sql(db.path(), "DROP TRIGGER fail_movement;");
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(unit->stock().history("cimento").empty(), "Falha deixou historico parcial");
    unit->stock().recordChange(change());
    unit->commit();
}

void terminalLifecycleAndThreadOwnership() {
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    gp::StockRepository& repository = unit->stock();
    bool denied = false;
    std::thread foreign([&] {
        try {
            unit->stock();
        } catch (const gp::ContractError&) {
            denied = true;
        }
    });
    foreign.join();
    require(denied, "Uso em thread diferente deve ser recusado");
    unit->rollback();
    expect<gp::ContractError>([&] {
        repository.find("any");
    });
    expect<gp::ContractError>([&] {
        unit->commit();
    });
    expect<gp::ContractError>([&] {
        unit->rollback();
    });
    gp::UnitOfWorkHandle independent = factory->createUnitOfWork();
    factory.reset();
    independent->stock().add(product());
    independent->commit();
    expect<gp::ContractError>([&] {
        independent->commit();
    });
}

void configAndSchemaValidation() {
    expect<gp::ContractError>([] {
        gp::createSqliteFactory({""});
    });
    expect<gp::ContractError>([] {
        gp::createSqliteFactory({":memory:"});
    });
    expect<gp::ContractError>([] {
        gp::createSqliteFactory({"unused", -1});
    });
    TestDatabase db;
    expect<gp::ConnectionError>([&] {
        gp::createSqliteFactory({db.path() + "/missing/db"});
    });
    {
        gp::FactoryHandle factory = db.factory();
        seed(*factory);
    }
    {
        const gp::FactoryHandle factory = db.factory();
        const gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().recordChange(change());
        unit->commit();
    }
    sql(db.path(), "PRAGMA user_version=99;");
    expect<gp::SchemaError>([&] {
        db.factory();
    });
    sql(db.path(), "PRAGMA user_version=-1;");
    expect<gp::SchemaError>([&] {
        db.factory();
    });
    sql(db.path(), removeCountSchema);
    sql(db.path(), "DROP TABLE quote_records; DROP TABLE unconfirmed_movements; "
                   "DROP INDEX movement_kind; PRAGMA user_version=1;");
    gp::FactoryHandle factory = db.factory();
    require(read(*factory).balance == 100000 && factory->createUnitOfWork()->stock().history("cimento").size() == 1,
            "Migracao do esquema anterior deve preservar saldo e historico");
    TestDatabase foreign;
    sql(foreign.path(), "CREATE TABLE unrelated(id INTEGER);");
    expect<gp::SchemaError>([&] {
        foreign.factory();
    });
    TestDatabase wrongIdentity;
    sql(wrongIdentity.path(), "PRAGMA application_id=123; PRAGMA user_version=1;");
    expect<gp::SchemaError>([&] {
        wrongIdentity.factory();
    });
}

void movementOrderingAndPersistentIds() {
    TestDatabase db;
    std::int64_t firstId = 0;
    {
        gp::FactoryHandle factory = db.factory();
        seed(*factory);
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        firstId = unit->stock().recordChange(change()).id;
        unit->commit();
    }
    gp::FactoryHandle factory = db.factory();
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    const gp::MovementRecord second = unit->stock().recordChange(change("op-2", "cimento", 1, 88000));
    require(second.id > firstId && second.previousBalance == 100000,
            "ID ou cadeia apos reabertura incorreta");
    unit->commit();
    gp::UnitOfWorkHandle reader = factory->createUnitOfWork();
    const std::vector<gp::MovementRecord> page = reader->stock().history("cimento", {1, 1});
    require(page.size() == 1 && page[0].id == second.id && !page[0].change.purpose,
            "Historico deve respeitar ordem, paginacao e campos nulos");
}
} // namespace
int main() {
    return pt::run("Integracao",
                   {{"round trip e reabertura", roundTripAndReopen},
                    {"primeiro envio e tempo de orcamento", quoteFirstSendAndTiming},
                    {"contagem mensal, versao e reabertura", physicalCountsSnapshotAndReopen},
                    {"cobertura da contagem mensal", physicalCountCoverage},
                    {"conexoes e snapshots", independentConnectionsAndSnapshots},
                    {"conflito de escritores", writerContention},
                    {"falha entre saldo e historico", failureBetweenBalanceAndHistory},
                    {"ciclo de vida e threads", terminalLifecycleAndThreadOwnership},
                    {"configuracao e esquema", configAndSchemaValidation},
                    {"historico e IDs persistentes", movementOrderingAndPersistentIds}},
                   __FILE__);
}
