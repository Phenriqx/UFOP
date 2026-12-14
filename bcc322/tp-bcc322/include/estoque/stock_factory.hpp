/**
 * @file stock_factory.hpp
 * @brief Criação do serviço de estoque em memória pela biblioteca.
 */
#ifndef STOCK_FACTORY_HPP
#define STOCK_FACTORY_HPP

#include "contracts.hpp"
#include "export.hpp"

#include <memory>
#include <vector>

/// @brief Produto e saldo usados para preparar o catálogo inicial.
struct InitialStockItem {
    Product product; ///< Metadados do produto a cadastrar.
    double initialBalance = 0.0; ///< Saldo inicial na unidade do produto.
};

/// @brief Destrói o serviço no mesmo módulo que a fábrica.
struct StockServiceDeleter {
    /**
     * @brief Libera a instância do serviço.
     * @param service Ponteiro criado pela fábrica.
     */
    GI_API void operator()(StockService* service) const noexcept;
};

/// @brief Ponteiro com propriedade exclusiva de um serviço criado pela biblioteca.
using StockServicePtr = std::unique_ptr<StockService, StockServiceDeleter>;

/**
 * @brief Cria um serviço de estoque em memória com o catálogo indicado.
 * @param permissionCheck Callback obrigatório de autorização.
 * @param catalog Produtos e saldos iniciais. Pode estar vazio.
 * @param clock Relógio opcional. Vazio seleciona o relógio UTC do sistema.
 * @return Ponteiro para a interface do serviço com o catálogo já cadastrado.
 * @throws std::invalid_argument Se o callback de autorização estiver vazio ou
 * se houver produto ou saldo inválido ou código duplicado no catálogo.
 * @note O cadastro inicial não gera movimentações. Mantenha a biblioteca
 * carregada enquanto houver serviços criados por ela.
 */
GI_API StockServicePtr createInMemoryStockService(StockPermissionCheck permissionCheck,
                                                  const std::vector<InitialStockItem>& catalog,
                                                  StockClockUtc clock = {});

#endif
