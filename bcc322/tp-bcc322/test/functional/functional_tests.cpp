#include "functional_tests.hpp"
#include "../shared/test_support.hpp"

// Stages share the inventory to test the complete flow.
void testReceipt(TestFixture& fixture) {
    StockService& stock = fixture.inMemoryStock;
    const OperationResult receipt = stock.recordReceipt({fixture.code, 60, "NF 1523"}, "estoquista");

    check(receipt.success && receipt.previousBalance == 40 && receipt.newBalance == 100, "entrada integrada");
}

void testWithdrawal(TestFixture& fixture) {
    StockService& stock = fixture.inMemoryStock;
    const OperationResult withdrawal =
        stock.recordWithdrawal({fixture.code, 12, "pedido 884", WithdrawalPurpose::ORDER}, "estoquista");

    check(withdrawal.success && withdrawal.previousBalance == 100 && withdrawal.newBalance == 88,
          "saida integrada");
}

void testAdjustmentAndQuery(TestFixture& fixture) {
    StockService& stock = fixture.inMemoryStock;
    const OperationResult adjustment = stock.adjustInventory({fixture.code, 84, "contagem"}, "gestor");
    check(adjustment.success && adjustment.previousBalance == 88 && adjustment.newBalance == 84,
          "ajuste integrado");

    const QueryResult<StockPosition> queryResult = stock.query({fixture.code, ""}, "leitor");
    check(queryResult.status == QueryStatus::SUCCESS && queryResult.items.size() == 1 &&
              queryResult.items.at(0).recordedBalance == 84,
          "consulta integrada");

    const std::vector<StockMovement> history = fixture.inMemoryStock.history();
    check(history.size() == 3 && history[0].difference == 60 && history[1].difference == -12 &&
              history[2].difference == -4,
          "cadeia de auditoria");
}

// Each independent test starts with its own inventory and audit history.
void testReceiptIndependently() {
    TestFixture fixture(40, "independent-receipt");
    StockService& stock = fixture.inMemoryStock;

    const OperationResult receipt = stock.recordReceipt({fixture.code, 5, "NF independent"}, "estoquista");

    fixture.success(receipt, 45, 5);
}

void testWithdrawalIndependently() {
    TestFixture fixture(40, "independent-withdrawal");
    StockService& stock = fixture.inMemoryStock;

    const OperationResult withdrawal = stock.recordWithdrawal(
        {fixture.code, 5, "order independent", WithdrawalPurpose::ORDER}, "estoquista");

    fixture.success(withdrawal, 35, -5);
}

void testAdjustmentIndependently() {
    TestFixture fixture(40, "independent-adjustment");
    StockService& stock = fixture.inMemoryStock;

    const OperationResult adjustment =
        stock.adjustInventory({fixture.code, 37, "independent count"}, "gestor");

    fixture.success(adjustment, 37, -3);

    const QueryResult<StockPosition> byName = stock.query({"", "CIMENTO"}, "leitor");
    check(byName.status == QueryStatus::SUCCESS && byName.items.size() == 1 &&
              byName.items.at(0).recordedBalance == 37,
          "consulta independente por nome");
}
