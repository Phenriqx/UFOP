#ifndef GUI_INVENTORY_CONTROLLER_HPP
#define GUI_INVENTORY_CONTROLLER_HPP

#include "estoque/contracts.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace gui {
enum class Action { Query, Receipt, Withdrawal, Adjustment, RegisterProduct };

using ProductRegistration = void (*)(StockService&, const Product&);

struct Input // dados recebidos do formulario
{
    Action action = Action::Query;
    std::string code;
    std::string name;
    std::string quantity;
    std::string reference;
    WithdrawalPurpose purpose = WithdrawalPurpose::ORDER;
    std::string unitOfMeasure{};
};

struct Output // dados e mensagens que serao exibidos na tela
{
    bool success = false;
    std::string status;
    std::string message;
    std::vector<StockPosition> positions;
};

// Indicadores apenas dos produtos presentes no resultado da consulta.
struct StockSummary {
    std::size_t displayed = 0;
    std::size_t withStock = 0;
    std::size_t zeroBalance = 0;
    double availabilityPercent = 0.0;
};

// Somente movimentacoes confirmadas pelo historico da demonstracao.
struct MovementSummary {
    std::size_t receipts = 0;
    std::size_t withdrawals = 0;
    std::size_t adjustments = 0;
    std::size_t total = 0;
};

using MovementHistory = std::vector<StockMovement> (*)(const StockService&);

StockSummary summarizePositions(const std::vector<StockPosition>& positions);
MovementSummary summarizeMovements(const std::vector<StockMovement>& movements);

class InventoryController // adapta os dados da tela ao contrato publico do estoque
{
public:
    // o servico recebido deve permanecer valido enquanto o controlador existir
    explicit InventoryController(StockService& stock, ProductRegistration registerProduct = nullptr);
    Output execute(const Input& input);

private:
    Output query(const std::string& code, const std::string& partialName);
    void refreshPosition(Output& output, const std::string& code);
    Output registerProduct(const Input& input);
    Output moveStock(const Input& input, double value);
    StockService& stock_;
    ProductRegistration registerProduct_;
};
} // namespace gui

#endif
