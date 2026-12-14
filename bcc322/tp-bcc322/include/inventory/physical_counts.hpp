#ifndef GI_PHYSICAL_COUNTS_HPP
#define GI_PHYSICAL_COUNTS_HPP

#include <cstdint>
#include <optional>
#include <string>

namespace gestao::inventory {

struct CountSession {
    std::string month; // YYYY-MM.
    std::int64_t openedAt;
    std::optional<std::int64_t> closedAt;
    std::int64_t planned;
    std::int64_t counted;
    std::int64_t matching;
};

struct CountObservation {
    std::int64_t referenceBalance; // Thousandths before any adjustment.
    std::int64_t physicalBalance;
    std::int64_t stockVersion;
    std::int64_t recordedAt; // Unix seconds in UTC.
    std::string actor;
    std::int64_t revision;
};

struct CountProduct {
    std::string code;
    std::string name;
    std::string unit;
    int decimalPlaces;
    std::int64_t balance;
    std::int64_t stockVersion;
    std::optional<CountObservation> observation;
};

struct CountConfirmation {
    std::string month;
    std::string code;
    std::int64_t stockVersion;
    std::int64_t previousRevision; // Zero for a first count.
    std::int64_t physicalBalance;
    std::int64_t recordedAt;
    std::string actor;
};

enum class CountStatus {
    Saved, AlreadyRecorded, SessionClosed, ProductNotPlanned, StockChanged, CountChanged, InvalidQuantity
};

class PhysicalCounts {
public:
    virtual ~PhysicalCounts() = default;
    virtual CountSession openSession(const std::string& month, std::int64_t openedAt) = 0;
    virtual std::optional<CountSession> findSession(const std::string& month) const = 0;
    virtual std::optional<CountProduct> findProduct(const std::string& month, const std::string& code) const = 0;
    virtual std::optional<std::string> nextPending(const std::string& month) const = 0;
    virtual CountStatus confirm(const CountConfirmation& confirmation) = 0;
    virtual bool closeSession(const std::string& month, std::int64_t closedAt) = 0;
};

} // namespace gestao::inventory

#endif
