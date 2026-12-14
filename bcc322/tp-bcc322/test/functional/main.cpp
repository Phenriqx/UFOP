#include "functional_tests.hpp"
#include "../shared/test_support.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        TestFixture fixture;
        testReceipt(fixture);
        testWithdrawal(fixture);
        testAdjustmentAndQuery(fixture);

        testReceiptIndependently();
        testWithdrawalIndependently();
        testAdjustmentIndependently();

        std::cout << "Fluxo integrado e operacoes independentes: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Falha no fluxo integrado: " << error.what() << '\n';
        return 1;
    }
}
