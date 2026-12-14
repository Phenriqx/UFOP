#include "unit_tests.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        testStatusNames();
        testContracts();
        testHandleBody();
        testStockFactory();
        testStockServiceIsolation();
        testValidationAndRules();
        testWithdrawalRuleGroups();
        testPrecisionAndUnicode();
        testTechnicalFailure();
        testCallbackFailures();
        testConcurrentRuleRegistration();
        testBalanceChangedDuringWithdrawalRule();
        testConcurrency();

        std::cout << "Status, contratos, extensoes, precisao, Unicode, falha tecnica, callbacks e "
                     "concorrencia: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Falha: " << error.what() << '\n';
        return 1;
    }
}
