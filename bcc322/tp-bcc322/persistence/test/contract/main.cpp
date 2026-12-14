// A montagem escolhe SQLite; os casos de contrato permanecem independentes dele.
#include "contract_cases.hpp"
#include "../shared/sqlite_fixture.hpp"
int main() {
    std::vector<pt::Test> tests;
    for (const pt::ContractCase& entry : pt::contractCases()) {
        tests.push_back({entry.first,
                         [test = entry.second] {
                             pt::TestDatabase db;
                             gp::FactoryHandle factory = db.factory();
                             test(*factory);
                         },
                         entry.file});
    }
    return pt::run("Contrato", tests, __FILE__);
}
