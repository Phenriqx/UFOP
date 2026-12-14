/**
 * @file export.hpp
 * @brief Shared-library symbol visibility control.
 * @details GI_SHARED enables DLL use on Windows, and GI_BUILD identifies
 * its build. Clients must use toolchains, architectures, and C++ ABIs
 * compatible with the library and keep it loaded while objects are in use.
 */
#ifndef STOCK_EXPORT_HPP
#define STOCK_EXPORT_HPP
/**
 * @def GI_API
 * @brief Exports symbols when building the DLL and imports them in Windows clients.
 * @details Expands to nothing in other configurations.
 */
#if defined(_WIN32) && defined(GI_SHARED)
#if defined(GI_BUILD)
#define GI_API __declspec(dllexport)
#else
#define GI_API __declspec(dllimport)
#endif
#else
#define GI_API
#endif
#endif
