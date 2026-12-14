// Consumidor externo: não compila o adaptador nem vincula o driver SQLite.
#include "../contract/contract_cases.hpp"
#include "../functional/business_cases.hpp"
#include "../shared/sqlite_fixture.hpp"

int main() {
    std::vector<pt::Test> tests;
    std::vector<pt::ContractCase> cases = pt::contractCases();
    const std::vector<pt::FactoryCase> business = pt::businessCases();
    cases.insert(cases.end(), business.begin(), business.end());
    for (const pt::ContractCase& entry : cases) {
        tests.push_back({entry.first,
                         [test = entry.second] {
                             pt::TestDatabase db;
                             gp::FactoryHandle factory = db.factory();
                             test(*factory);
                         },
                         entry.file});
    }
    tests.push_back({"objetos sobrevivem a factory na DLL", [] {
                         pt::TestDatabase db;
                         gp::FactoryHandle factory = db.factory();
                         gp::UnitOfWorkHandle work = factory->createUnitOfWork();
                         factory.reset();
                         work->stock().add(pt::product());
                         work->commit();
                         work.reset();
                         gp::FactoryHandle reopened = db.factory();
                         pt::require(pt::read(*reopened).balance == 40000,
                                     "Destruicao pela DLL perdeu dados ou invalidou a unidade");
                     }});
    return pt::run("DLL: contratos e negocios alternativos", tests, __FILE__);
}
