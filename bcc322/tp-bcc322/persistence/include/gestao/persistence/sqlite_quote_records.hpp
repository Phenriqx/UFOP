#ifndef GI_SQLITE_QUOTE_RECORDS_HPP
#define GI_SQLITE_QUOTE_RECORDS_HPP

#include "sqlite_factory.hpp"
#include "quotes/quote_records.hpp"

namespace gestao::persistence {

GI_PERSISTENCE_API std::shared_ptr<quotes::QuoteRecords> createSqliteQuoteRecords(const SqliteConfig& config);

} // namespace gestao::persistence

#endif
