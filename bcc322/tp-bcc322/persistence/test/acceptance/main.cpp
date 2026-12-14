// Critérios observáveis de aceitação, exercitados por consumidores dos contratos.
#include "../shared/sqlite_fixture.hpp"
#include "../shared/business_client.hpp"
using namespace pt;
namespace {
void onlyCommittedChangesArePublished() {
    // PA-01: uma operação só é visível a outra unidade depois da confirmação.
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    seed(*factory);
    gp::UnitOfWorkHandle writer = factory->createUnitOfWork();
    writer->stock().recordChange(change());
    require(read(*factory).balance == 40000, "Escrita pendente tornou-se publica");
    writer->commit();
    require(read(*factory).balance == 100000, "Commit nao publicou alteracao");
}
void laterBusinessRejectionRollsBackAll() {
    // PA-02: uma regra posterior pode cancelar um fluxo com alterações já preparadas.
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    seed(*factory);
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().add(product("destino"));
        unit->commit();
    }
    {
        gp::UnitOfWorkHandle transfer = factory->createUnitOfWork();
        transfer->stock().recordChange(change("transfer-out", "cimento", 0, 30000));
        // A política do consumidor detecta que o destino não pode receber.
        const std::optional<gp::StockRecord> destination = transfer->stock().find("destino");
        require(destination->balance + 10000 > 45000, "Fixture deve exceder capacidade do destino");
        // Sem commit: o estoque de origem e seu histórico também devem ser desfeitos.
    }
    gp::UnitOfWorkHandle reader = factory->createUnitOfWork();
    require(read(*factory).balance == 40000 && read(*factory, "destino").balance == 40000 &&
                reader->stock().history("cimento").empty(),
            "Regra posterior deixou transferencia parcial");
}
void replayPreservesOriginalDecision() {
    // PA-03: reenvio com mesmo ID não pode substituir uma decisão confirmada.
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    seed(*factory);
    BusinessClient client(*factory);
    require(client.reconcile("cimento", 38000, "count-1", false, ""), "Contagem inicial falhou");
    expect<gp::ConstraintError>([&] {
        client.reconcile("cimento", 35000, "count-1", false, "");
    });
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(read(*factory).balance == 38000 && unit->stock().history("cimento").size() == 1 &&
                unit->stock().findOperation("count-1")->change.newBalance == 38000,
            "Reenvio sobrescreveu decisao anterior");
}
void unsupportedPoliciesAreExplicit() {
    // PA-04: desacoplamento não promete suportar saldos negativos ou quarta casa decimal.
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    seed(*factory);
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        expect<gp::ConstraintError>([&] {
            unit->stock().recordChange(change("backorder", "cimento", 0, -1000));
        });
    }
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        gp::StockRecord stock = product("precise");
        stock.decimalPlaces = 4;
        expect<gp::ConstraintError>([&] {
            unit->stock().add(stock);
        });
    }
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(read(*factory).balance == 40000 && !unit->stock().find("precise") &&
                unit->stock().history("cimento").empty(),
            "Politica incompativel deixou dados parciais");
}
void policyChangeDoesNotRewritePast() {
    // PA-05: trocar a política mantém os dados históricos da política anterior.
    TestDatabase db;
    {
        gp::FactoryHandle factory = db.factory();
        seed(*factory);
        BusinessClient client(*factory);
        require(client.reconcile("cimento", 39000, "manual", true, "contagem manual"),
                "Ajuste manual falhou");
    }
    gp::FactoryHandle factory = db.factory();
    BusinessClient automatic(*factory);
    require(automatic.reconcile("cimento", 37000, "automatic", false, ""), "Nova politica falhou");
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    const std::vector<gp::MovementRecord> history = unit->stock().history("cimento");
    require(history.size() == 2 && history[0].change.justification == "contagem manual" &&
                !history[1].change.justification && history[1].previousBalance == 39000,
            "Troca de politica reescreveu ou perdeu historico");
}
void noChangeIsConsumerDecision() {
    // PA-06: o consumidor pode tratar uma contagem igual como sucesso sem gravar.
    TestDatabase db;
    gp::FactoryHandle factory = db.factory();
    seed(*factory);
    BusinessClient client(*factory);
    require(client.reconcile("cimento", 40000, "no-change", true, ""), "Contagem igual deveria ser aceita");
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(read(*factory).version == 0 && unit->stock().history("cimento").empty(),
            "Decisao sem alteracao produziu escrita");
}
} // namespace
int main(int argc, char** argv) {
    // Usado pelo Make: gravação e leitura acontecem em processos distintos.
    if (argc == 3) {
        try {
            const std::string mode = argv[1];
            if (mode != "--seed" && mode != "--verify") {
                throw std::runtime_error("Modo desconhecido");
            }
            gp::FactoryHandle factory = gp::createSqliteFactory({argv[2]});
            if (mode == "--seed") {
                seed(*factory);
                gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
                unit->stock().recordChange(change());
                unit->commit();
            } else {
                require(read(*factory).balance == 100000, "Saldo nao sobreviveu ao processo");
                gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
                require(unit->stock().findOperation("op-1").has_value(),
                        "Historico nao sobreviveu ao processo");
            }
            std::cout << "Durabilidade entre processos: OK\n";
            return 0;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
    return run("Aceitacao",
               {{"PA-01 publicar apenas apos commit", onlyCommittedChangesArePublished},
                {"PA-02 rejeicao posterior cancela fluxo", laterBusinessRejectionRollsBackAll},
                {"PA-03 reenvio preserva decisao", replayPreservesOriginalDecision},
                {"PA-04 limites de evolucao explicitos", unsupportedPoliciesAreExplicit},
                {"PA-05 nova politica preserva passado", policyChangeDoesNotRewritePast},
                {"PA-06 nenhuma alteracao sem escrita", noChangeIsConsumerDecision}},
               __FILE__);
}
