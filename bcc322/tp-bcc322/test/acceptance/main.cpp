#include "scenarios.hpp"

#include <exception>
#include <iostream>

int main() {
    try {
        runAcceptanceScenarios();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Falha de aceitacao: " << error.what() << '\n';
        return 1;
    }
}
