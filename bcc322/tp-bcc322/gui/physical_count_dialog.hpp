#ifndef GUI_PHYSICAL_COUNT_DIALOG_HPP
#define GUI_PHYSICAL_COUNT_DIALOG_HPP

#include "inventory/physical_counts.hpp"

#include <QDialog>
#include <memory>

class QDoubleValidator;

namespace Ui {
class PhysicalCountDialog;
}

namespace gui {

class PhysicalCountDialog final : public QDialog {
    Q_OBJECT

public:
    PhysicalCountDialog(gestao::inventory::PhysicalCounts& counts, const QString& initialCode, QWidget* parent);
    ~PhysicalCountDialog() override;

private:
    std::string selectedMonth() const;
    void reloadSession();
    void openSession();
    void closeSession();
    void renderSession();
    void clearProduct();
    void lookupProduct();
    void lookupPending();
    void beginCount();
    void confirmCount();
    void renderProduct();

    gestao::inventory::PhysicalCounts& counts_;
    std::unique_ptr<Ui::PhysicalCountDialog> ui_;
    QDoubleValidator* quantityValidator_;
    std::optional<gestao::inventory::CountSession> session_;
    std::optional<gestao::inventory::CountProduct> product_;
};

} // namespace gui

#endif
