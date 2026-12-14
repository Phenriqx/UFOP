#include "estoque/types.hpp"

const char* statusCodeName(OperationStatus c) noexcept {
    switch (c) {
        case OperationStatus::SUCCESS:
            return "SUCESSO";
        case OperationStatus::NO_CHANGE:
            return "SEM_ALTERACAO";
        case OperationStatus::ACCESS_DENIED:
            return "ACESSO_NEGADO";
        case OperationStatus::CODE_REQUIRED:
            return "CODIGO_OBRIGATORIO";
        case OperationStatus::INVALID_CODE:
            return "CODIGO_INVALIDO";
        case OperationStatus::CODE_NOT_FOUND:
            return "CODIGO_INEXISTENTE";
        case OperationStatus::INVALID_QUANTITY:
            return "QUANTIDADE_INVALIDA";
        case OperationStatus::INVALID_COUNT:
            return "CONTAGEM_INVALIDA";
        case OperationStatus::INSUFFICIENT_BALANCE:
            return "SALDO_INSUFICIENTE";
        case OperationStatus::REFERENCE_REQUIRED:
            return "REFERENCIA_OBRIGATORIA";
        case OperationStatus::JUSTIFICATION_REQUIRED:
            return "JUSTIFICATIVA_OBRIGATORIA";
        case OperationStatus::WITHDRAWAL_RULE_REJECTED:
            return "REGRA_SAIDA_REPROVADA";
    }

    return "DESCONHECIDO";
}

const char* statusCodeName(QueryStatus c) noexcept {
    switch (c) {
        case QueryStatus::SUCCESS:
            return "SUCESSO";
        case QueryStatus::NOT_FOUND:
            return "NAO_ENCONTRADO";
        case QueryStatus::ACCESS_DENIED:
            return "ACESSO_NEGADO";
        case QueryStatus::INVALID_CODE:
            return "CODIGO_INVALIDO";
        case QueryStatus::FILTER_REQUIRED:
            return "FILTRO_OBRIGATORIO";
        case QueryStatus::INVALID_FILTER:
            return "FILTRO_INVALIDO";
    }

    return "DESCONHECIDO";
}
