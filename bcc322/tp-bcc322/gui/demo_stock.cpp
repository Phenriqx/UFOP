#include "demo_stock.hpp"
#include "estoque/in_memory_stock_service.hpp"

namespace gui {
namespace {
bool demoPermission(const std::string& actor,
                    StockAction action) // gerencia permissoes simuladas; nao substitui autenticacao real
{
    switch (action) {
        case StockAction::Query:
            return actor == "leitor";
        case StockAction::Receipt:
        case StockAction::Withdrawal:
            return actor == "estoquista";
        case StockAction::Adjustment:
            return actor == "gestor";
    }
    return false;
}
} // namespace

StockServicePtr createDemoStock() // cria um novo estoque de demonstracao com o catalogo inicial
{
    const std::vector<InitialStockItem> catalog = {
        {{"cimento-cp2", "Cimento CP-II", "saco", 0}, 40},
    };
    return createInMemoryStockService(demoPermission, catalog);
}

void registerDemoProduct(StockService& stock, const Product& product) {
    dynamic_cast<InMemoryStockService&>(stock).registerProduct(product);
}

std::vector<StockMovement> demoMovementHistory(const StockService& stock) {
    return dynamic_cast<const InMemoryStockService&>(stock).history();
}
} // namespace gui
