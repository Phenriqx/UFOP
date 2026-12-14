/**
 * @file withdrawal_rule_group.hpp
 * @brief Composite for optional withdrawal rules.
 */
#ifndef STOCK_WITHDRAWAL_RULE_GROUP_HPP
#define STOCK_WITHDRAWAL_RULE_GROUP_HPP

#include "contracts.hpp"

#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

/// An immutable group that can be registered wherever a withdrawal rule is accepted.
class WithdrawalRuleGroup final : public Rule<WithdrawalData> {
public:
    using RuleList = std::vector<std::shared_ptr<const Rule<WithdrawalData>>>;

    /// @throws std::invalid_argument If any child rule is null.
    explicit WithdrawalRuleGroup(RuleList rules = {}) : rules_(std::move(rules)) {
        for (const std::shared_ptr<const Rule<WithdrawalData>>& rule : rules_) {
            requireRule(rule);
        }
    }

    /**
     * @brief Evaluates children in order until one rejects. An empty group approves.
     * @note Children must support concurrent calls. Exceptions propagate to the caller.
     */
    bool allows(const WithdrawalData& data) const override {
        for (const std::shared_ptr<const Rule<WithdrawalData>>& rule : rules_) {
            if (!rule->allows(data)) {
                return false;
            }
        }

        return true;
    }

private:
    friend class InMemoryStockService;

    static void requireRule(const std::shared_ptr<const Rule<WithdrawalData>>& rule) {
        if (!rule) {
            throw std::invalid_argument("Regra de saida nula");
        }
    }

    static std::shared_ptr<const WithdrawalRuleGroup> withAddedRule(
        const WithdrawalRuleGroup* group, const std::shared_ptr<const Rule<WithdrawalData>>& rule) {
        RuleList rules;
        if (group) {
            rules.reserve(group->rules_.size() + 1);
            rules.insert(rules.end(), group->rules_.begin(), group->rules_.end());
        }
        rules.push_back(rule);

        return std::make_shared<const WithdrawalRuleGroup>(std::move(rules));
    }

    const RuleList rules_;
};

#endif
