#include "main_window.hpp"
#include "physical_count_dialog.hpp"
#include "quote_dialog.hpp"
#include "ui_main_window.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QLocale>
#include <QPainter>
#include <QPixmap>
#include <QProgressBar>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <exception>
#include <functional>
#include <initializer_list>
#include <limits>
#include <utility>

namespace gui {
namespace {
class SoftSeparatorDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        if (index.flags().testFlag(Qt::ItemIsSelectable)) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        painter->save();
        painter->setPen(option.palette.color(QPalette::Midlight));
        const int y = option.rect.center().y();
        painter->drawLine(option.rect.left() + 12, y, option.rect.right() - 12, y);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        if (!index.flags().testFlag(Qt::ItemIsSelectable)) {
            return QSize(0, 8);
        }

        return QStyledItemDelegate::sizeHint(option, index);
    }
};

QString movementTypeLabel(const StockMovement& movement) {
    switch (movement.type) {
        case MovementType::Receipt:
            return MainWindow::tr("Entrada");
        case MovementType::Adjustment:
            return MainWindow::tr("Ajuste");
        case MovementType::Withdrawal:
            if (movement.purpose == WithdrawalPurpose::ORDER) {
                return MainWindow::tr("Saída por pedido");
            }
            if (movement.purpose == WithdrawalPurpose::INTERNAL_USE) {
                return MainWindow::tr("Saída para uso interno");
            }
            return MainWindow::tr("Saída");
    }
    return {};
}

QString movementHistoryFeedback(QueryStatus status) {
    switch (status) {
        case QueryStatus::NOT_FOUND:
            return MainWindow::tr("Produto não cadastrado.");
        case QueryStatus::ACCESS_DENIED:
            return MainWindow::tr("O perfil atual não tem permissão para consultar o histórico.");
        case QueryStatus::FILTER_REQUIRED:
            return MainWindow::tr("Informe o código do produto.");
        case QueryStatus::INVALID_CODE:
        case QueryStatus::INVALID_FILTER:
            return MainWindow::tr("Código de produto inválido.");
        case QueryStatus::SUCCESS:
            return MainWindow::tr("Nenhuma movimentação registrada para este produto.");
    }
    return {};
}
} // namespace

MainWindow::MainWindow(StockFactory createStock, QWidget* parent, ProductRegistration registerProduct,
                       MovementHistory movementHistory, bool persistentMode,
                       MovementIndicators movementIndicators, ReadMovementPage readMovementPage,
                       gestao::quotes::QuoteRecords* quoteRecords,
                       gestao::inventory::PhysicalCounts* physicalCounts)
    : QMainWindow(parent), ui_(std::make_unique<Ui::MainWindow>()), createStock_(createStock),
      registerProduct_(registerProduct), movementHistory_(movementHistory),
      movementIndicators_(movementIndicators), readMovementPage_(readMovementPage) {
    ui_->setupUi(this);
    if (persistentMode) {
        ui_->resetButton->hide();
    }
    quoteDialog_ = std::make_unique<QuoteDialog>(stock_, tr("Loja de demonstração"), this, quoteRecords);
    connect(ui_->openQuotesButton, &QPushButton::clicked, this, [this] {
        quoteDialog_->show();
        quoteDialog_->raise();
        quoteDialog_->activateWindow();
    });

    const QPixmap logo(QStringLiteral(":/assets/gestao-mark.png"));
    ui_->brandIcon->setPixmap(logo.scaled(ui_->brandIcon->size(), Qt::KeepAspectRatio,
                                          Qt::SmoothTransformation));
    setWindowIcon(QIcon(logo));

    for (QComboBox* box : {ui_->actionBox, ui_->purposeBox, ui_->unitBox}) {
        QFrame* popup = qobject_cast<QFrame*>(box->view()->window());
        if (popup != nullptr) {
            // Evita a sombra nativa no popup do Windows.
            popup->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            popup->setFrameShape(QFrame::NoFrame);
        }
    }

    ui_->actionBox->addItem(tr("Consultar estoque"), static_cast<int>(Action::Query));
    ui_->actionBox->insertSeparator(1);
    ui_->actionBox->setItemDelegate(new SoftSeparatorDelegate(ui_->actionBox));
    ui_->actionBox->addItem(tr("Registrar entrada"), static_cast<int>(Action::Receipt));
    ui_->actionBox->addItem(tr("Registrar saída"), static_cast<int>(Action::Withdrawal));
    ui_->actionBox->addItem(tr("Ajustar inventário"), static_cast<int>(Action::Adjustment));
    if (registerProduct_) {
        ui_->actionBox->addItem(tr("Cadastrar produto"), static_cast<int>(Action::RegisterProduct));
    }
    ui_->purposeBox->addItem(tr("Pedido"), static_cast<int>(WithdrawalPurpose::ORDER));
    ui_->purposeBox->addItem(tr("Uso interno"), static_cast<int>(WithdrawalPurpose::INTERNAL_USE));
    ui_->unitBox->addItem(tr("saco"), QStringLiteral("saco"));
    ui_->unitBox->addItem(tr("unidade"), QStringLiteral("unidade"));
    ui_->unitBox->addItem(tr("kg"), QStringLiteral("kg"));

    QHeaderView* header = ui_->stockTable->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    ui_->stockTable->verticalHeader()->hide();
    ui_->stockTable->verticalHeader()->setDefaultSectionSize(42);

    connect(ui_->actionBox, &QComboBox::currentIndexChanged, this, &MainWindow::updateFields);
    connect(ui_->executeButton, &QPushButton::clicked, this, &MainWindow::executeAction);
    connect(ui_->resetButton, &QPushButton::clicked, this, &MainWindow::resetExample);
    for (QLineEdit* field : {ui_->codeEdit, ui_->nameEdit, ui_->quantityEdit, ui_->referenceEdit}) {
        connect(field, &QLineEdit::returnPressed, this, &MainWindow::executeAction);
    }
    connect(ui_->stockTable, &QTableWidget::cellActivated, this, &MainWindow::copySelectedCode);
    connect(this, &MainWindow::feedbackChanged, this, &MainWindow::showFeedback);
    ui_->movementToggle->setVisible(movementHistory_ || movementIndicators_);
    ui_->openMovementHistoryButton->setVisible(readMovementPage_ != nullptr);
    connect(ui_->openMovementHistoryButton, &QPushButton::clicked, this, &MainWindow::openMovementHistory);
    ui_->openPhysicalCounts->setVisible(physicalCounts != nullptr);
    if (physicalCounts) {
        connect(ui_->openPhysicalCounts, &QPushButton::clicked, this, [this, physicalCounts] {
            PhysicalCountDialog dialog(*physicalCounts, ui_->codeEdit->text().trimmed(), this);
            dialog.exec();
        });
    }
    ui_->movementPanel->hide();
    connect(ui_->movementToggle, &QToolButton::toggled, ui_->movementPanel, &QWidget::setVisible);
    connect(ui_->movementToggle, &QToolButton::toggled, this, [this](bool expanded) {
        if (expanded) {
            ui_->movementToggle->setArrowType(Qt::DownArrow);
        } else {
            ui_->movementToggle->setArrowType(Qt::RightArrow);
        }
    });
    resetExample();
}

MainWindow::~MainWindow() = default;

Action MainWindow::selectedAction() const // recupera a operacao associada ao item selecionado
{
    return static_cast<Action>(ui_->actionBox->currentData().toInt());
}

void MainWindow::updateFields() // mostra apenas os campos utilizados pela operacao escolhida
{
    const Action action = selectedAction();
    const bool query = action == Action::Query;
    const bool registration = action == Action::RegisterProduct;
    const bool adjustment = action == Action::Adjustment;
    const bool withdrawal = action == Action::Withdrawal;
    ui_->formLayout->setRowVisible(ui_->nameEdit, query || registration);
    ui_->formLayout->setRowVisible(ui_->quantityEdit, !query && !registration);
    ui_->formLayout->setRowVisible(ui_->referenceEdit, !query && !registration);
    ui_->formLayout->setRowVisible(ui_->purposeBox, withdrawal);
    ui_->formLayout->setRowVisible(ui_->unitBox, registration);
    ui_->roleLabel->setVisible(!registration);
    if (registration) {
        ui_->codeEdit->clear();
        ui_->nameLabel->setText(tr("Nome do produto"));
        ui_->nameEdit->setPlaceholderText(tr("Ex.: Cimento CP-II"));
    } else if (query) {
        ui_->nameLabel->setText(tr("Nome contém"));
        ui_->nameEdit->setPlaceholderText(tr("Ex.: cimento"));
    }
    if (adjustment) {
        ui_->quantityLabel->setText(tr("Contagem física"));
        ui_->referenceLabel->setText(tr("Justificativa"));
        ui_->referenceEdit->setPlaceholderText(tr("Explique a diferença encontrada"));
    } else {
        ui_->quantityLabel->setText(tr("Quantidade"));
        if (withdrawal) {
            ui_->referenceLabel->setText(tr("Referência da retirada"));
            ui_->referenceEdit->setPlaceholderText(tr("Ex.: pedido 123"));
        } else {
            ui_->referenceLabel->setText(tr("Referência fiscal"));
            ui_->referenceEdit->setPlaceholderText(tr("Ex.: NF 123"));
        }
    }

    if (query) {
        ui_->roleLabel->setText(tr("Perfil simulado: Leitor"));
    } else if (adjustment) {
        ui_->roleLabel->setText(tr("Perfil simulado: Gestor"));
    } else {
        ui_->roleLabel->setText(tr("Perfil simulado: Estoquista"));
    }

    ui_->executeButton->setText(ui_->actionBox->currentText());
    ui_->quantityEdit->clear();
    ui_->referenceEdit->clear();
    ui_->nameEdit->clear();
    ui_->purposeBox->setCurrentIndex(0);
    ui_->unitBox->setCurrentIndex(0);
    ui_->feedbackLabel->setProperty("state", "neutral");
    ui_->feedbackLabel->setText(tr("Preencha os campos para executar a operação."));
    ui_->feedbackLabel->style()->unpolish(ui_->feedbackLabel);
    ui_->feedbackLabel->style()->polish(ui_->feedbackLabel);
}

Input MainWindow::readInput() const // converte os campos Qt para os tipos utilizados pelo controlador
{
    Input input;
    input.action = selectedAction();
    input.code = ui_->codeEdit->text().toStdString();
    input.name = ui_->nameEdit->text().toStdString();
    input.quantity = ui_->quantityEdit->text().toStdString();
    input.reference = ui_->referenceEdit->text().toStdString();
    input.purpose = static_cast<WithdrawalPurpose>(ui_->purposeBox->currentData().toInt());
    input.unitOfMeasure = ui_->unitBox->currentData().toString().toStdString();
    return input;
}

void MainWindow::executeAction() // encaminha os dados ao controlador e sinaliza o resultado
{
    if (!stock_) {
        return;
    }

    try {
        InventoryController controller(*stock_, registerProduct_);
        const Input input = readInput();
        const Output output = controller.execute(input);
        if (input.action == Action::RegisterProduct && output.success) {
            ui_->actionBox->setCurrentIndex(ui_->actionBox->findData(static_cast<int>(Action::Query)));
            if (!output.positions.empty()) {
                ui_->codeEdit->setText(QString::fromStdString(output.positions.front().code));
            }
        }
        populate(output.positions);
        refreshMovements();
        emit feedbackChanged(output.success, QString::fromStdString(output.status),
                             QString::fromStdString(output.message));
    } catch (const std::exception&) {
        populate({});
        emit feedbackChanged(
            false, tr("FALHA_TECNICA"),
            tr("Não foi possível confirmar o resultado. Consulte o estoque antes de repetir."));
    }
}

void MainWindow::populate(
    const std::vector<StockPosition>& positions) // exibe somente os dados retornados pela API
{
    ui_->stockTable->setRowCount(static_cast<int>(positions.size()));
    int row = 0;
    for (const StockPosition& position : positions) {
        ui_->stockTable->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(position.code)));
        ui_->stockTable->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(position.name)));
        QTableWidgetItem* balance = new QTableWidgetItem(QString::number(position.recordedBalance, 'g', 13));
        balance->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        ui_->stockTable->setItem(row, 2, balance);
        ui_->stockTable->setItem(row, 3,
                                 new QTableWidgetItem(QString::fromStdString(position.unitOfMeasure)));
        ++row;
    }
    if (row == 1) {
        ui_->resultCount->setText(tr("1 produto exibido"));
    } else {
        ui_->resultCount->setText(tr("%1 produtos exibidos").arg(row));
    }

    const StockSummary summary = summarizePositions(positions);
    ui_->kpiDisplayedValue->setText(QString::number(static_cast<qulonglong>(summary.displayed)));
    ui_->kpiWithStockValue->setText(QString::number(static_cast<qulonglong>(summary.withStock)));
    ui_->kpiZeroBalanceValue->setText(QString::number(static_cast<qulonglong>(summary.zeroBalance)));
    ui_->kpiAvailabilityBar->setValue(static_cast<int>(summary.availabilityPercent + 0.5));
    if (summary.displayed == 0) {
        ui_->kpiAvailabilityValue->setText(tr("—"));
    } else {
        ui_->kpiAvailabilityValue->setText(QString::number(summary.availabilityPercent, 'f', 1) + "%");
    }

    if (positions.empty()) {
        ui_->tableHint->setText(tr("Nenhum saldo disponível para este resultado. Faça uma consulta."));
    } else {
        ui_->tableHint->setText(
            tr("Dê dois cliques ou pressione Enter em uma linha para copiar o código do produto."));
    }
}

void MainWindow::refreshMovements()
{
    if ((!movementHistory_ && !movementIndicators_) || !stock_) {
        return;
    }

    try {
        MovementSummary summary;
        if (movementIndicators_) {
            summary = movementIndicators_(*stock_);
        } else {
            summary = summarizeMovements(movementHistory_(*stock_));
        }
        ui_->movementReceiptsValue->setText(QString::number(static_cast<qulonglong>(summary.receipts)));
        ui_->movementWithdrawalsValue->setText(QString::number(static_cast<qulonglong>(summary.withdrawals)));
        ui_->movementAdjustmentsValue->setText(QString::number(static_cast<qulonglong>(summary.adjustments)));
        ui_->movementTotalValue->setText(QString::number(static_cast<qulonglong>(summary.total)));
    } catch (const std::exception&) {
        // A falha de leitura nao invalida uma movimentacao ja confirmada.
        for (QLabel* label : {ui_->movementReceiptsValue, ui_->movementWithdrawalsValue,
                              ui_->movementAdjustmentsValue, ui_->movementTotalValue}) {
            label->setText(tr("—"));
        }
    }
}

void MainWindow::populateMovementHistory(QTableWidget& table, const Collection<StockMovement>& movements,
                                         int rowCount) {
    table.setRowCount(rowCount);
    const QLocale locale;
    for (int row = 0; row < rowCount; ++row) {
        const StockMovement& movement = movements.at(row);
        QString reference = QString::fromStdString(movement.reference);
        if (movement.justification) {
            reference = tr("%1 · %2").arg(reference, QString::fromStdString(*movement.justification));
        }
        const QStringList cells{QString::fromStdString(movement.id),
                                QString::fromStdString(movement.utcTimestamp),
                                movementTypeLabel(movement), locale.toString(movement.difference, 'g', 13),
                                locale.toString(movement.previousBalance, 'g', 13),
                                locale.toString(movement.newBalance, 'g', 13),
                                QString::fromStdString(movement.actor), reference};
        for (int column = 0; column < cells.size(); ++column) {
            QTableWidgetItem* cell = new QTableWidgetItem(cells.at(column));
            if (column >= 3 && column <= 5) {
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            if (column == 7) {
                cell->setToolTip(QStringLiteral("<p>%1</p>").arg(reference.toHtmlEscaped()));
            }
            table.setItem(row, column, cell);
        }
    }
}

void MainWindow::openMovementHistory() {
    if (!readMovementPage_ || !stock_) {
        return;
    }

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("movementHistoryDialog"));
    dialog.setWindowTitle(tr("Histórico de movimentações"));
    dialog.resize(1040, 490);
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(18, 18, 18, 18);

    QHBoxLayout filters;
    QLabel codeLabel(tr("Código do &produto"), &dialog);
    QLineEdit code(ui_->codeEdit->text(), &dialog);
    code.setObjectName(QStringLiteral("movementHistoryCode"));
    codeLabel.setBuddy(&code);
    QPushButton search(tr("Consultar"), &dialog);
    search.setObjectName(QStringLiteral("movementHistorySearch"));
    search.setDefault(true);
    filters.addWidget(&codeLabel);
    filters.addWidget(&code, 1);
    filters.addWidget(&search);
    layout.addLayout(&filters);

    QLabel feedback(tr("Informe o código do produto."), &dialog);
    feedback.setObjectName(QStringLiteral("movementHistoryFeedback"));
    feedback.setTextFormat(Qt::PlainText);
    feedback.setWordWrap(true);
    layout.addWidget(&feedback);

    QTableWidget table(0, 8, &dialog);
    table.setObjectName(QStringLiteral("movementHistoryTable"));
    table.setAccessibleName(tr("Movimentações do produto"));
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setHorizontalHeaderLabels({tr("Movimento"), tr("Data/hora (UTC)"), tr("Tipo"), tr("Variação"),
                                     tr("Saldo anterior"), tr("Saldo final"), tr("Responsável"),
                                     tr("Referência / justificativa")});
    table.verticalHeader()->hide();
    QHeaderView* header = table.horizontalHeader();
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setSectionResizeMode(7, QHeaderView::Interactive);
    header->resizeSection(7, 240);
    header->setStretchLastSection(true);
    layout.addWidget(&table);

    QHBoxLayout actions;
    QPushButton previous(tr("Anterior"), &dialog);
    previous.setObjectName(QStringLiteral("movementHistoryPrevious"));
    QPushButton next(tr("Próxima"), &dialog);
    next.setObjectName(QStringLiteral("movementHistoryNext"));
    previous.setEnabled(false);
    next.setEnabled(false);
    previous.setAutoDefault(false);
    next.setAutoDefault(false);
    QDialogButtonBox close(QDialogButtonBox::Close, &dialog);
    close.button(QDialogButtonBox::Close)->setText(tr("Fechar"));
    close.button(QDialogButtonBox::Close)->setAutoDefault(false);
    actions.addWidget(&previous);
    actions.addWidget(&next);
    actions.addStretch();
    actions.addWidget(&close);
    layout.addLayout(&actions);
    connect(&close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    constexpr int pageSize = 20;
    QString appliedCode;
    int offset = 0;
    const std::function<void(int)> loadPage = [&](int requestedOffset) {
        table.setRowCount(0);
        previous.setEnabled(false);
        next.setEnabled(false);
        try {
            // One extra record reveals whether another page exists without counting the full history.
            const QueryResult<StockMovement> result = readMovementPage_(
                *stock_, appliedCode.toStdString(), "leitor", pageSize + 1, requestedOffset);
            if (result.status != QueryStatus::SUCCESS || result.items.size() == 0) {
                feedback.setText(movementHistoryFeedback(result.status));
                return;
            }

            const int rows = std::min(pageSize, static_cast<int>(result.items.size()));
            populateMovementHistory(table, result.items, rows);
            offset = requestedOffset;
            feedback.setText(tr("%1 · Página %2").arg(appliedCode).arg(offset / pageSize + 1));
            previous.setEnabled(offset > 0);
            next.setEnabled(result.items.size() > pageSize &&
                            offset <= std::numeric_limits<int>::max() - pageSize);
        } catch (const std::exception&) {
            table.setRowCount(0);
            feedback.setText(tr("Não foi possível consultar o histórico. Tente novamente."));
        }
    };
    const std::function<void()> searchProduct = [&] {
        appliedCode = code.text().trimmed();
        loadPage(0);
    };
    connect(&search, &QPushButton::clicked, &dialog, searchProduct);
    connect(&previous, &QPushButton::clicked, &dialog, [&] { loadPage(offset - pageSize); });
    connect(&next, &QPushButton::clicked, &dialog, [&] { loadPage(offset + pageSize); });
    if (!code.text().trimmed().isEmpty()) {
        searchProduct();
    }
    code.selectAll();
    code.setFocus();
    dialog.exec();
}

void MainWindow::showFeedback(bool success, const QString& status,
                              const QString& message) // apresenta o retorno sem alterar os dados do estoque
{
    if (success) {
        ui_->feedbackLabel->setProperty("state", "success");
    } else {
        ui_->feedbackLabel->setProperty("state", "error");
    }
    ui_->feedbackLabel->setText(status + QStringLiteral(" — ") + message);
    ui_->feedbackLabel->style()->unpolish(ui_->feedbackLabel);
    ui_->feedbackLabel->style()->polish(ui_->feedbackLabel);
}

void MainWindow::resetExample() // restaura apenas o cenario de demonstracao criado pela fabrica injetada
{
    try {
        StockServicePtr next;
        if (createStock_) {
            next = createStock_();
        }
        if (!next) {
            ui_->executeButton->setEnabled(static_cast<bool>(stock_));
            emit feedbackChanged(false, tr("FALHA_TECNICA"), tr("Serviço de estoque indisponível."));
            return;
        }
        stock_ = std::move(next);
        quoteDialog_->stockReset();
        refreshMovements();
        ui_->executeButton->setEnabled(true);
        ui_->actionBox->setCurrentIndex(ui_->actionBox->findData(static_cast<int>(Action::Query)));
        ui_->codeEdit->setText(QStringLiteral("cimento-cp2"));
        updateFields();
        executeAction();
    } catch (const std::exception&) {
        ui_->executeButton->setEnabled(static_cast<bool>(stock_));
        emit feedbackChanged(false, tr("FALHA_TECNICA"), tr("Não foi possível reiniciar a demonstração."));
    }
}

void MainWindow::copySelectedCode(int row, int) // copia o codigo da linha selecionada para o formulario
{
    const QTableWidgetItem* item = ui_->stockTable->item(row, 0);
    if (item != nullptr) {
        ui_->codeEdit->setText(item->text());
    }
}
} // namespace gui
