#include "stock_validation.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <limits>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cwctype>
#include <locale.h>
#endif

namespace detail {
namespace {

std::u32string decode(const std::string& text) {
    std::u32string characters;
    characters.reserve(text.size());

    for (std::size_t i = 0; i < text.size();) {
        const unsigned char firstByte = static_cast<unsigned char>(text[i]);
        std::size_t size = 0;
        char32_t code = 0;
        char32_t minimum = 0;

        if (firstByte <= 0x7f) {
            size = 1;
            code = firstByte;
        } else if (firstByte >= 0xc2 && firstByte <= 0xdf) {
            size = 2;
            code = firstByte & 0x1f;
            minimum = 0x80;
        } else if (firstByte >= 0xe0 && firstByte <= 0xef) {
            size = 3;
            code = firstByte & 0x0f;
            minimum = 0x800;
        } else if (firstByte >= 0xf0 && firstByte <= 0xf4) {
            size = 4;
            code = firstByte & 0x07;
            minimum = 0x10000;
        } else {
            throw std::range_error("UTF-8 invalido");
        }

        if (text.size() - i < size) {
            throw std::range_error("UTF-8 invalido");
        }
        for (std::size_t j = 1; j < size; ++j) {
            const unsigned char byte = static_cast<unsigned char>(text[i + j]);
            if ((byte & 0xc0) != 0x80) {
                throw std::range_error("UTF-8 invalido");
            }
            code = (code << 6) | (byte & 0x3f);
        }

        // Rejects overlong encodings and invalid Unicode code points.
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
            throw std::range_error("UTF-8 invalido");
        }
        characters.push_back(code);
        i += size;
    }
    return characters;
}

std::string encode(const std::u32string& characters) {
    std::string text;
    for (char32_t code : characters) {
        if (code <= 0x7f) {
            text.push_back(static_cast<char>(code));
        } else if (code <= 0x7ff) {
            text.push_back(static_cast<char>(0xc0 | (code >> 6)));
            text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else if (code >= 0xd800 && code <= 0xdfff) {
            throw std::range_error("Unicode invalido");
        } else if (code <= 0xffff) {
            text.push_back(static_cast<char>(0xe0 | (code >> 12)));
            text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else if (code <= 0x10ffff) {
            text.push_back(static_cast<char>(0xf0 | (code >> 18)));
            text.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
            text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else {
            throw std::range_error("Unicode invalido");
        }
    }
    return text;
}

bool isWhitespace(char32_t c) noexcept {
    return (c >= 9 && c <= 13) || c == 32 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f ||
           c == 0x3000;
}

int readDecimalField(const std::string& text, std::size_t position, std::size_t length) noexcept {
    int value = 0;
    for (std::size_t i = 0; i < length; ++i) {
        value = value * 10 + (text[position + i] - '0');
    }
    return value;
}

} // namespace

std::optional<std::string> trim(const std::string& text) {
    try {
        const std::u32string characters = decode(text);
        const std::u32string::const_iterator first =
            std::find_if_not(characters.begin(), characters.end(), isWhitespace);
        if (first == characters.end()) {
            return std::string{};
        }

        const std::u32string::const_iterator last =
            std::find_if_not(characters.rbegin(), characters.rend(), isWhitespace).base();

        return encode({first, last});
    } catch (const std::range_error&) {
        return std::nullopt;
    }
}

bool isValidCode(const std::string& code) noexcept {
    if (code.empty() || code.back() == '-') {
        return false;
    }

    bool previousWasHyphen = true;
    for (unsigned char c : code) {
        if (c == '-') {
            if (previousWasHyphen) {
                return false;
            }

            previousWasHyphen = true;
        } else {
            const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
            const bool digit = c >= '0' && c <= '9';
            if (!letter && !digit) {
                return false;
            }

            previousWasHyphen = false;
        }
    }

    return true;
}

bool containsControlCharacter(const std::string& text) {
    const std::u32string characters = decode(text);
    return std::any_of(characters.begin(), characters.end(), [](char32_t c) {
        return c < 0x20 || (c >= 0x7f && c <= 0x9f);
    });
}

std::string toLowercase(const std::string& text) {
#ifdef _WIN32
    // Uses Windows Unicode conversion without changing the global locale.
    if (text.empty()) {
        return {};
    }
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::length_error("Texto Unicode muito longo");
    }

    const int inputSize = static_cast<int>(text.size());
    const int wideSize =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), inputSize, nullptr, 0);
    if (!wideSize) {
        throw std::range_error("UTF-8 invalido");
    }

    std::wstring wide(static_cast<std::size_t>(wideSize), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), inputSize, wide.data(), wideSize)) {
        throw std::range_error("UTF-8 invalido");
    }

    const int normalizedSize =
        LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, wide.data(), wideSize, nullptr, 0);
    if (!normalizedSize) {
        throw std::runtime_error("Falha na comparacao Unicode");
    }

    std::wstring normalized(static_cast<std::size_t>(normalizedSize), L'\0');
    if (!LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, wide.data(), wideSize, normalized.data(),
                      normalizedSize)) {
        throw std::runtime_error("Falha na comparacao Unicode");
    }

    const int utf8Size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, normalized.data(), normalizedSize,
                                             nullptr, 0, nullptr, nullptr);
    if (!utf8Size) {
        throw std::runtime_error("Falha na comparacao Unicode");
    }

    std::string result(static_cast<std::size_t>(utf8Size), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, normalized.data(), normalizedSize, result.data(),
                             utf8Size, nullptr, nullptr)) {
        throw std::runtime_error("Falha na comparacao Unicode");
    }
    return result;
#else
    // Uses a fixed UTF-8 locale without changing the process locale.
    struct LocaleUtf8 {
        locale_t value = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);

        LocaleUtf8() {
            if (!value) {
                value = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", nullptr);
            }
            if (!value) {
                throw std::runtime_error("Locale Unicode indisponivel");
            }
        }

        ~LocaleUtf8() {
            freelocale(value);
        }
    };

    static const LocaleUtf8 locale;
    std::u32string characters = decode(text);
    for (char32_t& c : characters) {
        c = static_cast<char32_t>(towlower_l(c, locale.value));
    }
    return encode(characters);
#endif
}

std::optional<std::int64_t> quantity(double value, int decimalPlaces) {
    if (decimalPlaces < 0 || decimalPlaces > 3) {
        return std::nullopt;
    }

    if (!std::isfinite(value) || value < 0 || value > MAX_QUANTITY) {
        return std::nullopt;
    }

    constexpr int powersOfTen[] = {1, 10, 100, 1000};
    const int factor = powersOfTen[decimalPlaces];
    const long double scaled = static_cast<long double>(value) * factor;
    const long double integer = std::round(scaled);

    // Converts back to reject rounded fractions exceeding the allowed precision.
    if (static_cast<double>(integer) / factor != value) {
        return std::nullopt;
    }

    const std::int64_t toThousandths = static_cast<std::int64_t>(integer) * (1000 / factor);
    if (toThousandths > MAX_THOUSANDTHS) {
        return std::nullopt;
    }

    return toThousandths;
}

double toUnits(std::int64_t toThousandths) noexcept {
    return static_cast<double>(toThousandths) / 1000.0;
}

bool hasValidMetadata(const Product& product) noexcept {
    return ((product.unitOfMeasure == "saco" || product.unitOfMeasure == "unidade") &&
            product.decimalPlaces == 0) ||
           (product.unitOfMeasure == "kg" && product.decimalPlaces == 3);
}

bool isValidUtcTimestamp(const std::string& text) noexcept {
    if (text.size() != 20 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' ||
        text[16] != ':' || text[19] != 'Z') {
        return false;
    }

    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16 || i == 19) {
            continue;
        }
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
    }

    const int year = readDecimalField(text, 0, 4);
    const int month = readDecimalField(text, 5, 2);
    const int day = readDecimalField(text, 8, 2);
    const int hour = readDecimalField(text, 11, 2);
    const int minute = readDecimalField(text, 14, 2);
    const int second = readDecimalField(text, 17, 2);
    if (year == 0 || month < 1 || month > 12 || hour > 23 || minute > 59 || second > 59) {
        return false;
    }

    constexpr int daysInMonth[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leapYear = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    int days = daysInMonth[month - 1];
    if (month == 2 && leapYear) {
        ++days;
    }
    return day >= 1 && day <= days;
}

std::string currentUtcTimestamp() {
    const std::time_t instant = std::time(nullptr);
    std::tm data{};
#ifdef _WIN32
    if (gmtime_s(&data, &instant) != 0) {
        throw std::runtime_error("Falha no relogio UTC");
    }
#else
    if (!gmtime_r(&instant, &data)) {
        throw std::runtime_error("Falha no relogio UTC");
    }
#endif

    char text[32];
    if (!std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &data)) {
        throw std::runtime_error("Falha no relogio UTC");
    }
    return text;
}

} // namespace detail
