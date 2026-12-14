#include "business_cases.hpp"
#include "../shared/sqlite_fixture.hpp"
int main() {
    std::vector<pt::Test> tests;
    for (const pt::FactoryCase& entry : pt::businessCases()) {
        tests.push_back({entry.first,
                         [test = entry.second] {
                             pt::TestDatabase db;
                             gp::FactoryHandle factory = db.factory();
                             test(*factory);
                         },
                         entry.file});
    }
    return pt::run("Funcionais e variacoes de negocio", tests, __FILE__);
}
