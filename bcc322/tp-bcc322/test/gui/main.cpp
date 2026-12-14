#include "../../gui/inventory_controller.hpp"
#include "../../gui/demo_stock.hpp"
#include "../../gui/quote_controller.hpp"

#include <cassert>
#include <iostream>
#include <stdexcept>

using namespace gui;

namespace {
void expectBalance(const Output& output, double balance) // verifica se a tela recebeu um saldo valido
{
    assert(output.success && output.positions.size() == 1);
    assert(output.positions.at(0).recordedBalance == balance);
}

void testStockSummary() // indicadores refletem somente as posicoes fornecidas
{
    const StockSummary empty = summarizePositions({});
    assert(empty.displayed == 0 && empty.withStock == 0 && empty.zeroBalance == 0);
    assert(empty.availabilityPercent == 0.0);

    const std::vector<StockPosition> positions = {
        {"cimento", "Cimento", "saco", 40},
        {"areia", "Areia", "kg", 0},
        {"argamassa", "Argamassa", "kg", 0.001},
        {"tinta", "Tinta", "unidade", 0},
    };
    const StockSummary summary = summarizePositions(positions);
    assert(summary.displayed == 4);
    assert(summary.withStock == 2);
    assert(summary.zeroBalance == 2);
    assert(summary.availabilityPercent == 50.0);
}

void testStockFlow() // verifica o fluxo de entrada, saida, ajuste e consulta pela API real
{
    StockServicePtr stock = createDemoStock();
    InventoryController controller(*stock);

    expectBalance(controller.execute({Action::Query, "cimento-cp2", "", "", ""}), 40);
    expectBalance(controller.execute({Action::Receipt, "cimento-cp2", "", "60", "NF 1523"}), 100);
    expectBalance(controller.execute({Action::Withdrawal, "cimento-cp2", "", "12", "pedido 884"}), 88);
    expectBalance(controller.execute({Action::Adjustment, "cimento-cp2", "", "84", "contagem"}), 84);
    expectBalance(controller.execute({Action::Query, "", "cimento", "", ""}), 84);

    const Output unchanged = controller.execute({Action::Adjustment, "cimento-cp2", "", "84", ""});
    expectBalance(unchanged, 84);
    assert(unchanged.status == "SEM_ALTERACAO");
}

void testRejections() // verifica se entradas invalidas e recusas mantem o estoque original
{
    StockServicePtr stock = createDemoStock();
    InventoryController controller(*stock);
    const Output invalid = controller.execute({Action::Withdrawal, "cimento-cp2", "", "120", "pedido 884"});
    assert(!invalid.success && invalid.status == "SALDO_INSUFICIENTE" && invalid.positions.empty());

    for (const std::string& text : {std::string("12abc"), std::string(""), std::string("nan"),
                                    std::string("1e999"), std::string("1,2.3")}) {
        const Output output = controller.execute({Action::Receipt, "cimento-cp2", "", text, "NF"});
        assert(!output.success && output.status == "NUMERO_INVALIDO");
    }

    const Output fractional = controller.execute({Action::Receipt, "cimento-cp2", "", "1,5", "NF"});
    assert(!fractional.success && fractional.status == "QUANTIDADE_INVALIDA");
    const Output missing = controller.execute({Action::Adjustment, "cimento-cp2", "", "30", ""});
    assert(!missing.success && missing.status == "JUSTIFICATIVA_OBRIGATORIA");
    const Output emptyFilter = controller.execute({Action::Query, "", "", "", ""});
    assert(!emptyFilter.success && emptyFilter.status == "FILTRO_OBRIGATORIO");
    expectBalance(controller.execute({Action::Query, "cimento-cp2", "", "", ""}), 40);
}

void testDecimalQuantities() // verifica conversao de virgula e a precisao aceita para kg
{
    const StockPermissionCheck permission = [](const std::string& actor, StockAction action) {
        if (action == StockAction::Query) {
            return actor == "leitor";
        }
        if (action == StockAction::Receipt) {
            return actor == "estoquista";
        }
        if (action == StockAction::Adjustment) {
            return actor == "gestor";
        }

        return false;
    };

    const std::vector<InitialStockItem> catalog = {{{"areia", "Areia", "kg", 3}, 0.0}};
    StockServicePtr stock = createInMemoryStockService(permission, catalog);
    InventoryController controller(*stock);

    const Output receipt = controller.execute({Action::Receipt, "areia", "", "1,250", "NF"});
    expectBalance(receipt, 1.25);

    const Output fraction = controller.execute({Action::Receipt, "areia", "", "0.001", "NF"});
    expectBalance(fraction, 1.251);

    const Output invalid = controller.execute({Action::Receipt, "areia", "", "0,0001", "NF"});
    assert(!invalid.success && invalid.status == "QUANTIDADE_INVALIDA");
    expectBalance(controller.execute({Action::Query, "areia", "", "", ""}), 1.251);

    const Output limit = controller.execute({Action::Adjustment, "areia", "", "999999999,999", "contagem"});
    expectBalance(limit, 999999999.999);
    assert(limit.message.find("999999999.999") != std::string::npos);
}

void testProductRegistration() // verifica o cadastro adicional sem alterar as operacoes RF01
{
    StockServicePtr stock = createDemoStock();
    InventoryController controller(*stock, registerDemoProduct);

    Input registration;
    registration.action = Action::RegisterProduct;
    registration.code = " areia-fina ";
    registration.name = "Areia fina";
    registration.unitOfMeasure = "kg";

    const Output created = controller.execute(registration);
    assert(created.success && created.status == "PRODUTO_CADASTRADO" && created.positions.size() == 1);
    const StockPosition& product = created.positions.at(0);
    assert(product.code == "areia-fina" && product.name == "Areia fina" &&
           product.unitOfMeasure == "kg" && product.recordedBalance == 0);

    const Output duplicate = controller.execute(registration);
    assert(!duplicate.success && duplicate.status == "CADASTRO_RECUSADO" && duplicate.positions.empty());
    expectBalance(controller.execute({Action::Query, "areia-fina", "", "", ""}), 0);
    expectBalance(controller.execute({Action::Query, "cimento-cp2", "", "", ""}), 40);

    registration.code = "codigo!";
    const Output invalid = controller.execute(registration);
    assert(!invalid.success && invalid.status == "CADASTRO_RECUSADO");

    InventoryController withoutRegistration(*stock);
    const Output unavailable = withoutRegistration.execute(registration);
    assert(!unavailable.success && unavailable.status == "FALHA_TECNICA");
}

void testReset() // verifica se uma nova demonstracao inicia com o saldo padrao
{
    StockServicePtr stock = createDemoStock();
    {
        InventoryController controller(*stock);
        expectBalance(controller.execute({Action::Receipt, "cimento-cp2", "", "60", "NF"}), 100);
    }
    stock = createDemoStock();
    InventoryController controller(*stock);
    expectBalance(controller.execute({Action::Query, "cimento-cp2", "", "", ""}), 40);
}

class RefreshFailureService : public StockService // simula uma implementacao diferente com falha na consulta
{
public:
    int receipts = 0;

    OperationResult recordReceipt(const ReceiptData&, const std::string&) override {
        ++receipts;
        return {true, OperationStatus::SUCCESS, 40.0, 100.0, std::string("MOV-1")};
    }

    OperationResult recordWithdrawal(const WithdrawalData&, const std::string&) override {
        return {};
    }

    OperationResult adjustInventory(const AdjustmentData&, const std::string&) override {
        return {};
    }

    void addWithdrawalRule(std::shared_ptr<const Rule<WithdrawalData>>) override {
    }

    QueryResult<StockPosition> query(const StockFilter&, const std::string&) const override {
        throw std::runtime_error("falha de consulta simulada");
    }
};

void testRefreshFailure() // verifica se uma falha na tabela nao invalida a movimentacao ja realizada
{
    RefreshFailureService stock;
    InventoryController controller(stock);
    const Output output = controller.execute({Action::Receipt, "cimento-cp2", "", "60", "NF"});
    assert(stock.receipts == 1 && output.success && output.status == "SUCESSO");
    assert(output.positions.empty() &&
           output.message.find("Nao foi possivel atualizar") != std::string::npos);
}

void testQuoteAvailabilityUsesCurrentBalances() {
    StockServicePtr stock = createDemoStock();
    registerDemoProduct(*stock, {"areia", "Areia", "kg", 3});
    assert(stock->recordReceipt({"areia", 2.125, "NF"}, "estoquista").success);
    QuoteController quote;
    quote.newDraft(0);
    quote.registerCustomer("Cliente");
    assert(quote.setSalePrice("cimento-cp2", 1000) && quote.setSalePrice("areia", 200));
    assert(quote.addItem({"cimento-cp2", "Cimento", "saco"}, 40000));
    assert(quote.addItem({"areia", "Areia", "kg"}, 2126));
    assert(quote.saveDraft());

    const std::vector<QuoteAvailability> first = simulateQuoteAvailability(*stock, quote.draft().items);
    assert(first.size() == 2 && first[0].status == QuoteAvailabilityStatus::Available &&
           first[0].available == 40000 && first[0].projected == 0);
    assert(first[1].status == QuoteAvailabilityStatus::Insufficient && first[1].available == 2125 &&
           first[1].projected == -1);
    assert(!quote.dirty() && quote.draft().pdfVersion == 0 && quote.savedDrafts().at(1).items[1].quantity == 2126);
    assert(demoMovementHistory(*stock).size() == 1 &&
           stock->query({"areia", ""}, "leitor").items.at(0).recordedBalance == 2.125);

    assert(stock->recordWithdrawal({"cimento-cp2", 1, "pedido", WithdrawalPurpose::ORDER}, "estoquista").success);
    const std::vector<QuoteAvailability> next = simulateQuoteAvailability(*stock, quote.draft().items);
    assert(next[0].status == QuoteAvailabilityStatus::Insufficient && next[0].projected == -1000 &&
           demoMovementHistory(*stock).size() == 2);
}

class AvailabilityQueryService final : public RefreshFailureService {
public:
    QueryResult<StockPosition> query(const StockFilter& filter, const std::string& actor) const override {
        assert(actor == "leitor" && filter.partialName.empty() && filter.code != "invalid-quantity");
        if (filter.code == "denied") {
            return {QueryStatus::ACCESS_DENIED, {}};
        }
        if (filter.code == "missing") {
            return {QueryStatus::NOT_FOUND, {}};
        }
        if (filter.code == "unit-mismatch") {
            QueryResult<StockPosition> result{QueryStatus::SUCCESS, {}};
            result.items.add({filter.code, "Produto", "kg", 25});
            return result;
        }
        if (filter.code == "empty-stock") {
            QueryResult<StockPosition> result{QueryStatus::SUCCESS, {}};
            result.items.add({filter.code, "Produto", "saco", 0});
            return result;
        }

        throw std::runtime_error("falha de consulta simulada");
    }
};

void testQuoteAvailabilitySeparatesFailuresFromZeroStock() {
    const AvailabilityQueryService stock;
    const std::vector<QuoteItem> items{
        {{"denied", "Bloqueado", "saco"}, 1000, 100},
        {{"missing", "Ausente", "saco"}, 1000, 100},
        {{"unit-mismatch", "Unidade alterada", "saco"}, 1000, 100},
        {{"technical", "Falha", "saco"}, 1000, 100},
        {{"invalid-quantity", "Quantidade inválida", "saco"}, 500, 100},
        {{"empty-stock", "Esgotado", "saco"}, 1000, 100},
    };
    const std::vector<QuoteAvailability> results = simulateQuoteAvailability(stock, items);
    assert(results.size() == items.size());
    assert(results[0].status == QuoteAvailabilityStatus::AccessDenied);
    assert(results[1].status == QuoteAvailabilityStatus::ProductNotFound);
    assert(results[2].status == QuoteAvailabilityStatus::StockUnavailable);
    assert(results[3].status == QuoteAvailabilityStatus::TechnicalFailure);
    assert(results[4].status == QuoteAvailabilityStatus::InvalidQuantity);
    for (std::size_t index = 0; index < 5; ++index) {
        assert(!results[index].available && !results[index].projected);
    }
    assert(results[5].status == QuoteAvailabilityStatus::Insufficient && results[5].available == 0 &&
           results[5].projected == -1000);
    assert(simulateQuoteAvailability(stock, {}).empty() && stock.receipts == 0);
}
void testMovementSummary() // confere o historico real, incluindo rejeicoes e reinicio do exemplo
{
    StockServicePtr stock = createDemoStock();
    InventoryController controller(*stock);
    const MovementSummary empty = summarizeMovements(demoMovementHistory(*stock));
    assert(empty.total == 0 && empty.receipts == 0 && empty.withdrawals == 0 &&
           empty.adjustments == 0);

    assert(controller.execute({Action::Receipt, "cimento-cp2", "", "5", "NF"}).success);
    assert(!controller.execute({Action::Withdrawal, "cimento-cp2", "", "99", "pedido"}).success);
    assert(controller.execute({Action::Withdrawal, "cimento-cp2", "", "2", "pedido"}).success);
    assert(controller.execute({Action::Adjustment, "cimento-cp2", "", "40", "contagem"}).success);
    const Output unchanged = controller.execute({Action::Adjustment, "cimento-cp2", "", "40", ""});
    assert(unchanged.success);

    const MovementSummary summary = summarizeMovements(demoMovementHistory(*stock));
    assert(summary.receipts == 1 && summary.withdrawals == 1 && summary.adjustments == 1);
    assert(summary.total == 3);

    stock = createDemoStock();
    const MovementSummary restarted = summarizeMovements(demoMovementHistory(*stock));
    assert(restarted.total == 0);
}

} // namespace

int main() // executa os testes do controlador sem depender da janela do Windows
{
    testStockSummary();
    testMovementSummary();
    testStockFlow();
    testRejections();
    testDecimalQuantities();
    testProductRegistration();
    testReset();
    testRefreshFailure();
    testQuoteAvailabilityUsesCurrentBalances();
    testQuoteAvailabilitySeparatesFailuresFromZeroStock();
    std::cout << "Testes do controlador da interface: OK\n";
}
