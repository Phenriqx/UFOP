// Políticas vivem nos consumidores de teste; nenhum destes cenários altera o driver.
#include "business_cases.hpp"
#include "../shared/business_client.hpp"

using namespace pt;
namespace {
void reservePolicyCanChange(gp::PersistenceFactory& factory) {
    seed(factory);
    BusinessClient client(factory);
    const WithdrawalPolicy strict = [](const gp::StockRecord& stock, std::int64_t quantity,
                                       const std::string&) {
        return stock.balance - quantity >= 10000;
    };
    const WithdrawalPolicy flexible = [](const gp::StockRecord&, std::int64_t, const std::string&) {
        return true;
    };
    require(!client.withdraw("cimento", 35000, "strict", "vendedor", strict),
            "Reserva minima deveria recusar");
    require(read(factory).version == 0, "Recusa de negocio alterou versao");
    require(client.withdraw("cimento", 35000, "flexible", "vendedor", flexible),
            "Nova politica deveria aceitar");
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    const std::vector<gp::MovementRecord> history = unit->stock().history("cimento");
    require(read(factory).balance == 5000 && history.size() == 1 &&
                history[0].change.operationId == "flexible",
            "Politicas divergentes nao foram respeitadas");
}
void authorizationCanChange(gp::PersistenceFactory& factory) {
    seed(factory);
    BusinessClient client(factory);
    const WithdrawalPolicy managers = [](const gp::StockRecord&, std::int64_t, const std::string& actor) {
        return actor == "gestor";
    };
    const WithdrawalPolicy salesTeam = [](const gp::StockRecord&, std::int64_t, const std::string& actor) {
        return actor == "gestor" || actor == "vendedor";
    };
    require(!client.withdraw("cimento", 1000, "denied", "vendedor", managers),
            "Politica restrita deveria recusar");
    require(client.withdraw("cimento", 1000, "allowed", "vendedor", salesTeam),
            "Nova autorizacao deveria aceitar");
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    const std::optional<gp::MovementRecord> saved = unit->stock().findOperation("allowed");
    require(saved && saved->change.actor == "vendedor" && !unit->stock().findOperation("denied"),
            "Persistencia deve preservar responsavel, sem decidir autorizacao");
}
void adjustmentPolicyCanChange(gp::PersistenceFactory& factory) {
    seed(factory);
    BusinessClient client(factory);
    require(!client.reconcile("cimento", 37000, "strict-count", true, ""),
            "Justificativa obrigatoria ignorada");
    require(client.reconcile("cimento", 37000, "auto-count", false, ""),
            "Contagem automatica deveria aceitar");
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    std::optional<gp::MovementRecord> saved = unit->stock().findOperation("auto-count");
    require(saved && !saved->change.justification && saved->previousBalance == 40000 &&
                saved->change.newBalance == 37000,
            "Politica alternativa de contagem nao foi preservada");
}
void newUnitsPrecisionAndMovementKinds(gp::PersistenceFactory& factory) {
    {
        gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
        unit->stock().add({"paint/refill #1", "Tinta", "litro", 3, 12340, 0});
        unit->commit();
    }
    BusinessClient client(factory);
    const WithdrawalPolicy hundredths = [](const gp::StockRecord&, std::int64_t quantity,
                                           const std::string&) {
        return quantity % 10 == 0;
    };
    const WithdrawalPolicy thousandths = [](const gp::StockRecord&, std::int64_t, const std::string&) {
        return true;
    };
    require(!client.withdraw("paint/refill #1", 125, "old-precision", "amostrador", hundredths),
            "Politica de centesimos deveria recusar 0.125");
    require(client.withdraw("paint/refill #1", 125, "sample", "amostrador", thousandths, "quality-sample"),
            "Nova precisao e tipo de movimento deveriam ser aceitos");
    const gp::StockRecord stock = read(factory, "paint/refill #1");
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    const std::optional<gp::MovementRecord> saved = unit->stock().findOperation("sample");
    require(stock.unit == "litro" && stock.balance == 12215 && saved &&
                saved->change.kind == "quality-sample",
            "Persistencia impoe politica fixa da API original");
}
void businessCeilingCanIncrease(gp::PersistenceFactory& factory) {
    seed(factory);
    BusinessClient client(factory);
    constexpr std::int64_t oldCeiling = 1000000000000LL;
    constexpr std::int64_t newCeiling = 3000000000000LL;
    require(!client.receive("cimento", 2000000000000LL, oldCeiling, "old-limit"),
            "Teto original deveria recusar");
    require(client.receive("cimento", 2000000000000LL, newCeiling, "new-limit"),
            "Novo teto deveria ser aceito");
    require(read(factory).balance == 2000000040000LL,
            "Valor acima do teto comercial original perdeu precisao");
}
void integratedFlow(gp::PersistenceFactory& factory) {
    seed(factory);
    BusinessClient client(factory);
    require(client.receive("cimento", 60000, 1000000, "receipt"), "Entrada falhou");
    require(client.withdraw("cimento", 12000, "order", "vendedor",
                            [](const gp::StockRecord&, std::int64_t, const std::string&) {
                                return true;
                            }),
            "Saida falhou");
    require(client.reconcile("cimento", 84000, "inventory", true, "contagem"), "Ajuste falhou");
    gp::UnitOfWorkHandle unit = factory.createUnitOfWork();
    const std::vector<gp::MovementRecord> history = unit->stock().history("cimento");
    require(history.size() == 3 && history[0].previousBalance == 40000 &&
                history[0].change.newBalance == 100000 && history[1].previousBalance == 100000 &&
                history[1].change.newBalance == 88000 && history[2].previousBalance == 88000 &&
                history[2].change.newBalance == 84000 && read(factory).version == 3,
            "Fluxo completo perdeu saldo, versao ou cadeia de auditoria");
}
} // namespace
namespace pt {
std::vector<FactoryCase> businessCases() {
    return {{"fluxo entrada-saida-ajuste-consulta", integratedFlow, __FILE__},
            {"troca de politica de reserva", reservePolicyCanChange, __FILE__},
            {"troca de autorizacao", authorizationCanChange, __FILE__},
            {"troca de exigencia de justificativa", adjustmentPolicyCanChange, __FILE__},
            {"nova unidade, precisao e movimento", newUnitsPrecisionAndMovementKinds, __FILE__},
            {"ampliacao do teto comercial", businessCeilingCanIncrease, __FILE__}};
}
} // namespace pt
