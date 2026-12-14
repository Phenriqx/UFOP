#include "inventory_controller.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace gui {
namespace {
bool parseNumber(const std::string& text,
                 double& value) // verifica se o numero fornecido eh valido e converte
{
    std::string normalized = text;
    std::replace(normalized.begin(), normalized.end(), ',', '.');
    std::istringstream stream(normalized);
    stream.imbue(std::locale::classic());
    stream >> value;
    if (!stream || !std::isfinite(value)) {
        return false;
    }

    stream >> std::ws;

    return stream.eof();
}

std::string formatQuantity(double value) // converte um numero para string na formatacao correta
{
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(12) << value;

    return stream.str();
}

std::string operationMessage(OperationStatus status) // traduz o retorno da operacao para o usuario
{
    switch (status) {
        case OperationStatus::SUCCESS:
            return "Operacao realizada com sucesso.";
        case OperationStatus::NO_CHANGE:
            return "O saldo ja corresponde a contagem informada.";
        case OperationStatus::ACCESS_DENIED:
            return "Perfil sem permissao para esta operacao.";
        case OperationStatus::CODE_REQUIRED:
            return "Informe o codigo do produto.";
        case OperationStatus::INVALID_CODE:
            return "Codigo do produto invalido.";
        case OperationStatus::CODE_NOT_FOUND:
            return "Produto nao cadastrado.";
        case OperationStatus::INVALID_QUANTITY:
            return "Quantidade invalida para a unidade do produto.";
        case OperationStatus::INVALID_COUNT:
            return "Contagem fisica invalida.";
        case OperationStatus::INSUFFICIENT_BALANCE:
            return "Saldo insuficiente para a retirada.";
        case OperationStatus::REFERENCE_REQUIRED:
            return "Informe uma referencia valida.";
        case OperationStatus::JUSTIFICATION_REQUIRED:
            return "Informe a justificativa do ajuste.";
        case OperationStatus::WITHDRAWAL_RULE_REJECTED:
            return "Retirada recusada por regra de negocio.";
    }
    return "Erro desconhecido.";
}

std::string queryMessage(QueryStatus status) // traduz o retorno da consulta para o usuario
{
    switch (status) {
        case QueryStatus::SUCCESS:
            return "Consulta realizada com sucesso.";
        case QueryStatus::NOT_FOUND:
            return "Nenhum produto encontrado.";
        case QueryStatus::ACCESS_DENIED:
            return "Perfil sem permissao para consultar.";
        case QueryStatus::INVALID_CODE:
            return "Codigo do produto invalido.";
        case QueryStatus::FILTER_REQUIRED:
            return "Informe um codigo ou nome para consultar.";
        case QueryStatus::INVALID_FILTER:
            return "Filtro de pesquisa invalido.";
    }
    return "Erro desconhecido.";
}
} // namespace

StockSummary summarizePositions(const std::vector<StockPosition>& positions) {
    StockSummary summary;
    summary.displayed = positions.size();

    for (const StockPosition& position : positions) {
        if (position.recordedBalance > 0.0) {
            ++summary.withStock;
        } else if (position.recordedBalance == 0.0) {
            ++summary.zeroBalance;
        }
    }
    if (summary.displayed > 0) {
        summary.availabilityPercent = 100.0 * static_cast<double>(summary.withStock) /
                                      static_cast<double>(summary.displayed);
    }

    return summary;
}

MovementSummary summarizeMovements(const std::vector<StockMovement>& movements) {
    MovementSummary summary;
    summary.total = movements.size();
    for (const StockMovement& movement : movements) {
        switch (movement.type) {
            case MovementType::Receipt:
                ++summary.receipts;
                break;
            case MovementType::Withdrawal:
                ++summary.withdrawals;
                break;
            case MovementType::Adjustment:
                ++summary.adjustments;
                break;
        }
    }

    return summary;
}

InventoryController::InventoryController(StockService& stock, ProductRegistration registerProduct)
    : stock_(stock), registerProduct_(registerProduct) {
}

Output InventoryController::query(
    const std::string& code,
    const std::string& partialName) // consulta o estoque e prepara os dados para a tela
{
    const QueryResult<StockPosition> result = stock_.query({code, partialName}, "leitor");

    Output output;
    output.success = result.status == QueryStatus::SUCCESS;
    output.status = statusCodeName(result.status);
    output.message = queryMessage(result.status);
    output.positions.assign(result.items.begin(), result.items.end());

    return output;
}

void InventoryController::refreshPosition(Output& output, const std::string& code) {
    // A falha da consulta nao invalida uma operacao ja concluida.
    try {
        Output position = query(code, "");
        if (position.success) {
            output.positions = std::move(position.positions);
        } else {
            output.message += " Nao foi possivel atualizar a tabela: " + position.message;
        }
    } catch (const std::exception&) {
        output.message += " Nao foi possivel atualizar a tabela. Consulte o estoque novamente.";
    }
}

Output InventoryController::registerProduct(const Input& input) {
    if (!registerProduct_) {
        return {false, "FALHA_TECNICA", "Cadastro de produtos indisponível.", {}};
    }

    int decimalPlaces = 0;
    if (input.unitOfMeasure == "kg") {
        decimalPlaces = 3;
    }

    try {
        registerProduct_(stock_, {input.code, input.name, input.unitOfMeasure, decimalPlaces});
    } catch (const std::invalid_argument& error) {
        return {false, "CADASTRO_RECUSADO",
                std::string(error.what()) + ". Confira o código, o nome e a unidade.", {}};
    }

    Output output{true, "PRODUTO_CADASTRADO", "Produto cadastrado com saldo zero.", {}};
    refreshPosition(output, input.code);

    return output;
}

Output
InventoryController::moveStock(const Input& input,
                               double value) // encaminha a movimentacao para a regra de negocio existente
{
    OperationResult result;
    switch (input.action) {
        case Action::Receipt:
            result = stock_.recordReceipt({input.code, value, input.reference}, "estoquista");
            break;
        case Action::Withdrawal:
            result =
                stock_.recordWithdrawal({input.code, value, input.reference, input.purpose}, "estoquista");
            break;
        case Action::Adjustment:
            result = stock_.adjustInventory({input.code, value, input.reference}, "gestor");
            break;
        default:
            return {false, "OPERACAO_INVALIDA", "Selecione uma operacao valida.", {}};
    }

    Output output{result.success, statusCodeName(result.status), operationMessage(result.status), {}};
    if (result.newBalance) {
        output.message += " Saldo atual: " + formatQuantity(*result.newBalance) + ".";
    }
    if (result.movementId) {
        output.message += " Movimentacao: " + *result.movementId + ".";
    }

    if (result.success) {
        refreshPosition(output, input.code);
    }

    return output;
}

Output
InventoryController::execute(const Input& input) // identifica a operacao e converte os dados do formulario
{
    if (input.action == Action::Query) {
        return query(input.code, input.name);
    }
    if (input.action == Action::RegisterProduct) {
        return registerProduct(input);
    }

    double value = 0;
    if (!parseNumber(input.quantity, value)) {
        return {false, "NUMERO_INVALIDO", "Informe um numero valido (ex.: 12 ou 1,250).", {}};
    }

    return moveStock(input, value);
}
} // namespace gui
