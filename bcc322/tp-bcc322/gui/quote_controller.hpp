#ifndef GUI_QUOTE_CONTROLLER_HPP
#define GUI_QUOTE_CONTROLLER_HPP

#include "estoque/contracts.hpp"
#include "quotes/quote_records.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace gui {
using Cents = std::int64_t;
using Thousandths = std::int64_t;
using gestao::quotes::QuoteTime;
using gestao::quotes::QuoteRecord;
using gestao::quotes::QuoteRecords;
using gestao::quotes::QuoteTiming;

inline constexpr Cents MAX_SALE_PRICE = 999999999;

inline constexpr int MAX_WASTE_HUNDREDTHS = 10000;

// Areas in thousandths of a square metre and waste in hundredths of a percent.
std::optional<std::int64_t> coveringPackages(Thousandths area, Thousandths coverage, int wasteHundredths);

struct QuoteItem {
    StockPosition product;
    Thousandths quantity;
    Cents unitPrice;

    Cents subtotal() const;
};

enum class QuoteAvailabilityStatus {
    Available, Insufficient, ProductNotFound, AccessDenied, InvalidQuantity, StockUnavailable, TechnicalFailure
};

struct QuoteAvailability {
    QuoteAvailabilityStatus status;
    std::optional<Thousandths> available{};
    std::optional<Thousandths> projected{};
};

std::vector<QuoteAvailability> simulateQuoteAvailability(const StockService& stock,
                                                        const std::vector<QuoteItem>& items);

struct QuoteDraft {
    int number = 0;
    std::size_t customer = 0; // Identificador local de base 1. Zero representa ausência de cliente.
    QuoteTime requestedAt = 0;
    std::vector<QuoteItem> items;
    int pdfVersion = 0;
    std::optional<QuoteTime> issuedAt;
    std::optional<QuoteTime> sentAt;

    Cents total() const;
};

enum class QuoteIssueStatus {
    Ready, Incomplete, AlreadySent, FutureRequest, StockUnavailable, InsufficientStock, WriteFailed,
    VersionChanged, IssueNotConfirmed
};

struct QuoteIssueCheck {
    QuoteIssueStatus status;
    const QuoteItem* item = nullptr;
    Thousandths available = 0;
};

class QuoteController {
public:
    explicit QuoteController(QuoteRecords* records = nullptr);
    const QuoteDraft& draft() const;
    const std::string& customerName(std::size_t customer) const;
    const std::map<int, QuoteDraft>& savedDrafts() const;
    bool dirty() const;
    int currentQuoteNumber() const;
    void newDraft(QuoteTime requestedAt);
    bool openDraft(int number);
    bool saveDraft();
    void setRequestedAt(QuoteTime requestedAt);
    void selectCustomer(std::size_t customer);
    void registerCustomer(const std::string& name);
    QueryResult<StockPosition> searchProducts(const StockService& stock, const std::string& term) const;
    bool setSalePrice(const std::string& code, Cents price);
    Cents salePrice(const std::string& code) const;
    void clearSalePrices();
    bool addItem(const StockPosition& product, Thousandths quantity);
    bool changeQuantity(std::size_t row, Thousandths quantity);
    void removeItem(std::size_t row);
    QuoteIssueCheck checkIssue(const StockService& stock, QuoteTime issuedAt) const;
    QuoteIssueCheck issue(const StockService& stock, QuoteTime issuedAt,
                          const std::function<bool(const QuoteDraft&)>& writeDocument);
    bool recordFirstSend(QuoteTime sentAt, QuoteTime now);
    bool tracksQuotes() const;
    std::optional<QuoteRecord> findTrackedQuote(int number) const;
    std::optional<QuoteTime> recordTrackedSend(const QuoteRecord& record, QuoteTime sentAt, QuoteTime now);
    QuoteTiming summarizeTiming(QuoteTime from, QuoteTime until, QuoteTime cutoff) const;

private:
    void allocateNumber();
    void edited();

    QuoteRecords* records_;
    QuoteDraft draft_;
    std::vector<std::string> customers_;
    std::map<int, QuoteDraft> savedDrafts_;
    std::map<std::string, Cents> prices_;
    int nextNumber_ = 1;
    bool dirty_ = false;
};
} // namespace gui

#endif
