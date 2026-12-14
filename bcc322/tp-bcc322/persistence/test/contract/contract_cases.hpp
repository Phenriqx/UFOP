/** Casos reutilizáveis por qualquer Factory injetada; não conhecem SQLite. */
#ifndef GI_PERSISTENCE_CONTRACT_CASES_HPP
#define GI_PERSISTENCE_CONTRACT_CASES_HPP
#include "../shared/test_support.hpp"
namespace pt {
using ContractCase = FactoryCase;
std::vector<ContractCase> contractCases();
} // namespace pt
#endif
