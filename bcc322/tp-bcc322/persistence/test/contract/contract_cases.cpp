// Garantias publicas, executadas com uma Factory injetada e banco limpo por caso.
#include "contract_cases.hpp"
#include <limits>
using namespace pt;
namespace {
void commitAndAudit(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    gp::StockChange input = change();
    input.justification = "contagem";
    input.purpose = "internal-use";
    const gp::MovementRecord movement = unit->stock().recordChange(input);
    require(movement.id > 0 && movement.previousBalance == 40000 && movement.newVersion == 1,
            "Retorno da alteracao incorreto");
    unit->commit();
    gp::UnitOfWorkHandle reader = factory->createUnitOfWork();
    const std::optional<gp::MovementRecord> saved = reader->stock().findOperation(input.operationId);
    require(saved && saved->id == movement.id && saved->change.reference == input.reference &&
                saved->change.justification == input.justification &&
                saved->change.purpose == input.purpose && saved->change.actor == input.actor &&
                saved->change.utcTimestamp == input.utcTimestamp && saved->change.kind == input.kind &&
                saved->change.newBalance == 100000 && reader->stock().find("cimento")->balance == 100000,
            "Saldo e auditoria devem ser confirmados juntos");
}

void rollbackExplicitAndScope(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().recordChange(change());
        unit->rollback();
    }
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().recordChange(change());
    }
    require(read(*factory).balance == 40000, "Rollback deve preservar saldo");
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(unit->stock().history("cimento").empty(), "Rollback deve remover movimento");
}

void duplicateAbortsWholeUnit(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    unit->stock().recordChange(change());
    expect<gp::ConstraintError>([&] {
        unit->stock().add(product());
    });
    expect<gp::ContractError>([&] {
        unit->commit();
    });
    require(read(*factory).balance == 40000, "Erro posterior deve desfazer alteracoes anteriores");
}

void repeatedOperationCannotDuplicate(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().recordChange(change());
        unit->commit();
    }
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        expect<gp::ConstraintError>([&] {
            unit->stock().recordChange(change("op-1", "cimento", 1, 90000));
        });
    }
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    require(unit->stock().find("cimento")->balance == 100000 && unit->stock().find("cimento")->version == 1 &&
                unit->stock().history("cimento").size() == 1 &&
                unit->stock().findOperation("op-1")->change.newBalance == 100000,
            "Reenvio deve ser detectado sem duplicar ou alterar o movimento original");
}

void staleVersionAndMissingProduct(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        expect<gp::ConflictError>([&] {
            unit->stock().recordChange(change("stale", "cimento", 9));
        });
    }
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        expect<gp::ConflictError>([&] {
            unit->stock().recordChange(change("missing", "ausente"));
        });
    }
    require(read(*factory).version == 0, "Conflito nao deve alterar versao");
}

void multipleAggregatesAtomic(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().add(product("areia"));
        unit->commit();
    }
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        unit->stock().recordChange(change());
        unit->stock().recordChange(change("op-2", "areia"));
        unit->rollback();
    }
    require(read(*factory).balance == 40000 && read(*factory, "areia").balance == 40000,
            "Rollback deve abranger mais de um agregado");
}

void metadataDoesNotOverwriteBalance(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    seed(*factory);
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    gp::StockRecord updated = product();
    updated.name = "Novo nome";
    updated.balance = 999;
    unit->stock().updateMetadata(updated, 0);
    unit->commit();
    const gp::StockRecord saved = read(*factory);
    require(saved.name == updated.name && saved.balance == 40000 && saved.version == 1,
            "Metadados nao podem sobrescrever saldo");
}

void paginationAndInjection(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    const std::string malicious = "x'); DROP TABLE stock; --";
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    for (const std::string& code : {std::string("b"), std::string("a"), malicious}) {
        unit->stock().add(product(code));
    }
    unit->commit();
    gp::UnitOfWorkHandle reader = factory->createUnitOfWork();
    require(reader->stock().list({1, 1}).at(0).code == "b" && reader->stock().find(malicious),
            "Ordenacao, paginacao ou parametros preparados incorretos");
    require(reader->stock().list({1, 99}).empty(), "Pagina alem do fim deve ser vazia");
    expect<gp::ContractError>([&] {
        reader->stock().list({0, 0});
    });
    expect<gp::ContractError>([&] {
        reader->stock().history("a", {1001, 0});
    });
}

void structuralConstraintsAndLargeIntegers(gp::PersistenceFactory& injected) {
    gp::PersistenceFactory* factory = &injected;
    {
        gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
        gp::StockRecord invalid = product();
        invalid.balance = -1;
        expect<gp::ConstraintError>([&] {
            unit->stock().add(invalid);
        });
    }
    gp::UnitOfWorkHandle unit = factory->createUnitOfWork();
    gp::StockRecord large = product();
    large.balance = std::numeric_limits<std::int64_t>::max();
    unit->stock().add(large);
    unit->commit();
    require(read(*factory).balance == large.balance, "Persistencia perdeu precisao inteira");
    // O teto comercial de quantidade continua pertencendo ao serviço, não ao driver.
}
} // namespace
namespace pt {
std::vector<ContractCase> contractCases() {
    return {{"commit e auditoria", commitAndAudit, __FILE__},
            {"rollback explicito e RAII", rollbackExplicitAndScope, __FILE__},
            {"erro aborta toda unidade", duplicateAbortsWholeUnit, __FILE__},
            {"reenvio detectado", repeatedOperationCannotDuplicate, __FILE__},
            {"versao e ausente", staleVersionAndMissingProduct, __FILE__},
            {"atomicidade entre agregados", multipleAggregatesAtomic, __FILE__},
            {"metadados preservam saldo", metadataDoesNotOverwriteBalance, __FILE__},
            {"paginacao e SQL parametrizado", paginationAndInjection, __FILE__},
            {"restricoes e inteiros", structuralConstraintsAndLargeIntegers, __FILE__}};
}
} // namespace pt
