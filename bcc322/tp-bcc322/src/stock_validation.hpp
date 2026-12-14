#ifndef STOCK_VALIDATION_HPP
#define STOCK_VALIDATION_HPP

#include "estoque/types.hpp"

#include <cstdint>
#include <optional>
#include <string>

// Internal validation functions reused by API operations.
namespace detail {

inline constexpr std::int64_t MAX_THOUSANDTHS = 1000000000000LL;

std::optional<std::string> trim(const std::string& text);
bool isValidCode(const std::string& code) noexcept;
bool containsControlCharacter(const std::string& text);
std::string toLowercase(const std::string& text);
std::optional<std::int64_t> quantity(double value, int decimalPlaces);
double toUnits(std::int64_t toThousandths) noexcept;
bool hasValidMetadata(const Product& product) noexcept;
bool isValidUtcTimestamp(const std::string& text) noexcept;
std::string currentUtcTimestamp();

} // namespace detail

#endif
