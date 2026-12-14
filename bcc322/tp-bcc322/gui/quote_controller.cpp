#include "quote_controller.hpp"

#include <cmath>
#include <exception>
#include <limits>
#include <utility>

namespace gui {
namespace {
bool validQuantity(const StockPosition& product, Thousandths quantity) {
    return quantity > 0 && quantity <= static_cast<Thousandths>(MAX_QUANTITY) * 1000 &&
           (product.unitOfMeasure == "kg" || quantity % 1000 == 0);
}

QuoteAvailability checkAvailability(const StockService& stock, const QuoteItem& item) {
    if (!validQuantity(item.product, item.quantity)) {
        return {QuoteAvailabilityStatus::InvalidQuantity};
    }
    const QueryResult<StockPosition> result = stock.query({item.product.code, ""}, "leitor");
    if (result.status == QueryStatus::NOT_FOUND) {
        return {QuoteAvailabilityStatus::ProductNotFound};
    }
    if (result.status == QueryStatus::ACCESS_DENIED) {
        return {QuoteAvailabilityStatus::AccessDenied};
    }
    if (result.status != QueryStatus::SUCCESS || result.items.size() != 1) {
        return {QuoteAvailabilityStatus::StockUnavailable};
    }

    const StockPosition& position = result.items.at(0);
    const double balance = position.recordedBalance;
    if (position.code != item.product.code || position.unitOfMeasure != item.product.unitOfMeasure ||
        !std::isfinite(balance) || balance < 0 || balance > MAX_QUANTITY) {
        return {QuoteAvailabilityStatus::StockUnavailable};
    }
    const Thousandths available = std::llround(balance * 1000);
    if (static_cast<double>(available) / 1000 != balance ||
        (position.unitOfMeasure != "kg" && available % 1000 != 0)) {
        return {QuoteAvailabilityStatus::StockUnavailable};
    }
    const Thousandths projected = available - item.quantity;
    if (projected < 0) {
        return {QuoteAvailabilityStatus::Insufficient, available, projected};
    }

    return {QuoteAvailabilityStatus::Available, available, projected};
}
} // namespace

std::vector<QuoteAvailability> simulateQuoteAvailability(const StockService& stock,
                                                        const std::vector<QuoteItem>& items) {
    std::vector<QuoteAvailability> availability;
    availability.reserve(items.size());
    for (const QuoteItem& item : items) {
        try {
            availability.push_back(checkAvailability(stock, item));
        } catch (const std::exception&) {
            availability.push_back({QuoteAvailabilityStatus::TechnicalFailure});
        }
    }

    return availability;
}

std::optional<std::int64_t> coveringPackages(Thousandths area, Thousandths coverage, int wasteHundredths) {
    const Thousandths maxArea = static_cast<Thousandths>(MAX_QUANTITY) * 1000;
    if (area <= 0 || area > maxArea || coverage <= 0 || coverage > maxArea || wasteHundredths < 0 ||
        wasteHundredths > MAX_WASTE_HUNDREDTHS) {
        return std::nullopt;
    }

    // Integer ceiling keeps exact multiples from being rounded up by floating-point error.
    constexpr std::int64_t percentScale = 10000;
    const std::int64_t required = area * (percentScale + wasteHundredths);
    const std::int64_t perPackage = coverage * percentScale;
    const std::int64_t packages = (required + perPackage - 1) / perPackage;
    if (packages > static_cast<std::int64_t>(MAX_QUANTITY)) {
        return std::nullopt;
    }

    return packages;
}

Cents QuoteItem::subtotal() const {
    // Divide a quantidade antes de multiplicar para manter o cálculo em inteiros.
    const Cents whole = quantity / 1000 * unitPrice;
    const Cents fraction = (quantity % 1000 * unitPrice + 500) / 1000;

    return whole + fraction;
}

Cents QuoteDraft::total() const {
    Cents total = 0;
    for (const QuoteItem& item : items) {
        total += item.subtotal();
    }

    return total;
}

QuoteController::QuoteController(QuoteRecords* records) : records_(records) {}

const QuoteDraft& QuoteController::draft() const {
    return draft_;
}

const std::string& QuoteController::customerName(std::size_t customer) const {
    return customers_.at(customer - 1);
}

const std::map<int, QuoteDraft>& QuoteController::savedDrafts() const {
    return savedDrafts_;
}

bool QuoteController::dirty() const {
    return dirty_;
}

int QuoteController::currentQuoteNumber() const {
    if (draft_.number != 0 || records_) {
        return draft_.number;
    }

    return nextNumber_;
}

void QuoteController::newDraft(QuoteTime requestedAt) {
    draft_ = {};
    draft_.requestedAt = requestedAt;
    dirty_ = false;
}

bool QuoteController::openDraft(int number) {
    const std::map<int, QuoteDraft>::const_iterator saved = savedDrafts_.find(number);
    if (saved == savedDrafts_.end()) {
        return false;
    }
    draft_ = saved->second;
    dirty_ = false;

    return true;
}

bool QuoteController::saveDraft() {
    if (draft_.sentAt || draft_.customer == 0 || draft_.items.empty()) {
        return false;
    }
    allocateNumber();
    savedDrafts_.insert_or_assign(draft_.number, draft_);
    dirty_ = false;

    return true;
}

void QuoteController::allocateNumber() {
    if (draft_.number != 0) {
        return;
    }
    if (records_) {
        draft_.number = records_->allocate(draft_.requestedAt);
    } else {
        draft_.number = nextNumber_++;
    }
}

void QuoteController::setRequestedAt(QuoteTime requestedAt) {
    if (!draft_.sentAt && (!records_ || draft_.number == 0) && draft_.requestedAt != requestedAt) {
        draft_.requestedAt = requestedAt;
        edited();
    }
}

void QuoteController::selectCustomer(std::size_t customer) {
    if (!draft_.sentAt && customer <= customers_.size() && draft_.customer != customer) {
        draft_.customer = customer;
        edited();
    }
}

void QuoteController::registerCustomer(const std::string& name) {
    if (!draft_.sentAt && !name.empty()) {
        customers_.push_back(name);
        selectCustomer(customers_.size());
    }
}

QueryResult<StockPosition> QuoteController::searchProducts(const StockService& stock,
                                                          const std::string& term) const {
    if (term.empty()) {
        return {QueryStatus::FILTER_REQUIRED, {}};
    }
    const QueryResult<StockPosition> result = stock.query({term, ""}, "leitor");
    if (result.status == QueryStatus::NOT_FOUND || result.status == QueryStatus::INVALID_CODE) {
        return stock.query({"", term}, "leitor");
    }

    return result;
}

bool QuoteController::setSalePrice(const std::string& code, Cents price) {
    if (price <= 0 || price > MAX_SALE_PRICE) {
        return false;
    }
    prices_.insert_or_assign(code, price);

    return true;
}

Cents QuoteController::salePrice(const std::string& code) const {
    const std::map<std::string, Cents>::const_iterator price = prices_.find(code);
    if (price == prices_.end()) {
        return 0;
    }

    return price->second;
}

void QuoteController::clearSalePrices() {
    prices_.clear();
}

bool QuoteController::addItem(const StockPosition& product, Thousandths quantity) {
    if (draft_.sentAt || !validQuantity(product, quantity)) {
        return false;
    }
    for (std::size_t row = 0; row < draft_.items.size(); ++row) {
        const QuoteItem& item = draft_.items[row];
        if (item.product.code == product.code) {
            return changeQuantity(row, item.quantity + quantity);
        }
    }

    const QuoteItem item{product, quantity, salePrice(product.code)};
    if (item.unitPrice == 0 || item.subtotal() > std::numeric_limits<Cents>::max() - draft_.total()) {
        return false;
    }
    draft_.items.push_back(item);
    edited();

    return true;
}

bool QuoteController::changeQuantity(std::size_t row, Thousandths quantity) {
    if (draft_.sentAt || row >= draft_.items.size() || !validQuantity(draft_.items[row].product, quantity)) {
        return false;
    }
    QuoteItem& item = draft_.items[row];
    const QuoteItem updated{item.product, quantity, item.unitPrice};
    const Cents otherItems = draft_.total() - item.subtotal();
    if (updated.subtotal() > std::numeric_limits<Cents>::max() - otherItems) {
        return false;
    }
    if (item.quantity != quantity) {
        item.quantity = quantity;
        edited();
    }

    return true;
}

void QuoteController::removeItem(std::size_t row) {
    if (!draft_.sentAt && row < draft_.items.size()) {
        draft_.items.erase(draft_.items.begin() + static_cast<std::ptrdiff_t>(row));
        edited();
    }
}

QuoteIssueCheck QuoteController::checkIssue(const StockService& stock, QuoteTime issuedAt) const {
    if (draft_.sentAt) {
        return {QuoteIssueStatus::AlreadySent};
    }
    if (records_ && draft_.number != 0) {
        const std::optional<QuoteRecord> current = records_->find(draft_.number);
        if (current && current->sentAt) {
            return {QuoteIssueStatus::AlreadySent};
        }
        if (!current || current->pdfVersion != draft_.pdfVersion) {
            return {QuoteIssueStatus::VersionChanged};
        }
    }
    if (draft_.customer == 0 || draft_.items.empty()) {
        return {QuoteIssueStatus::Incomplete};
    }
    if (draft_.requestedAt > issuedAt) {
        return {QuoteIssueStatus::FutureRequest};
    }
    for (const QuoteItem& item : draft_.items) {
        const QuoteAvailability status = checkAvailability(stock, item);
        if (status.status == QuoteAvailabilityStatus::Insufficient) {
            return {QuoteIssueStatus::InsufficientStock, &item, *status.available};
        }
        if (status.status != QuoteAvailabilityStatus::Available) {
            return {QuoteIssueStatus::StockUnavailable, &item};
        }
    }

    return {QuoteIssueStatus::Ready};
}

QuoteIssueCheck QuoteController::issue(const StockService& stock, QuoteTime issuedAt,
                                     const std::function<bool(const QuoteDraft&)>& writeDocument) {
    const QuoteIssueCheck check = checkIssue(stock, issuedAt);
    if (check.status != QuoteIssueStatus::Ready) {
        return check;
    }
    if (records_) {
        allocateNumber();
    }
    QuoteDraft issued = draft_;
    issued.number = currentQuoteNumber();
    ++issued.pdfVersion;
    issued.issuedAt = issuedAt;
    if (!writeDocument(issued)) {
        return {QuoteIssueStatus::WriteFailed};
    }
    if (records_) {
        try {
            if (!records_->recordIssue(issued.number, draft_.pdfVersion, issuedAt)) {
                return {QuoteIssueStatus::IssueNotConfirmed};
            }
        } catch (const std::exception&) {
            return {QuoteIssueStatus::IssueNotConfirmed};
        }
    }
    savedDrafts_.insert_or_assign(issued.number, issued);
    if (draft_.number == 0) {
        ++nextNumber_;
    }
    draft_ = std::move(issued);
    dirty_ = false;

    return {QuoteIssueStatus::Ready};
}

bool QuoteController::recordFirstSend(QuoteTime sentAt, QuoteTime now) {
    if (draft_.sentAt || !draft_.issuedAt || sentAt < *draft_.issuedAt || sentAt > now) {
        return false;
    }
    if (records_) {
        return recordTrackedSend({draft_.number, draft_.requestedAt, draft_.pdfVersion,
                                  draft_.issuedAt, draft_.sentAt}, sentAt, now).has_value();
    }
    savedDrafts_.at(draft_.number).sentAt = sentAt;
    draft_.sentAt = sentAt;

    return true;
}

bool QuoteController::tracksQuotes() const {
    return records_ != nullptr;
}

std::optional<QuoteRecord> QuoteController::findTrackedQuote(int number) const {
    if (!records_) {
        return std::nullopt;
    }
    return records_->find(number);
}

std::optional<QuoteTime> QuoteController::recordTrackedSend(const QuoteRecord& record,
                                                          QuoteTime sentAt, QuoteTime now) {
    if (!records_) {
        return std::nullopt;
    }
    const std::optional<QuoteTime> firstSend =
        records_->recordFirstSend(record.number, record.pdfVersion, sentAt, now);
    if (!firstSend) {
        return std::nullopt;
    }

    const std::map<int, QuoteDraft>::iterator saved = savedDrafts_.find(record.number);
    if (saved != savedDrafts_.end()) {
        saved->second.issuedAt = record.issuedAt;
        saved->second.sentAt = firstSend;
        saved->second.pdfVersion = record.pdfVersion;
    }
    if (draft_.number == record.number) {
        draft_.issuedAt = record.issuedAt;
        draft_.sentAt = firstSend;
        draft_.pdfVersion = record.pdfVersion;
        dirty_ = false;
    }
    return firstSend;
}

QuoteTiming QuoteController::summarizeTiming(QuoteTime from, QuoteTime until, QuoteTime cutoff) const {
    if (!records_) {
        return {0, 0, std::nullopt};
    }
    return records_->summarize(from, until, cutoff);
}

void QuoteController::edited() {
    draft_.issuedAt.reset();
    dirty_ = true;
}
} // namespace gui
