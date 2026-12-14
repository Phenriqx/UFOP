#include "estoque/stock_factory.hpp"

#include <iostream>
#include <vector>

bool verifyPermission(const std::string& user, StockAction action) {
    switch (action) {
        case StockAction::Query:
            return user == "leitor";
        case StockAction::Adjustment:
            return user == "gestor";
        case StockAction::Receipt:
        case StockAction::Withdrawal:
            return user == "estoquista";
    }
    return false;
}

int main() {
    const std::vector<InitialStockItem> catalog = {
        {{"cimento-cp2", "Cimento CP-II", "saco", 0}, 40},
    };
    const StockServicePtr stockOwner = createInMemoryStockService(verifyPermission, catalog);

    StockService& stock = *stockOwner;
    const OperationResult receipt = stock.recordReceipt({"cimento-cp2", 60, "NF 1523"}, "estoquista");

    const OperationResult withdrawal =
        stock.recordWithdrawal({"cimento-cp2", 12, "pedido 884", WithdrawalPurpose::ORDER}, "estoquista");

    const OperationResult adjustment =
        stock.adjustInventory({"cimento-cp2", 84, "contagem do deposito"}, "gestor");

    for (const OperationResult& result : {receipt, withdrawal, adjustment}) {
        std::cout << statusCodeName(result.status);
        if (result.newBalance) {
            std::cout << "; saldo = " << *result.newBalance;
        }
        std::cout << '\n';
    }

    const QueryResult<StockPosition> queryResult = stock.query({"cimento-cp2", ""}, "leitor");
    if (queryResult.status != QueryStatus::SUCCESS) {
        return 1;
    }

    for (const StockPosition& item : queryResult.items) {
        std::cout << item.name << ": " << item.recordedBalance << ' ' << item.unitOfMeasure << '\n';
    }

    if (!receipt.success || !withdrawal.success || !adjustment.success) {
        return 1;
    }

    return 0;
}
