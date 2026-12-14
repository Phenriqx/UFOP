#ifndef GUI_MAIN_WINDOW_HPP
#define GUI_MAIN_WINDOW_HPP

#include "inventory_controller.hpp"
#include "estoque/stock_factory.hpp"
#include "quotes/quote_records.hpp"
#include "inventory/physical_counts.hpp"

#include <QMainWindow>
#include <memory>

class QTableWidget;

namespace Ui {
class MainWindow;
}

namespace gui {
class QuoteDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    using StockFactory = StockServicePtr (*)();
    using MovementIndicators = MovementSummary (*)(const StockService&);
    using ReadMovementPage = QueryResult<StockMovement> (*)(const StockService&, const std::string&,
                                                            const std::string&, int, int);
    explicit MainWindow(StockFactory createStock, QWidget* parent = nullptr,
                        ProductRegistration registerProduct = nullptr,
                        MovementHistory movementHistory = nullptr,
                        bool persistentMode = false,
                        MovementIndicators movementIndicators = nullptr,
                        ReadMovementPage readMovementPage = nullptr,
                        gestao::quotes::QuoteRecords* quoteRecords = nullptr,
                        gestao::inventory::PhysicalCounts* physicalCounts = nullptr);
    ~MainWindow() override;

signals:
    void feedbackChanged(bool success, const QString& status, const QString& message);

private slots:
    void updateFields();
    void executeAction();
    void resetExample();
    void copySelectedCode(int row, int column);
    void showFeedback(bool success, const QString& status, const QString& message);

private:
    Action selectedAction() const;
    Input readInput() const;
    void populate(const std::vector<StockPosition>& positions);
    void refreshMovements();
    void openMovementHistory();
    void populateMovementHistory(QTableWidget& table, const Collection<StockMovement>& movements,
                                 int rowCount);

    std::unique_ptr<Ui::MainWindow> ui_;
    StockFactory createStock_;
    ProductRegistration registerProduct_;
    MovementHistory movementHistory_;
    MovementIndicators movementIndicators_;
    ReadMovementPage readMovementPage_;
    StockServicePtr stock_;
    std::unique_ptr<QuoteDialog> quoteDialog_;
};
} // namespace gui

#endif
