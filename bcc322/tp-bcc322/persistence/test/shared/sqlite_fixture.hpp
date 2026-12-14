/** Fixture do adaptador. Nenhuma dependência do driver: também serve ao consumidor DLL. */
#ifndef GI_PERSISTENCE_SQLITE_FIXTURE_HPP
#define GI_PERSISTENCE_SQLITE_FIXTURE_HPP
#include "test_support.hpp"
#include "gestao/persistence/sqlite_factory.hpp"
#include <chrono>
#include <filesystem>

namespace pt {
/** Cada teste possui recursos exclusivos; o cleanup só remove a pasta que criou. */
class TestDatabase {
public:
    TestDatabase() {
        namespace fs = std::filesystem;
        const std::chrono::high_resolution_clock::duration::rep stamp =
            std::chrono::high_resolution_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 100; ++attempt) {
            folder_ =
                fs::temp_directory_path() /
                fs::u8path(u8"gestao-persistência-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (fs::create_directory(folder_)) {
                return;
            }
        }
        throw std::runtime_error("Nao foi possivel criar diretorio temporario");
    }
    ~TestDatabase() {
        std::error_code error;
        std::filesystem::remove_all(folder_, error);
    }
    TestDatabase(const TestDatabase&) = delete;
    TestDatabase& operator=(const TestDatabase&) = delete;
    std::string path() const {
        return (folder_ / "stock.sqlite").u8string();
    }
    gp::FactoryHandle factory(int timeout = 50) const {
        return gp::createSqliteFactory({path(), timeout});
    }

private:
    std::filesystem::path folder_;
};
} // namespace pt
#endif
