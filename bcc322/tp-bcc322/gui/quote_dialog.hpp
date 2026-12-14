#ifndef GUI_QUOTE_DIALOG_HPP
#define GUI_QUOTE_DIALOG_HPP

#include "estoque/stock_factory.hpp"
#include "quote_controller.hpp"

#include <QDialog>
#include <memory>

namespace Ui {
class QuoteDialog;
}

namespace gui {
class QuoteDialog : public QDialog {
    Q_OBJECT

public:
    explicit QuoteDialog(const StockServicePtr& stock, const QString& storeName, QWidget* parent,
                         QuoteRecords* records = nullptr);
    ~QuoteDialog() override;
    void stockReset();

private:
    void searchProducts();
    void syncProduct();
    void setProductControlsEnabled(bool enabled);
    void addItem(Thousandths quantity);
    void calculateCovering();
    void simulateStock();
    void registerCustomer();
    void refreshDraft();
    void refreshItems();
    void refreshSavedDrafts();
    void refreshState();
    void syncSelectedItem();
    void issuePdf();
    void recordSend();
    void openQuoteTracking();
    bool showIssueError(const QuoteIssueCheck& check);
    void showFeedback(const QString& message, const char* state = "neutral");
    bool confirmDiscard();

    const StockServicePtr& stock_;
    const QString storeName_;
    std::unique_ptr<Ui::QuoteDialog> ui_;
    QuoteController controller_;
    std::vector<StockPosition> products_;
};
} // namespace gui

#endif
