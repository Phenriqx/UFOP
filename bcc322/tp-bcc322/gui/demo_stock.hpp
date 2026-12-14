#ifndef GUI_DEMO_STOCK_HPP
#define GUI_DEMO_STOCK_HPP

#include "estoque/stock_factory.hpp"

#include <vector>

namespace gui {
// prepara o servico usado na demonstracao local
StockServicePtr createDemoStock();
// Exige um servico em memoria, como o fornecido por createDemoStock.
void registerDemoProduct(StockService& stock, const Product& product);
// Acesso de leitura exclusivo do cenario de demonstracao em memoria.
std::vector<StockMovement> demoMovementHistory(const StockService& stock);
} // namespace gui

#endif
