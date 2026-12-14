/** Consumidor exclusivamente de teste: representa políticas alternativas de
 * negócio. Não integra a API de produção e depende somente dos contratos.
 */
#ifndef GI_PERSISTENCE_TEST_BUSINESS_CLIENT_HPP
#define GI_PERSISTENCE_TEST_BUSINESS_CLIENT_HPP
#include "test_support.hpp"

namespace pt {
using WithdrawalPolicy = std::function<bool(const gp::StockRecord&, std::int64_t, const std::string&)>;
class BusinessClient {
public:
    explicit BusinessClient(gp::PersistenceFactory& factory) : factory_(factory) {
    }

    bool withdraw(const std::string& code, std::int64_t quantity, const std::string& operation,
                  const std::string& actor, const WithdrawalPolicy& policy,
                  const std::string& kind = "withdrawal") {
        gp::UnitOfWorkHandle unit = factory_.createUnitOfWork();
        const std::optional<gp::StockRecord> current = unit->stock().find(code);
        if (!current || quantity <= 0 || quantity > current->balance || !policy(*current, quantity, actor)) {
            return false; // Saída de escopo sem commit não deixa gravações.
        }
        gp::StockChange request = change(operation, code, current->version, current->balance - quantity);
        request.kind = kind;
        request.actor = actor;
        request.reference.clear();
        unit->stock().recordChange(request);
        unit->commit();
        return true;
    }

    bool reconcile(const std::string& code, std::int64_t counted, const std::string& operation,
                   bool justificationRequired, const std::string& justification) {
        gp::UnitOfWorkHandle unit = factory_.createUnitOfWork();
        std::optional<gp::StockRecord> current = unit->stock().find(code);
        if (!current || counted < 0) {
            return false;
        }
        if (counted == current->balance) {
            return true;
        }
        if (justificationRequired && justification.empty()) {
            return false;
        }
        gp::StockChange request = change(operation, code, current->version, counted);
        request.kind = "reconciliation";
        if (!justification.empty()) {
            request.justification = justification;
        }
        unit->stock().recordChange(request);
        unit->commit();
        return true;
    }

    bool receive(const std::string& code, std::int64_t quantity, std::int64_t ceiling,
                 const std::string& operation) {
        gp::UnitOfWorkHandle unit = factory_.createUnitOfWork();
        std::optional<gp::StockRecord> current = unit->stock().find(code);
        // Subtração antes da soma evita overflow, mesmo em políticas com teto maior.
        if (!current || quantity <= 0 || current->balance > ceiling ||
            quantity > ceiling - current->balance) {
            return false;
        }
        unit->stock().recordChange(change(operation, code, current->version, current->balance + quantity));
        unit->commit();
        return true;
    }

private:
    gp::PersistenceFactory& factory_;
};
} // namespace pt
#endif
