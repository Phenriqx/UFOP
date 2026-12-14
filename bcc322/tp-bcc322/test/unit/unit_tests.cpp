#include "unit_tests.hpp"
#include "../shared/test_support.hpp"
#include "estoque/detail/handle_body.hpp"
#include "estoque/stock_factory.hpp"
#include "estoque/withdrawal_rule_group.hpp"

#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

struct TrackedBody final : detail::ReferenceCountedBody {
    explicit TrackedBody(int& destroyed) : destructionCount(destroyed) {
    }

    ~TrackedBody() override {
        ++destructionCount;
    }

    int& destructionCount;
    int balance = 0;
};

class WithdrawalLimit final : public Rule<WithdrawalData> {
public:
    bool allows(const WithdrawalData& data) const override {
        return data.withdrawnQuantity <= 5;
    }
};

class RejectWithdrawal final : public Rule<WithdrawalData> {
public:
    bool allows(const WithdrawalData&) const override {
        return false;
    }
};

class RecordingWithdrawalRule final : public Rule<WithdrawalData> {
public:
    RecordingWithdrawalRule(std::vector<int>& calls, int id, bool allowed)
        : calls_(calls), id_(id), allowed_(allowed) {
    }

    bool allows(const WithdrawalData&) const override {
        calls_.push_back(id_);
        return allowed_;
    }

private:
    std::vector<int>& calls_;
    int id_;
    bool allowed_;
};

class ThrowingWithdrawalRule final : public Rule<WithdrawalData> {
public:
    bool allows(const WithdrawalData&) const override {
        throw std::runtime_error("withdrawal rule unavailable");
    }
};

class PausingWithdrawalRule final : public Rule<WithdrawalData> {
public:
    PausingWithdrawalRule(std::promise<void>& entered, std::shared_future<void> resume)
        : entered_(entered), resume_(std::move(resume)) {
    }

    bool allows(const WithdrawalData&) const override {
        if (!hasPaused_.exchange(true)) {
            entered_.set_value();
            resume_.wait();
        }

        return true;
    }

private:
    std::promise<void>& entered_;
    std::shared_future<void> resume_;
    mutable std::atomic<bool> hasPaused_{false};
};

class RuleWithQuery final : public Rule<WithdrawalData> {
public:
    explicit RuleWithQuery(const StockService& stock) : stock_(stock) {
    }

    bool allows(const WithdrawalData& data) const override {
        const QueryResult<StockPosition> result = stock_.query({data.code, ""}, "leitor");
        return result.status == QueryStatus::SUCCESS;
    }

private:
    const StockService& stock_;
};

template <typename Function> void expectInvalidArgument(Function function) {
    bool threw = false;
    try {
        function();
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw, "argumento invalido deveria ser recusado");
}

} // namespace

void testStatusNames() {
    const std::pair<OperationStatus, const char*> operationCases[] = {
        {OperationStatus::SUCCESS, "SUCESSO"},
        {OperationStatus::NO_CHANGE, "SEM_ALTERACAO"},
        {OperationStatus::ACCESS_DENIED, "ACESSO_NEGADO"},
        {OperationStatus::CODE_REQUIRED, "CODIGO_OBRIGATORIO"},
        {OperationStatus::INVALID_CODE, "CODIGO_INVALIDO"},
        {OperationStatus::CODE_NOT_FOUND, "CODIGO_INEXISTENTE"},
        {OperationStatus::INVALID_QUANTITY, "QUANTIDADE_INVALIDA"},
        {OperationStatus::INVALID_COUNT, "CONTAGEM_INVALIDA"},
        {OperationStatus::INSUFFICIENT_BALANCE, "SALDO_INSUFICIENTE"},
        {OperationStatus::REFERENCE_REQUIRED, "REFERENCIA_OBRIGATORIA"},
        {OperationStatus::JUSTIFICATION_REQUIRED, "JUSTIFICATIVA_OBRIGATORIA"},
        {OperationStatus::WITHDRAWAL_RULE_REJECTED, "REGRA_SAIDA_REPROVADA"}};

    for (const std::pair<OperationStatus, const char*>& entry : operationCases) {
        check(std::string(statusCodeName(entry.first)) == entry.second, "nome de status da operacao");
    }

    const std::pair<QueryStatus, const char*> queryCases[] = {
        {QueryStatus::SUCCESS, "SUCESSO"},
        {QueryStatus::NOT_FOUND, "NAO_ENCONTRADO"},
        {QueryStatus::ACCESS_DENIED, "ACESSO_NEGADO"},
        {QueryStatus::INVALID_CODE, "CODIGO_INVALIDO"},
        {QueryStatus::FILTER_REQUIRED, "FILTRO_OBRIGATORIO"},
        {QueryStatus::INVALID_FILTER, "FILTRO_INVALIDO"}};

    for (const std::pair<QueryStatus, const char*>& entry : queryCases) {
        check(std::string(statusCodeName(entry.first)) == entry.second, "nome de status da consulta");
    }

    check(std::string(statusCodeName(static_cast<OperationStatus>(-1))) == "DESCONHECIDO",
          "status desconhecido da operacao");
    check(std::string(statusCodeName(static_cast<QueryStatus>(-1))) == "DESCONHECIDO",
          "status desconhecido da consulta");
}

void testHandleBody() {
    int destroyed = 0;
    {
        detail::Handle<TrackedBody> survivor(std::in_place, destroyed);
        {
            detail::Handle<TrackedBody> original(std::in_place, destroyed);
            detail::Handle<TrackedBody> copy(original);
            copy->balance = 42;
            check(original->balance == 42, "a copia deve compartilhar o corpo");

            survivor = original;
            const detail::Handle<TrackedBody>& sameHandle = survivor;
            survivor = sameHandle;
            check(destroyed == 1, "a atribuicao deve liberar apenas o corpo substituido");
        }
        check(destroyed == 1 && survivor->balance == 42, "o ultimo handle deve manter o corpo vivo");
    }
    check(destroyed == 2, "cada corpo deve ser destruido exatamente uma vez");
}

void testContracts() {
    static_assert(!std::is_copy_constructible<InMemoryStockService>::value,
                  "Servico com mutex nao pode ser copiado");
    static_assert(!std::is_move_constructible<InMemoryStockService>::value,
                  "Servico com mutex nao pode ser movido");
    static_assert(!std::is_copy_assignable<InMemoryStockService>::value,
                  "Servico nao pode receber atribuicao por copia");
    static_assert(!std::is_move_assignable<InMemoryStockService>::value,
                  "Servico nao pode receber atribuicao por movimento");

    Collection<int> numbers;
    numbers.add(7);
    numbers.add(13);
    check(numbers.size() == 2 && numbers.at(1) == 13, "colecao");

    Collection<int> copy = numbers;
    copy.add(21);
    check(copy.size() == 3 && numbers.size() == 2, "copia da colecao deve ser independente");

    bool outOfRange = false;
    try {
        (void)numbers.at(2);
    } catch (const std::out_of_range&) {
        outOfRange = true;
    }
    check(outOfRange, "limites da colecao");

    std::shared_ptr<int> clockResource = std::make_shared<int>(0);
    const std::weak_ptr<int> clockLifetime = clockResource;
    StockClockUtc trackedClock = [clockResource = std::move(clockResource)] {
        ++*clockResource;
        return "2026-11-12T12:00:00Z";
    };
    expectInvalidArgument([&] {
        InMemoryStockService stock({}, std::move(trackedClock));
    });
    check(clockLifetime.expired(), "a falha na construcao deve liberar o recurso do relogio");

    TestFixture fixture;
    Query<StockPosition, StockFilter>& queryResult = fixture.inMemoryStock;
    check(queryResult.query({fixture.code, ""}, "leitor").items.size() == 1,
          "substituicao pela interface Consulta");

    expectInvalidArgument([&] {
        fixture.inMemoryStock.registerProduct({" cimento-cp2 ", "Duplicado", "saco", 0});
    });
    expectInvalidArgument([&] {
        fixture.inMemoryStock.registerProduct({"-1", "Invalido", "saco", 0});
    });
    expectInvalidArgument([&] {
        fixture.inMemoryStock.registerProduct({"novo", "Invalido", "saco", 3});
    });
    expectInvalidArgument([&] {
        fixture.inMemoryStock.registerProduct({"novo", "Invalido", "kg", 3}, 0.0001);
    });
    expectInvalidArgument([&] {
        fixture.inMemoryStock.addWithdrawalRule(nullptr);
    });
}

void testStockFactory() {
    const StockPermissionCheck permissionCheck = [](const std::string& actor, StockAction) {
        return actor == "operador";
    };
    const std::vector<InitialStockItem> catalog = {
        {{"cimento-cp2", "Cimento CP-II", "saco", 0}, 40},
        {{"areia", "Areia", "kg", 3}, 12.5},
    };
    int clockCalls = 0;
    const StockServicePtr stock = createInMemoryStockService(permissionCheck, catalog, [&] {
        ++clockCalls;
        return "2026-11-12T12:00:00Z";
    });

    const QueryResult<StockPosition> cement = stock->query({"cimento-cp2", ""}, "operador");
    const QueryResult<StockPosition> sand = stock->query({"areia", ""}, "operador");
    check(cement.status == QueryStatus::SUCCESS && cement.items.at(0).recordedBalance == 40,
          "saldo inicial do cimento pela fabrica");
    check(sand.status == QueryStatus::SUCCESS && sand.items.at(0).recordedBalance == 12.5,
          "saldo inicial da areia pela fabrica");
    check(stock->query({"areia", ""}, "visitante").status == QueryStatus::ACCESS_DENIED,
          "callback de permissao da fabrica");
    check(clockCalls == 0, "catalogo inicial nao deve registrar movimentacao");

    const OperationResult receipt = stock->recordReceipt({"cimento-cp2", 1, "NF"}, "operador");
    check(receipt.success && receipt.newBalance == 41 && receipt.movementId == "MOV-1" && clockCalls == 1,
          "primeira movimentacao com o relogio da fabrica");

    std::vector<InitialStockItem> duplicateCatalog = catalog;
    duplicateCatalog[1].product.code = " cimento-cp2 ";
    std::shared_ptr<int> permissionResource = std::make_shared<int>(0);
    const std::weak_ptr<int> permissionLifetime = permissionResource;
    StockPermissionCheck trackedPermission =
        [permissionResource = std::move(permissionResource)](const std::string&, StockAction) {
            ++*permissionResource;
            return true;
        };
    expectInvalidArgument([&] {
        createInMemoryStockService(std::move(trackedPermission), duplicateCatalog);
    });
    check(permissionLifetime.expired(), "a falha no catalogo deve liberar os recursos do corpo");
    expectInvalidArgument([&] {
        createInMemoryStockService({}, catalog);
    });
}

void testStockServiceIsolation() {
    TestFixture first(40);
    TestFixture second(40);

    const OperationResult firstReceipt =
        first.inMemoryStock.recordReceipt({first.code, 2, "NF-1"}, "estoquista");
    check(firstReceipt.success && firstReceipt.movementId == "MOV-1", "primeira entrada no primeiro estoque");
    check(first.balance() == 42 && first.inMemoryStock.history().size() == 1,
          "a entrada deve atualizar o saldo e o historico do primeiro estoque");
    check(second.balance() == 40 && second.inMemoryStock.history().empty(),
          "a entrada no primeiro estoque nao deve afetar o segundo");

    const OperationResult secondReceipt =
        second.inMemoryStock.recordReceipt({second.code, 1, "NF-2"}, "estoquista");
    check(secondReceipt.success && secondReceipt.movementId == "MOV-1",
          "cada estoque deve iniciar sua propria sequencia de movimentos");
    check(first.balance() == 42 && second.balance() == 41, "os estoques devem manter saldos independentes");
}

void testValidationAndRules() {
    TestFixture fixture;
    StockService& api = fixture.inMemoryStock;
    api.addWithdrawalRule(std::make_shared<WithdrawalLimit>());

    fixture.fail(api.recordWithdrawal({fixture.code, 6, "pedido", WithdrawalPurpose::ORDER}, "estoquista"),
                 OperationStatus::WITHDRAWAL_RULE_REJECTED);
    fixture.fail(api.recordWithdrawal({fixture.code, 99, "pedido", WithdrawalPurpose::ORDER}, "estoquista"),
                 OperationStatus::INSUFFICIENT_BALANCE);
    fixture.fail(api.recordReceipt({"@", 0, ""}, "visitante"), OperationStatus::ACCESS_DENIED);
    fixture.fail(api.recordReceipt({"@", 0, ""}, "estoquista"), OperationStatus::INVALID_CODE);
    fixture.fail(api.recordReceipt({"ausente", 0, ""}, "estoquista"), OperationStatus::CODE_NOT_FOUND);
    fixture.fail(api.recordReceipt({fixture.code, 0, ""}, "estoquista"), OperationStatus::INVALID_QUANTITY);
    fixture.queryResult(QueryStatus::ACCESS_DENIED, {"@", std::string(1, '\x01')}, 0, "visitante");

    expectInvalidArgument([&] {
        api.recordWithdrawal({fixture.code, 1, "pedido", static_cast<WithdrawalPurpose>(99)}, "estoquista");
    });
    check(fixture.balance() == 40 && fixture.inMemoryStock.history().empty(),
          "finalidade invalida alterou o estoque");

    // The rule may query the service without blocking the operation.
    TestFixture reentrant;
    reentrant.inMemoryStock.addWithdrawalRule(std::make_shared<RuleWithQuery>(reentrant.inMemoryStock));
    check(reentrant.inMemoryStock
              .recordWithdrawal({reentrant.code, 1, "pedido", WithdrawalPurpose::ORDER}, "estoquista")
              .success,
          "regra que consulta o estoque");
}

void testWithdrawalRuleGroups() {
    expectInvalidArgument([] {
        WithdrawalRuleGroup invalidGroup({nullptr});
    });

    std::vector<int> calls;
    TestFixture fixture;
    StockService& stock = fixture.inMemoryStock;
    const std::shared_ptr<const Rule<WithdrawalData>> emptyGroup = std::make_shared<WithdrawalRuleGroup>();
    stock.addWithdrawalRule(emptyGroup);
    const WithdrawalData withdrawal{fixture.code, 1, "order", WithdrawalPurpose::ORDER};
    check(stock.recordWithdrawal(withdrawal, "estoquista").success, "grupo vazio deve aprovar a retirada");

    const std::shared_ptr<const Rule<WithdrawalData>> first =
        std::make_shared<RecordingWithdrawalRule>(calls, 1, true);
    const std::shared_ptr<const Rule<WithdrawalData>> nested =
        std::make_shared<WithdrawalRuleGroup>(WithdrawalRuleGroup::RuleList{
            std::make_shared<RecordingWithdrawalRule>(calls, 2, true),
            std::make_shared<RecordingWithdrawalRule>(calls, 3, false),
            std::make_shared<ThrowingWithdrawalRule>()});
    const std::shared_ptr<const Rule<WithdrawalData>> group =
        std::make_shared<WithdrawalRuleGroup>(WithdrawalRuleGroup::RuleList{
            first, nested, std::make_shared<ThrowingWithdrawalRule>()});
    stock.addWithdrawalRule(group);
    stock.addWithdrawalRule(std::make_shared<ThrowingWithdrawalRule>());

    const OperationResult rejected = stock.recordWithdrawal(withdrawal, "estoquista");
    check(!rejected.success && rejected.status == OperationStatus::WITHDRAWAL_RULE_REJECTED,
          "grupo deve rejeitar a retirada");
    check(!rejected.previousBalance && !rejected.newBalance && !rejected.movementId,
          "recusa nao deve expor saldos/id");
    check(calls == std::vector<int>{1, 2, 3}, "regras devem executar em ordem ate a primeira rejeicao");
    check(fixture.balance() == 39 && fixture.inMemoryStock.history().size() == 1,
          "rejeicao do grupo deve preservar saldo e historico");
}

void testPrecisionAndUnicode() {
    InMemoryStockService stock([](const std::string&, StockAction) {
        return true;
    });
    stock.registerProduct({"areia", "Areia", "kg", 3});

    for (int i = 0; i < 100; ++i) {
        check(stock.recordReceipt({"areia", 0.001, "NF"}, "operador").success, "entrada fracionaria valida");
    }
    check(stock.query({"areia", ""}, "operador").items.at(0).recordedBalance == 0.1,
          "acumulo decimal no saldo");
    check(stock.recordReceipt({"areia", 0.0001, "NF"}, "operador").status ==
              OperationStatus::INVALID_QUANTITY,
          "quarta casa decimal aceita");
    check(stock.recordWithdrawal({"areia", 0.1, "pedido", WithdrawalPurpose::ORDER}, "operador").newBalance ==
              0,
          "baixa exata");

    stock.registerProduct({"limite", "Limite", "kg", 3}, MAX_QUANTITY);
    check(stock.recordReceipt({"limite", 0.001, "NF"}, "operador").status ==
              OperationStatus::INVALID_QUANTITY,
          "saldo acima do limite");
    check(stock.recordReceipt({"areia", std::numeric_limits<double>::infinity(), "NF"}, "operador").status ==
              OperationStatus::INVALID_QUANTITY,
          "quantidade infinita");

    InMemoryStockService largeQuantities([](const std::string&, StockAction) {
        return true;
    });
    largeQuantities.registerProduct({"saco-grande", "Saco grande", "saco", 0});
    check(largeQuantities.recordReceipt({"saco-grande", 999999999.9999995, "NF"}, "operador").status ==
              OperationStatus::INVALID_QUANTITY,
          "fracao grande arredondada como inteiro");
    check(
        largeQuantities.adjustInventory({"saco-grande", 999999999.9999995, "contagem"}, "operador").status ==
            OperationStatus::INVALID_COUNT,
        "contagem grande arredondada como inteiro");
    check(largeQuantities.history().empty(), "quantidade invalida alterou historico");

    check(largeQuantities.recordReceipt({"saco-grande", MAX_QUANTITY, "NF"}, "operador").success,
          "inteiro no limite deve ser aceito");
    check(largeQuantities
                  .recordWithdrawal({"saco-grande", 999999999.9999995, "retirada", WithdrawalPurpose::ORDER},
                                    "operador")
                  .status == OperationStatus::INVALID_QUANTITY,
          "saida grande fracionaria aceita");
    check(largeQuantities.query({"saco-grande", ""}, "operador").items.at(0).recordedBalance ==
                  MAX_QUANTITY &&
              largeQuantities.history().size() == 1,
          "saida invalida alterou saldo ou historico");

    largeQuantities.registerProduct({"kg-grande", "Kg grande", "kg", 3});
    check(largeQuantities.recordReceipt({"kg-grande", 999999999.9999, "NF"}, "operador").status ==
              OperationStatus::INVALID_QUANTITY,
          "kg grande com quarta casa decimal");
    check(largeQuantities.recordReceipt({"kg-grande", 999999999.999, "NF"}, "operador").success,
          "kg grande com tres casas decimais");

    stock.registerProduct({"agua", u8"Água sanitária", "unidade", 0}, 1);
    check(stock.query({"", u8"ÁGUA"}, "operador").items.size() == 1,
          "comparacao Unicode sem diferenciar maiusculas");
    check(stock.query({"", "agua"}, "operador").status == QueryStatus::NOT_FOUND,
          "acentos nao devem ser removidos");
    check(stock.query({"AGUA", ""}, "operador").status == QueryStatus::NOT_FOUND,
          "codigo deve diferenciar maiusculas");
    check(stock.query({" agua ", ""}, "operador").items.size() == 1, "espacos externos no codigo");
    check(stock.query({"", std::string(1, static_cast<char>(0xff))}, "operador").status ==
              QueryStatus::INVALID_FILTER,
          "UTF-8 invalido");
    check(stock.query({"", std::string("\xc3", 1)}, "operador").status == QueryStatus::INVALID_FILTER,
          "UTF-8 truncado");
    check(stock.query({"", std::string("\xed\xa0\x80", 3)}, "operador").status == QueryStatus::INVALID_FILTER,
          "surrogate em UTF-8");
    check(stock.query({"", std::string("\xc0\xaf", 2)}, "operador").status == QueryStatus::INVALID_FILTER,
          "sequencia UTF-8 excessivamente longa");
    check(stock.query({"", std::string("\xe2\x28\xa1", 3)}, "operador").status == QueryStatus::INVALID_FILTER,
          "byte de continuacao invalido");
    check(stock.query({"", std::string("\xf4\x90\x80\x80", 4)}, "operador").status ==
              QueryStatus::INVALID_FILTER,
          "codigo Unicode fora do intervalo");
    stock.registerProduct({"entrega", u8"  Peça 🚚  ", "unidade", 0}, 1);
    check(stock.query({"", u8"PEÇA 🚚"}, "operador").items.size() == 1,
          "Unicode com caracteres de quatro bytes e aparagem");
}

void testTechnicalFailure() {
    bool shouldFail = true;
    InMemoryStockService stock(
        [](const std::string&, StockAction) {
            return true;
        },
        [&] {
            if (shouldFail) {
                throw std::runtime_error("relogio indisponivel");
            }
            return std::string("2026-11-12T12:00:00Z");
        });
    stock.registerProduct({"A", "Teste", "unidade", 0}, 5);

    bool threw = false;
    try {
        stock.recordReceipt({"A", 1, "NF"}, "operador");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    check(threw && stock.history().empty() &&
              stock.query({"A", ""}, "operador").items.at(0).recordedBalance == 5,
          "falha tecnica nao pode alterar estado");

    std::string instant = "INVALIDO";
    InMemoryStockService invalidClock(
        [](const std::string&, StockAction) {
            return true;
        },
        [&] {
            return instant;
        });
    invalidClock.registerProduct({"B", "Teste UTC", "unidade", 0}, 5);

    for (const char* text :
         {"INVALIDO", "2026-02-30T12:00:00Z", "2026-11-12T24:00:00Z", "2026-11-12T12:00:00+00:00"}) {
        instant = text;
        bool rejected = false;
        try {
            (void)invalidClock.recordReceipt({"B", 1, "NF"}, "operador");
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        check(rejected && invalidClock.history().empty() &&
                  invalidClock.query({"B", ""}, "operador").items.at(0).recordedBalance == 5,
              "relogio invalido alterou estado");
    }

    instant = "2024-02-29T12:00:00Z";
    const OperationResult validMovement = invalidClock.recordReceipt({"B", 1, "NF"}, "operador");
    check(validMovement.success && validMovement.movementId == "MOV-1" &&
              invalidClock.history().front().utcTimestamp == instant,
          "data UTC valida ou identificador apos falha");

    shouldFail = false;
    const OperationResult result = stock.recordReceipt({"A", 1, "NF"}, "operador");
    check(result.movementId == "MOV-1", "falha consumiu identificador");

    std::vector<StockMovement> copy = stock.history();
    copy.clear();
    check(stock.history().size() == 1, "historico deve ser um snapshot");
}

void testCallbackFailures() {
    bool permissionUnavailable = true;
    InMemoryStockService permissionStock([&](const std::string&, StockAction) {
        if (permissionUnavailable) {
            throw std::runtime_error("permission service unavailable");
        }

        return true;
    });
    permissionStock.registerProduct({"callback-item", "Callback item", "unidade", 0}, 5);

    bool permissionFailed = false;
    try {
        (void)permissionStock.recordReceipt({"callback-item", 1, "NF"}, "operator");
    } catch (const std::runtime_error&) {
        permissionFailed = true;
    }

    check(permissionFailed && permissionStock.history().empty(),
          "falha de permissao deve preservar historico");

    permissionUnavailable = false;
    const QueryResult<StockPosition> beforeReceipt = permissionStock.query({"callback-item", ""}, "operator");
    check(beforeReceipt.status == QueryStatus::SUCCESS && beforeReceipt.items.at(0).recordedBalance == 5,
          "falha de permissao deve preservar saldo");

    const OperationResult receipt = permissionStock.recordReceipt({"callback-item", 1, "NF"}, "operator");
    check(receipt.success && receipt.movementId == "MOV-1" && permissionStock.history().size() == 1,
          "falha de permissao nao deve consumir identificador");

    TestFixture fixture;
    fixture.inMemoryStock.addWithdrawalRule(std::make_shared<ThrowingWithdrawalRule>());

    bool ruleFailed = false;
    try {
        (void)fixture.inMemoryStock.recordWithdrawal({fixture.code, 1, "order", WithdrawalPurpose::ORDER},
                                                     "estoquista");
    } catch (const std::runtime_error&) {
        ruleFailed = true;
    }

    check(ruleFailed && fixture.balance() == 40 && fixture.inMemoryStock.history().empty(),
          "falha da regra deve preservar saldo e historico");

    const OperationResult nextReceipt =
        fixture.inMemoryStock.recordReceipt({fixture.code, 1, "NF"}, "estoquista");
    check(nextReceipt.success && nextReceipt.movementId == "MOV-1",
          "falha da regra nao deve consumir identificador");
}

void testConcurrentRuleRegistration() {
    TestFixture fixture;
    std::promise<void> ruleEntered;
    std::future<void> entered = ruleEntered.get_future();
    std::promise<void> releaseRule;
    std::shared_future<void> resume = releaseRule.get_future().share();

    fixture.inMemoryStock.addWithdrawalRule(std::make_shared<PausingWithdrawalRule>(ruleEntered, resume));

    OperationResult firstWithdrawal{};
    std::exception_ptr threadFailure;
    std::thread worker([&] {
        try {
            firstWithdrawal = fixture.inMemoryStock.recordWithdrawal(
                {fixture.code, 1, "order", WithdrawalPurpose::ORDER}, "estoquista");
        } catch (...) {
            threadFailure = std::current_exception();
        }
    });

    const std::future_status enteredStatus = entered.wait_for(std::chrono::seconds(5));
    if (enteredStatus != std::future_status::ready) {
        releaseRule.set_value();
        worker.join();
        check(false, "regra concorrente nao foi acionada");
    }

    // This rule must affect subsequent withdrawals, not the running snapshot.
    fixture.inMemoryStock.addWithdrawalRule(std::make_shared<RejectWithdrawal>());
    releaseRule.set_value();
    worker.join();
    if (threadFailure) {
        std::rethrow_exception(threadFailure);
    }

    check(firstWithdrawal.success && firstWithdrawal.movementId == "MOV-1" && fixture.balance() == 39 &&
              fixture.inMemoryStock.history().size() == 1,
          "nova regra afetou uma retirada que ja estava em execucao");

    const OperationResult secondWithdrawal = fixture.inMemoryStock.recordWithdrawal(
        {fixture.code, 1, "order", WithdrawalPurpose::ORDER}, "estoquista");

    check(!secondWithdrawal.success && secondWithdrawal.status == OperationStatus::WITHDRAWAL_RULE_REJECTED &&
              fixture.balance() == 39 && fixture.inMemoryStock.history().size() == 1,
          "nova regra nao foi aplicada na proxima retirada");
}

void testBalanceChangedDuringWithdrawalRule() {
    TestFixture fixture(5);
    std::promise<void> ruleEntered;
    std::future<void> entered = ruleEntered.get_future();
    std::promise<void> releaseRule;
    std::shared_future<void> resume = releaseRule.get_future().share();

    fixture.inMemoryStock.addWithdrawalRule(std::make_shared<PausingWithdrawalRule>(ruleEntered, resume));

    OperationResult withdrawal{};
    std::exception_ptr withdrawalFailure;
    std::thread worker([&] {
        try {
            withdrawal = fixture.inMemoryStock.recordWithdrawal(
                {fixture.code, 4, "pedido", WithdrawalPurpose::ORDER}, "estoquista");
        } catch (...) {
            withdrawalFailure = std::current_exception();
        }
    });

    if (entered.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        releaseRule.set_value();
        worker.join();
        check(false, "regra de retirada nao foi acionada");
    }

    // Changes the balance while the withdrawal is waiting outside the stock mutex.
    OperationResult adjustment{};
    std::exception_ptr adjustmentFailure;
    try {
        adjustment = fixture.inMemoryStock.adjustInventory({fixture.code, 0, "contagem"}, "gestor");
    } catch (...) {
        adjustmentFailure = std::current_exception();
    }

    releaseRule.set_value();
    worker.join();
    if (adjustmentFailure) {
        std::rethrow_exception(adjustmentFailure);
    }
    if (withdrawalFailure) {
        std::rethrow_exception(withdrawalFailure);
    }

    const std::vector<StockMovement> history = fixture.inMemoryStock.history();
    check(adjustment.success && adjustment.movementId == "MOV-1" && fixture.balance() == 0 &&
              history.size() == 1 && history.front().type == MovementType::Adjustment,
          "ajuste concorrente nao foi registrado corretamente");
    check(!withdrawal.success && withdrawal.status == OperationStatus::INSUFFICIENT_BALANCE &&
              !withdrawal.movementId && !withdrawal.previousBalance && !withdrawal.newBalance,
          "retirada nao revalidou saldo alterado durante regra");

    const OperationResult receipt = fixture.inMemoryStock.recordReceipt({fixture.code, 1, "NF"}, "estoquista");
    check(receipt.success && receipt.movementId == "MOV-2" && fixture.inMemoryStock.history().size() == 2,
          "retirada recusada consumiu identificador");
}

void testConcurrency() {
    TestFixture fixture(100);
    std::atomic<int> successes{0};
    std::atomic<int> errors{0};
    std::atomic<bool> finished{false};

    std::thread observer([&] {
        while (!finished.load()) {
            const QueryResult<StockPosition> result =
                fixture.inMemoryStock.query({fixture.code, ""}, "leitor");
            const double balance = result.items.at(0).recordedBalance;
            if (balance < 0 || balance > 100) {
                ++errors;
            }
        }
    });

    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < 100; ++j) {
                const OperationResult result = fixture.inMemoryStock.recordWithdrawal(
                    {fixture.code, 1, "pedido", WithdrawalPurpose::ORDER}, "estoquista");
                if (result.success) {
                    ++successes;
                } else if (result.status != OperationStatus::INSUFFICIENT_BALANCE) {
                    ++errors;
                }
            }
        });
    }

    for (std::thread& thread : threads) {
        thread.join();
    }
    finished = true;
    observer.join();

    const std::vector<StockMovement> history = fixture.inMemoryStock.history();
    check(errors == 0 && successes == 100 && fixture.balance() == 0 && history.size() == 100,
          "atomicidade concorrente");
    for (std::size_t i = 0; i < history.size(); ++i) {
        const StockMovement& movement = history[i];
        check(movement.id == "MOV-" + std::to_string(i + 1) &&
                  movement.previousBalance == 100 - static_cast<double>(i) &&
                  movement.newBalance == 99 - static_cast<double>(i),
              "historico concorrente inconsistente");
    }
}
