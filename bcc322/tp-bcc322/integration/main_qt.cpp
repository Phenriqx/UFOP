#include "persistent_stock_service.hpp"
#include "gestao/persistence/sqlite_quote_records.hpp"
#include "gestao/persistence/sqlite_physical_counts.hpp"
#include "stock_indicators.hpp"
#include "main_window.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QStandardPaths>

#include <stdexcept>
#include <string>

namespace {

std::string databasePath;

bool demoPermission(const std::string& actor, StockAction action) {
    if (action == StockAction::Query) {
        return actor == "leitor";
    }
    if (action == StockAction::Adjustment) {
        return actor == "gestor";
    }
    return actor == "estoquista";
}

StockServicePtr createStock() {
    return gestao::integration::createPersistentStockService({databasePath}, demoPermission);
}

void registerProduct(StockService& stock, const Product& product) {
    dynamic_cast<gestao::integration::PersistentStockService&>(stock).registerProduct(product);
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("GestaoInteligente"));
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(gui::theme::styleSheet());

    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        QMessageBox::critical(nullptr, QObject::tr("Falha de armazenamento"),
                              QObject::tr("Não foi possível criar a pasta de dados."));
        return 1;
    }
    databasePath = (directory + QStringLiteral("/estoque.sqlite")).toUtf8().toStdString();

    std::shared_ptr<gestao::quotes::QuoteRecords> quotes;
    std::shared_ptr<gestao::inventory::PhysicalCounts> counts;
    try {
        quotes = gestao::persistence::createSqliteQuoteRecords({databasePath});
        counts = gestao::persistence::createSqlitePhysicalCounts({databasePath});
    } catch (const std::exception&) {
        QMessageBox::critical(nullptr, QObject::tr("Falha de armazenamento"),
                              QObject::tr("Não foi possível abrir os registros de orçamento e contagem."));
        return 1;
    }
    gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true,
                           gestao::integration::persistentMovementIndicators,
                           gestao::integration::readPersistentHistory, quotes.get(), counts.get());
    window.show();

    return app.exec();
}
