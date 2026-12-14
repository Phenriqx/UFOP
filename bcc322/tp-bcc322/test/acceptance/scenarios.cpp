#include "scenarios.hpp"
#include "../shared/test_support.hpp"

#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

template <typename T, typename = void> struct AcceptsReceiptCode : std::false_type {};

template <typename T>
struct AcceptsReceiptCode<T, std::void_t<decltype(ReceiptData{std::declval<T>(), 1.0, "NF"})>>
    : std::true_type {};
// CT-03 also checks the product-code type at compile time.
static_assert(!AcceptsReceiptCode<int>::value, "Codigo numerico deve ser rejeitado na fronteira tipada");

void runAcceptanceScenarios() {
    using C = OperationStatus;
    using S = QueryStatus;
    using F = WithdrawalPurpose;
    using Test = std::pair<const char*, std::function<void()>>;
    const std::vector<Test> tests = {
        {"CT-01 recebimento valido",
         [] {
             TestFixture e;
             e.success(e.inMemoryStock.recordReceipt({e.code, 60, "NF 1523"}, "estoquista"), 100, 60);
         }},
        {"CT-02 quantidade zero",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({e.code, 0, "NF"}, "estoquista"), C::INVALID_QUANTITY);
         }},
        {"CT-03 codigo numerico rejeitado pelo contrato C++",
         [] {
             check(!AcceptsReceiptCode<int>::value, "tipo do codigo");
         }},
        {"CT-04 codigo nao cadastrado",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({"TINTA-999", 5, "NF"}, "estoquista"), C::CODE_NOT_FOUND);
         }},
        {"CT-05 entrada negativa",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({e.code, -2, "NF"}, "estoquista"), C::INVALID_QUANTITY);
         }},
        {"CT-06 referencia fiscal branca",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({e.code, 8, "  "}, "estoquista"), C::REFERENCE_REQUIRED);
         }},
        {"CT-07 entrada sem permissao",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({e.code, 8, "NF"}, "visitante"), C::ACCESS_DENIED);
         }},
        {"CT-08 fracao em saco",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({e.code, 1.5, "NF"}, "estoquista"), C::INVALID_QUANTITY);
         }},
        {"CT-09 codigo vazio",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({" ", 8, "NF"}, "estoquista"), C::CODE_REQUIRED);
         }},
        {"CT-10 codigo com simbolo",
         [] {
             TestFixture e;
             e.fail(e.inMemoryStock.recordReceipt({"CIM@12", 8, "NF"}, "estoquista"), C::INVALID_CODE);
         }},
        {"CT-11 saida para pedido",
         [] {
             TestFixture e(100);
             e.success(e.inMemoryStock.recordWithdrawal({e.code, 12, "pedido 884", F::ORDER}, "estoquista"),
                       88, -12);
             check(e.inMemoryStock.history()[0].purpose == F::ORDER, "finalidade");
         }},
        {"CT-12 saldo insuficiente",
         [] {
             TestFixture e(10);
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 20, "pedido", F::ORDER}, "estoquista"),
                    C::INSUFFICIENT_BALANCE);
         }},
        {"CT-13 codigo negativo textual",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({"-5", 1, "pedido", F::ORDER}, "estoquista"),
                    C::INVALID_CODE);
         }},
        {"CT-14 saida negativa",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, -3, "pedido", F::ORDER}, "estoquista"),
                    C::INVALID_QUANTITY);
         }},
        {"CT-15 saida zero",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 0, "pedido", F::ORDER}, "estoquista"),
                    C::INVALID_QUANTITY);
         }},
        {"CT-16 saida de produto ausente",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({"BRITA-999", 2, "pedido", F::ORDER}, "estoquista"),
                    C::CODE_NOT_FOUND);
         }},
        {"CT-17 pedido sem referencia",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 2, " ", F::ORDER}, "estoquista"),
                    C::REFERENCE_REQUIRED);
         }},
        {"CT-18 saida sem permissao",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 2, "pedido", F::ORDER}, "visitante"),
                    C::ACCESS_DENIED);
         }},
        {"CT-19 fracao na saida",
         [] {
             TestFixture e(20);
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 0.5, "pedido", F::ORDER}, "estoquista"),
                    C::INVALID_QUANTITY);
         }},
        {"CT-20 falta fisica",
         [] {
             TestFixture e(88);
             e.success(e.inMemoryStock.adjustInventory({e.code, 84, "contagem"}, "gestor"), 84, -4);
             check(e.inMemoryStock.history()[0].justification == "contagem", "justificativa");
         }},
        {"CT-21 ajuste sem justificativa",
         [] {
             TestFixture e(88);
             e.fail(e.inMemoryStock.adjustInventory({e.code, 84, ""}, "gestor"), C::JUSTIFICATION_REQUIRED);
         }},
        {"CT-22 contagem negativa",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({e.code, -1, "contagem"}, "gestor"), C::INVALID_COUNT);
         }},
        {"CT-23 contagem zero",
         [] {
             TestFixture e(8);
             e.success(e.inMemoryStock.adjustInventory({e.code, 0, "vazio"}, "gestor"), 0, -8);
         }},
        {"CT-24 codigo negativo no ajuste",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({"-1", 8, "contagem"}, "gestor"), C::INVALID_CODE);
         }},
        {"CT-25 simbolos no ajuste",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({"CIM@@2", 8, "contagem"}, "gestor"), C::INVALID_CODE);
         }},
        {"CT-26 ajuste de produto ausente",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({"TINTA-999", 8, "contagem"}, "gestor"),
                    C::CODE_NOT_FOUND);
         }},
        {"CT-27 justificativa branca",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({e.code, 9, "   "}, "gestor"), C::JUSTIFICATION_REQUIRED);
         }},
        {"CT-28 contagem igual sem justificativa",
         [] {
             TestFixture e(12);
             const OperationResult r = e.inMemoryStock.adjustInventory({e.code, 12, ""}, "gestor");
             check(r.success && r.status == C::NO_CHANGE && r.previousBalance == 12 && r.newBalance == 12 &&
                       !r.movementId && e.balance() == 12 && e.inMemoryStock.history().empty(),
                   "ajuste neutro");
         }},
        {"CT-29 fracao na contagem",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({e.code, 11.5, "contagem"}, "gestor"), C::INVALID_COUNT);
         }},
        {"CT-30 ajuste sem permissao",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory({e.code, 9, "contagem"}, "visitante"), C::ACCESS_DENIED);
         }},
        {"CT-31 contagem NaN",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory(
                        {e.code, std::numeric_limits<double>::quiet_NaN(), "contagem"}, "gestor"),
                    C::INVALID_COUNT);
         }},
        {"CT-32 contagem infinita",
         [] {
             TestFixture e(12);
             e.fail(e.inMemoryStock.adjustInventory(
                        {e.code, std::numeric_limits<double>::infinity(), "contagem"}, "gestor"),
                    C::INVALID_COUNT);
         }},
        {"CT-33 consulta existente",
         [] {
             TestFixture e(84);
             e.queryResult(S::SUCCESS, {e.code, ""}, 1);
         }},
        {"CT-34 consulta ausente",
         [] {
             TestFixture e(84);
             e.queryResult(S::NOT_FOUND, {"tinta-nao-cadastrada", ""});
         }},
        {"CT-35 codigo invalido na consulta",
         [] {
             TestFixture e;
             e.queryResult(S::INVALID_CODE, {"CIM@22", ""});
         }},
        {"CT-36 filtro vazio",
         [] {
             TestFixture e;
             e.queryResult(S::FILTER_REQUIRED, {"", ""});
         }},
        {"CT-37 consulta codigo negativo",
         [] {
             TestFixture e;
             e.queryResult(S::INVALID_CODE, {"-1", ""});
         }},
        {"CT-38 codigo textual zero valido",
         [] {
             TestFixture e;
             e.queryResult(S::NOT_FOUND, {"0", ""});
         }},
        {"CT-39 saldo zero encontrado",
         [] {
             TestFixture e(0);
             e.queryResult(S::SUCCESS, {e.code, ""}, 1);
         }},
        {"CT-40 consulta sem permissao",
         [] {
             TestFixture e;
             e.queryResult(S::ACCESS_DENIED, {e.code, ""}, 0, "visitante");
         }},
        {"CT-41 conferir saldo suficiente",
         [] {
             TestFixture e(88);
             const QueryResult<StockPosition> result = e.inMemoryStock.query({e.code, ""}, "leitor");
             check(result.status == S::SUCCESS && result.items.size() == 1, "produto nao encontrado");
             check(result.items.at(0).recordedBalance == 88 && result.items.at(0).recordedBalance >= 12,
                   "saldo para pedido");
             check(e.inMemoryStock.history().empty(), "consulta nao deve reservar estoque");
         }},
        {"CT-42 conferir saldo insuficiente",
         [] {
             TestFixture e(10);
             const QueryResult<StockPosition> result = e.inMemoryStock.query({e.code, ""}, "leitor");
             check(result.status == S::SUCCESS && result.items.size() == 1, "produto nao encontrado");
             check(result.items.at(0).recordedBalance == 10 && result.items.at(0).recordedBalance < 20,
                   "saldo abaixo do pedido");
             check(e.inMemoryStock.history().empty(), "consulta nao deve reservar estoque");
         }},
        {"CT-43 saldo mudou apos consulta",
         [] {
             TestFixture e(12);
             const QueryResult<StockPosition> first = e.inMemoryStock.query({e.code, ""}, "leitor");
             check(first.status == S::SUCCESS && first.items.at(0).recordedBalance == 12,
                   "saldo antes da retirada");
             const OperationResult withdrawal =
                 e.inMemoryStock.recordWithdrawal({e.code, 6, "pedido 884", F::ORDER}, "estoquista");
             check(withdrawal.success && withdrawal.newBalance == 6, "retirada entre consultas");
             const QueryResult<StockPosition> second = e.inMemoryStock.query({e.code, ""}, "leitor");
             check(second.status == S::SUCCESS && second.items.at(0).recordedBalance == 6,
                   "consulta deve mostrar o saldo atualizado");
             check(second.items.at(0).recordedBalance < 8 && e.inMemoryStock.history().size() == 1,
                   "consulta nao deve reservar estoque");
         }},
        {"CT-44 consumo interno",
         [] {
             TestFixture e(50, "material-interno");
             e.success(
                 e.inMemoryStock.recordWithdrawal({e.code, 3, "uso da loja", F::INTERNAL_USE}, "estoquista"),
                 47, -3);
             check(e.inMemoryStock.history()[0].purpose == F::INTERNAL_USE, "consumo auditado");
         }},
        {"CT-45 consumo acima do saldo",
         [] {
             TestFixture e(2, "material-interno");
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 3, "uso", F::INTERNAL_USE}, "estoquista"),
                    C::INSUFFICIENT_BALANCE);
         }},
        {"CT-46 consumo sem referencia interna",
         [] {
             TestFixture e(50, "material-interno");
             e.fail(e.inMemoryStock.recordWithdrawal({e.code, 3, " ", F::INTERNAL_USE}, "estoquista"),
                    C::REFERENCE_REQUIRED);
         }},
        {"CT-47 sobra justificada",
         [] {
             TestFixture e(30);
             e.success(e.inMemoryStock.adjustInventory({e.code, 32, "contagem"}, "gestor"), 32, 2);
         }},
        {"CT-48 sobra com saldo inicial zero",
         [] {
             TestFixture e(0);
             e.success(e.inMemoryStock.adjustInventory({e.code, 2, "contagem"}, "gestor"), 2, 2);
         }},
        {"CT-49 contagem fora da faixa",
         [] {
             TestFixture e(30);
             bool rejected = false;
             try {
                 (void)std::stod(std::string(1000, '9'));
             } catch (const std::out_of_range&) {
                 rejected = true;
             }
             check(rejected, "conversao de numero nao representavel");
             e.fail(e.inMemoryStock.adjustInventory({e.code, std::numeric_limits<double>::max(), "contagem"},
                                                    "gestor"),
                    C::INVALID_COUNT);
         }},
        {"CT-50 busca multiplos ordenados",
         [] {
             TestFixture e;
             e.inMemoryStock.registerProduct({"cimento-cp3", "Cimento CP-III", "saco", 0}, 25);
             e.queryResult(S::SUCCESS, {"", "cimento"}, 2);
             const QueryResult<StockPosition> r = e.inMemoryStock.query({"", "cimento"}, "leitor");
             check(r.items.at(0).code == "cimento-cp2" && r.items.at(1).code == "cimento-cp3" &&
                       r.items.at(1).recordedBalance == 25,
                   "ordenacao");
         }},
        {"CT-51 nome ausente",
         [] {
             TestFixture e;
             e.queryResult(S::NOT_FOUND, {"", "telha dourada"});
         }},
        {"CT-52 nome branco",
         [] {
             TestFixture e;
             e.queryResult(S::FILTER_REQUIRED, {"", "   "});
         }},
        {"CT-53 ignorar caixa",
         [] {
             TestFixture e;
             e.queryResult(S::SUCCESS, {"", "CIMENTO"}, 1);
         }},
        {"CT-54 combinar filtros por E",
         [] {
             TestFixture e;
             e.queryResult(S::NOT_FOUND, {e.code, "tijolo"});
         }},
        {"CT-55 controle no nome",
         [] {
             TestFixture e;
             e.queryResult(S::INVALID_FILTER, {"", std::string(1, '\x01')});
         }},
        {"CT-56 espacos externos", [] {
             TestFixture e;
             e.queryResult(S::SUCCESS, {"", " cimento "}, 1);
         }}};
    check(tests.size() == 56, "rastreabilidade incompleta");

    std::size_t passed = 0;
    for (const Test& test : tests) {
        try {
            test.second();
            ++passed;
            std::cout << "[OK] " << test.first << '\n';
        } catch (const std::exception& error) {
            std::cerr << "[FALHA] " << test.first << ": " << error.what() << '\n';
            throw;
        }
    }

    std::cout << passed << "/" << tests.size() << " cenarios aprovados.\n";
}
