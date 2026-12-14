/** @file sqlite_factory.hpp Entrada de composição; só este cabeçalho seleciona SQLite. */
#ifndef GI_SQLITE_FACTORY_HPP
#define GI_SQLITE_FACTORY_HPP
#include "contracts.hpp"

#if defined(_WIN32) && defined(GI_PERSISTENCE_SHARED)
#if defined(GI_PERSISTENCE_BUILD)
#define GI_PERSISTENCE_API __declspec(dllexport)
#else
#define GI_PERSISTENCE_API __declspec(dllimport)
#endif
#else
#define GI_PERSISTENCE_API
#endif

namespace gestao::persistence {
struct SqliteConfig {
    std::string path; ///< Caminho UTF-8 de arquivo; diretório pai deve existir.
    int busyTimeoutMs = 1000; ///< Espera limitada por outro escritor; zero não espera.
};
/** Cria/migra o banco atomicamente. Rejeita bancos com versão futura.
 * Não aceita :memory:, pois conexões independentes precisam compartilhar dados.
 * Requer ABI C++, arquitetura e runtime compatíveis entre DLL e consumidor.
 */
GI_PERSISTENCE_API FactoryHandle createSqliteFactory(const SqliteConfig& config);
} // namespace gestao::persistence
#endif
