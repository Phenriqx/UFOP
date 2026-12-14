#ifndef GI_SQLITE_PHYSICAL_COUNTS_HPP
#define GI_SQLITE_PHYSICAL_COUNTS_HPP

#include "sqlite_factory.hpp"
#include "inventory/physical_counts.hpp"

namespace gestao::persistence {

GI_PERSISTENCE_API std::shared_ptr<inventory::PhysicalCounts> createSqlitePhysicalCounts(const SqliteConfig& config);

} // namespace gestao::persistence

#endif
