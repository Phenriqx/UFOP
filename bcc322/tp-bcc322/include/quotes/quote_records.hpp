#ifndef GI_QUOTE_RECORDS_HPP
#define GI_QUOTE_RECORDS_HPP

#include <cstdint>
#include <optional>

namespace gestao::quotes {

using QuoteTime = std::int64_t; // Unix seconds in UTC.

struct QuoteRecord {
    int number;
    QuoteTime requestedAt;
    int pdfVersion;
    std::optional<QuoteTime> issuedAt;
    std::optional<QuoteTime> sentAt;
};

struct QuoteTiming {
    std::int64_t sent;
    std::int64_t pending;
    std::optional<double> averageSeconds;
};

class QuoteRecords {
public:
    virtual ~QuoteRecords() = default;
    virtual int allocate(QuoteTime requestedAt) = 0;
    virtual std::optional<QuoteRecord> find(int number) const = 0;
    virtual bool recordIssue(int number, int previousVersion, QuoteTime issuedAt) = 0;
    // Returns the persisted first send, including when the same version is confirmed again.
    virtual std::optional<QuoteTime> recordFirstSend(int number, int version, QuoteTime sentAt,
                                                    QuoteTime now) = 0;
    // Requests are grouped in [from, until), as observed through the inclusive cutoff.
    virtual QuoteTiming summarize(QuoteTime from, QuoteTime until, QuoteTime cutoff) const = 0;
};

} // namespace gestao::quotes

#endif
