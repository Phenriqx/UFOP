#include "quote_dialog.hpp"
#include "ui_quote_dialog.h"

#include <QDialogButtonBox>
#include <QDateTimeEdit>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QTextDocument>
#include <QTime>
#include <QVBoxLayout>
#include <cmath>
#include <exception>
#include <functional>
#include <initializer_list>
#include <limits>

namespace gui {
namespace {
const QLocale BRAZILIAN_PORTUGUESE(QLocale::Portuguese, QLocale::Brazil);

QString formatMoney(Cents cents) {
    return QStringLiteral("R$ %1,%2")
        .arg(BRAZILIAN_PORTUGUESE.toString(static_cast<qlonglong>(cents / 100)),
             QString::number(cents % 100).rightJustified(2, QChar('0')));
}

QString formatQuantity(Thousandths quantity, const std::string& unit) {
    if (unit == "kg") {
        return BRAZILIAN_PORTUGUESE.toString(static_cast<double>(quantity) / 1000, 'f', 3);
    }

    return BRAZILIAN_PORTUGUESE.toString(static_cast<qlonglong>(quantity / 1000));
}

QStringList itemCells(const QuoteItem& item) {
    const std::string& unit = item.product.unitOfMeasure;
    return {QString::fromStdString(item.product.name), formatQuantity(item.quantity, unit),
            QString::fromStdString(unit), formatMoney(item.unitPrice), formatMoney(item.subtotal())};
}

QString availabilityText(QuoteAvailabilityStatus status) {
    switch (status) {
        case QuoteAvailabilityStatus::Available:
            return QuoteDialog::tr("Disponível");
        case QuoteAvailabilityStatus::Insufficient:
            return QuoteDialog::tr("Insuficiente");
        case QuoteAvailabilityStatus::ProductNotFound:
            return QuoteDialog::tr("Produto não encontrado");
        case QuoteAvailabilityStatus::AccessDenied:
            return QuoteDialog::tr("Consulta sem permissão");
        case QuoteAvailabilityStatus::InvalidQuantity:
            return QuoteDialog::tr("Quantidade inválida");
        case QuoteAvailabilityStatus::StockUnavailable:
            return QuoteDialog::tr("Saldo indisponível");
        case QuoteAvailabilityStatus::TechnicalFailure:
            return QuoteDialog::tr("Falha na consulta");
    }

    return {};
}

bool writeQuotePdf(const QString& path, const QString& store, const QString& customer,
                   const QuoteDraft& draft) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }

    const QString date = QDateTime::fromSecsSinceEpoch(*draft.issuedAt).toString("dd/MM/yyyy");
    QString html = QStringLiteral(
                       "<h1>%1</h1><h2>Orçamento %2 · Versão %3</h2><p>Emissão: %4<br>Cliente: %5</p>"
                       "<table width='100%' cellspacing='0' cellpadding='6' border='1'><thead><tr>"
                       "<th>Produto</th><th>Quantidade</th><th>Unidade</th><th>Preço unitário</th>"
                       "<th>Subtotal</th></tr></thead>")
                       .arg(store.toHtmlEscaped(), QString::number(draft.number),
                            QString::number(draft.pdfVersion), date,
                            customer.toHtmlEscaped());
    for (const QuoteItem& item : draft.items) {
        html += QStringLiteral("<tr>");
        for (const QString& value : itemCells(item)) {
            html += QStringLiteral("<td>") + value.toHtmlEscaped() + QStringLiteral("</td>");
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table><p><b>Total: %1</b></p>").arg(formatMoney(draft.total()));

    {
        QPdfWriter pdf(&file);
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setResolution(96);
        pdf.setPageMargins(QMarginsF(14, 14, 14, 14), QPageLayout::Millimeter);
        pdf.setTitle(QStringLiteral("Orçamento %1 · Versão %2").arg(draft.number).arg(draft.pdfVersion));
        QTextDocument document;
        document.setHtml(html);
        document.print(&pdf);
    }

    return file.pos() > 0 && file.commit();
}

QuoteTime currentMinute() {
    return QDateTime::currentSecsSinceEpoch() / 60 * 60;
}

void setQuantityUnit(QDoubleSpinBox& field, const std::string& unit) {
    if (unit == "kg") {
        field.setDecimals(3);
        field.setMinimum(0.001);
        field.setSingleStep(0.001);
    } else {
        field.setDecimals(0);
        field.setMinimum(1);
        field.setSingleStep(1);
    }
}
} // namespace

QuoteDialog::QuoteDialog(const StockServicePtr& stock, const QString& storeName, QWidget* parent,
                         QuoteRecords* records)
    : QDialog(parent), stock_(stock), storeName_(storeName), ui_(std::make_unique<Ui::QuoteDialog>()),
      controller_(records) {
    ui_->setupUi(this);
    for (QDoubleSpinBox* field : {ui_->quoteQuantity, ui_->quoteEditedQuantity}) {
        field->setButtonSymbols(QAbstractSpinBox::NoButtons);
        field->setLocale(BRAZILIAN_PORTUGUESE);
    }
    ui_->quoteQuantity->setMaximum(MAX_QUANTITY);
    ui_->quoteEditedQuantity->setMaximum(MAX_QUANTITY);
    const int dateWidth =
        ui_->quoteRequestedAt->fontMetrics().horizontalAdvance(QStringLiteral("00/00/0000 00:00"));
    ui_->quoteRequestedAt->setMinimumWidth(dateWidth + 56);
    ui_->quoteItems->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    ui_->quoteItems->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    ui_->quoteItems->verticalHeader()->hide();
    ui_->quoteCustomerBox->addItem(tr("Selecione um cliente"));

    connect(ui_->quoteSearchButton, &QPushButton::clicked, this, &QuoteDialog::searchProducts);
    connect(ui_->quoteSearch, &QLineEdit::returnPressed, this, &QuoteDialog::searchProducts);
    connect(ui_->quoteProducts, &QComboBox::currentIndexChanged, this, &QuoteDialog::syncProduct);
    connect(ui_->addQuoteItem, &QPushButton::clicked, this, [this] {
        addItem(std::llround(ui_->quoteQuantity->value() * 1000));
    });
    connect(ui_->calculateCovering, &QPushButton::clicked, this, &QuoteDialog::calculateCovering);
    connect(ui_->simulateQuoteStock, &QPushButton::clicked, this, &QuoteDialog::simulateStock);
    connect(ui_->registerQuoteCustomer, &QPushButton::clicked, this, &QuoteDialog::registerCustomer);
    connect(ui_->quoteItems, &QTableWidget::itemSelectionChanged, this, &QuoteDialog::syncSelectedItem);
    connect(ui_->closeQuoteDialog, &QPushButton::clicked, this, &QDialog::close);
    connect(ui_->issueQuotePdf, &QPushButton::clicked, this, &QuoteDialog::issuePdf);
    connect(ui_->recordQuoteSend, &QPushButton::clicked, this, &QuoteDialog::recordSend);
    ui_->openQuoteTracking->setVisible(controller_.tracksQuotes());
    connect(ui_->openQuoteTracking, &QPushButton::clicked, this, &QuoteDialog::openQuoteTracking);
    connect(ui_->quoteCustomerBox, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0) {
            controller_.selectCustomer(static_cast<std::size_t>(index));
            refreshState();
        }
    });
    connect(ui_->quoteRequestedAt, &QDateTimeEdit::dateTimeChanged, this, [this](const QDateTime& date) {
        controller_.setRequestedAt(date.toSecsSinceEpoch());
        refreshState();
    });
    connect(ui_->setQuoteSalePrice, &QPushButton::clicked, this, [this] {
        const int index = ui_->quoteProducts->currentIndex();
        if (index < 0) {
            showFeedback(tr("Selecione um produto do catálogo."), "error");
            return;
        }
        static const QRegularExpression priceFormat(QStringLiteral("\\A([0-9]{1,7})(?:[,.]([0-9]{1,2}))?\\z"));
        const QRegularExpressionMatch priceMatch = priceFormat.match(ui_->quoteSalePrice->text().trimmed());
        if (!priceMatch.hasMatch()) {
            showFeedback(tr("Informe um preço como 25,00, sem separador de milhares."), "error");
            return;
        }

        const Cents price = priceMatch.captured(1).toLongLong() * 100 +
                            priceMatch.captured(2).leftJustified(2, QChar('0')).toInt();
        if (!controller_.setSalePrice(products_[index].code, price)) {
            showFeedback(tr("Informe um preço de venda positivo."), "error");
            return;
        }
        showFeedback(tr("Preço de venda atualizado para novas inclusões."), "success");
    });
    connect(ui_->changeQuoteQuantity, &QPushButton::clicked, this, [this] {
        const int row = ui_->quoteItems->currentRow();
        const Thousandths quantity = std::llround(ui_->quoteEditedQuantity->value() * 1000);
        if (row >= 0 && controller_.changeQuantity(static_cast<std::size_t>(row), quantity)) {
            refreshItems();
            showFeedback(tr("Quantidade atualizada."), "success");
        } else {
            showFeedback(tr("A quantidade ou o valor do orçamento excede o limite."), "error");
        }
    });
    connect(ui_->removeQuoteItem, &QPushButton::clicked, this, [this] {
        const int row = ui_->quoteItems->currentRow();
        if (row >= 0) {
            controller_.removeItem(static_cast<std::size_t>(row));
            refreshItems();
            showFeedback(tr("Item removido."), "success");
        }
    });
    connect(ui_->saveQuoteDraft, &QPushButton::clicked, this, [this] {
        try {
            if (controller_.saveDraft()) {
                refreshSavedDrafts();
                refreshState();
                showFeedback(tr("Rascunho %1 salvo nesta sessão.").arg(controller_.draft().number), "success");
            } else {
                showFeedback(tr("Selecione um cliente e adicione pelo menos um item."), "error");
            }
        } catch (const std::exception&) {
            showFeedback(tr("Não foi possível salvar o rascunho. Tente novamente."), "error");
        }
    });
    connect(ui_->newQuoteDraft, &QPushButton::clicked, this, [this] {
        if (confirmDiscard()) {
            controller_.newDraft(currentMinute());
            refreshDraft();
            showFeedback(tr("Novo rascunho de orçamento."));
        }
    });
    connect(ui_->openSavedQuote, &QPushButton::clicked, this, [this] {
        const int number = ui_->savedQuotes->currentData().toInt();
        if (number > 0 && confirmDiscard() && controller_.openDraft(number)) {
            refreshDraft();
            showFeedback(tr("Orçamento %1 aberto.").arg(number));
        }
    });
    connect(ui_->savedQuotes, &QComboBox::currentIndexChanged, this, [this](int index) {
        ui_->openSavedQuote->setEnabled(index > 0);
    });

    controller_.newDraft(currentMinute());
    refreshDraft();
    syncProduct();
}

QuoteDialog::~QuoteDialog() = default;

void QuoteDialog::stockReset() {
    controller_.clearSalePrices();
    products_.clear();
    ui_->quoteProducts->clear();
    syncProduct();
    refreshState();
}

void QuoteDialog::searchProducts() {
    products_.clear();
    ui_->quoteProducts->clear();
    syncProduct();
    if (!stock_) {
        showFeedback(tr("Serviço de estoque indisponível."), "error");
        return;
    }

    try {
        const std::string term = ui_->quoteSearch->text().trimmed().toStdString();
        const QueryResult<StockPosition> result = controller_.searchProducts(*stock_, term);
        switch (result.status) {
            case QueryStatus::SUCCESS:
                products_.assign(result.items.begin(), result.items.end());
                break;
            case QueryStatus::NOT_FOUND:
                showFeedback(tr("Nenhum produto encontrado."), "error");
                return;
            case QueryStatus::FILTER_REQUIRED:
                showFeedback(tr("Informe o código ou o nome do produto."), "error");
                return;
            case QueryStatus::ACCESS_DENIED:
                showFeedback(tr("Perfil sem permissão para consultar o catálogo."), "error");
                return;
            default:
                showFeedback(tr("Informe um código ou nome válido para a busca."), "error");
                return;
        }
    } catch (const std::exception&) {
        showFeedback(tr("Não foi possível consultar o catálogo."), "error");
        return;
    }

    {
        const QSignalBlocker block(ui_->quoteProducts);
        for (const StockPosition& product : products_) {
            ui_->quoteProducts->addItem(tr("%1 · %2")
                                           .arg(QString::fromStdString(product.name),
                                                QString::fromStdString(product.code)));
        }
    }
    syncProduct();
    showFeedback(tr("Selecione um produto do catálogo."));
}

void QuoteDialog::syncProduct() {
    const int index = ui_->quoteProducts->currentIndex();
    const bool available = index >= 0 && !controller_.draft().sentAt;
    setProductControlsEnabled(available);
    if (available) {
        const StockPosition& product = products_[index];
        setQuantityUnit(*ui_->quoteQuantity, product.unitOfMeasure);
        ui_->quoteQuantity->setValue(1);
        const Cents price = controller_.salePrice(product.code);
        if (price > 0) {
            QLocale priceLocale = BRAZILIAN_PORTUGUESE;
            priceLocale.setNumberOptions(QLocale::OmitGroupSeparator);
            ui_->quoteSalePrice->setText(priceLocale.toString(static_cast<double>(price) / 100, 'f', 2));
            return;
        }
    }
    ui_->quoteSalePrice->clear();
}

void QuoteDialog::setProductControlsEnabled(bool enabled) {
    ui_->quoteSalePrice->setEnabled(enabled);
    ui_->setQuoteSalePrice->setEnabled(enabled);
    ui_->quoteQuantity->setEnabled(enabled);
    ui_->addQuoteItem->setEnabled(enabled);
    ui_->calculateCovering->setEnabled(
        enabled && products_[ui_->quoteProducts->currentIndex()].unitOfMeasure == "unidade");
}

void QuoteDialog::addItem(Thousandths quantity) {
    const int index = ui_->quoteProducts->currentIndex();
    if (index < 0) {
        return;
    }
    const StockPosition& product = products_[index];
    if (controller_.salePrice(product.code) == 0) {
        showFeedback(tr("O produto está sem preço de venda no cadastro."), "error");
        return;
    }
    if (!controller_.addItem(product, quantity)) {
        showFeedback(tr("A quantidade ou o valor do orçamento excede o limite."), "error");
        return;
    }
    refreshItems();
    showFeedback(tr("Item incluído no rascunho."), "success");
}

void QuoteDialog::calculateCovering() {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("coveringCalculator"));
    dialog.setWindowTitle(tr("Calcular caixas de revestimento"));
    QFormLayout form(&dialog);
    QLabel assumption(tr("Cada unidade do produto selecionado deve representar uma caixa."), &dialog);
    assumption.setWordWrap(true);
    form.addRow(&assumption);

    QDoubleSpinBox area(&dialog);
    area.setObjectName(QStringLiteral("coveringArea"));
    QDoubleSpinBox coverage(&dialog);
    coverage.setObjectName(QStringLiteral("coveringCoverage"));
    QDoubleSpinBox waste(&dialog);
    waste.setObjectName(QStringLiteral("coveringWaste"));
    for (QDoubleSpinBox* field : {&area, &coverage, &waste}) {
        field->setLocale(BRAZILIAN_PORTUGUESE);
        field->setButtonSymbols(QAbstractSpinBox::NoButtons);
    }
    for (QDoubleSpinBox* field : {&area, &coverage}) {
        field->setDecimals(3);
        field->setRange(0, MAX_QUANTITY);
    }
    waste.setRange(0, static_cast<double>(MAX_WASTE_HUNDREDTHS) / 100);
    form.addRow(tr("Área a revestir (m²)"), &area);
    form.addRow(tr("Rendimento por caixa (m²)"), &coverage);
    form.addRow(tr("Margem de perda (%)"), &waste);

    QLabel result(&dialog);
    result.setObjectName(QStringLiteral("coveringResult"));
    result.setWordWrap(true);
    form.addRow(&result);
    QDialogButtonBox buttons(QDialogButtonBox::Cancel, &dialog);
    QPushButton add(tr("Adicionar ao orçamento"), &buttons);
    add.setObjectName(QStringLiteral("addCalculatedCovering"));
    buttons.addButton(&add, QDialogButtonBox::AcceptRole);
    buttons.button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    form.addRow(&buttons);

    std::optional<std::int64_t> packages;
    const std::function<void()> updateResult = [&] {
        packages = coveringPackages(std::llround(area.value() * 1000), std::llround(coverage.value() * 1000),
                                    static_cast<int>(std::llround(waste.value() * 100)));
        add.setEnabled(packages.has_value());
        if (packages) {
            result.setText(tr("Caixas necessárias: %L1").arg(static_cast<qlonglong>(*packages)));
        } else if (area.value() == 0 || coverage.value() == 0) {
            result.setText(tr("Informe a área e o rendimento por caixa."));
        } else {
            result.setText(tr("A quantidade calculada excede o limite do orçamento."));
        }
    };
    for (QDoubleSpinBox* field : {&area, &coverage, &waste}) {
        connect(field, &QDoubleSpinBox::valueChanged, &dialog, updateResult);
    }
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updateResult();
    area.setFocus();

    if (dialog.exec() == QDialog::Accepted && packages) {
        addItem(*packages * 1000);
    }
}

void QuoteDialog::simulateStock() {
    const std::vector<QuoteItem>& items = controller_.draft().items;
    if (!stock_ || items.empty()) {
        return;
    }
    const std::vector<QuoteAvailability> availability = simulateQuoteAvailability(*stock_, items);

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("quoteAvailabilityDialog"));
    dialog.setWindowTitle(tr("Disponibilidade do orçamento"));
    dialog.resize(740, 350);
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(18, 18, 18, 18);

    QLabel summary(&dialog);
    summary.setObjectName(QStringLiteral("quoteAvailabilitySummary"));
    summary.setWordWrap(true);
    layout.addWidget(&summary);

    QLabel timing(tr("Consulta às %1 · Simulação sem reserva. O saldo pode mudar.")
                      .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))), &dialog);
    timing.setWordWrap(true);
    layout.addWidget(&timing);

    QTableWidget table(static_cast<int>(items.size()), 6, &dialog);
    table.setObjectName(QStringLiteral("quoteAvailabilityItems"));
    table.setAccessibleName(tr("Disponibilidade dos itens do orçamento"));
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setHorizontalHeaderLabels({tr("Produto"), tr("Unidade"), tr("Solicitado"), tr("Disponível"),
                                     tr("Saldo projetado"), tr("Situação")});
    table.verticalHeader()->hide();
    table.horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table.horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout.addWidget(&table);

    std::size_t availableItems = 0;
    for (int row = 0; row < table.rowCount(); ++row) {
        const QuoteItem& item = items[row];
        const QuoteAvailability& result = availability[row];
        const std::string& unit = item.product.unitOfMeasure;
        if (result.status == QuoteAvailabilityStatus::Available) {
            ++availableItems;
        }
        QString available = QStringLiteral("—");
        QString projected = QStringLiteral("—");
        if (result.available && result.projected) {
            available = formatQuantity(*result.available, unit);
            projected = formatQuantity(*result.projected, unit);
        }
        const QStringList cells{QString::fromStdString(item.product.name), QString::fromStdString(unit),
                                formatQuantity(item.quantity, unit), available, projected,
                                availabilityText(result.status)};
        for (int column = 0; column < cells.size(); ++column) {
            QTableWidgetItem* cell = new QTableWidgetItem(cells.at(column));
            if (column == 0) {
                cell->setToolTip(cells.at(column));
            }
            if (column >= 2 && column <= 4) {
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            table.setItem(row, column, cell);
        }
    }
    summary.setText(tr("Itens atendíveis: %1 de %2 · Sem atendimento confirmado: %3")
                        .arg(availableItems).arg(items.size()).arg(items.size() - availableItems));

    QDialogButtonBox actions(QDialogButtonBox::Close, &dialog);
    actions.button(QDialogButtonBox::Close)->setText(tr("Fechar"));
    layout.addWidget(&actions);
    connect(&actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    table.setFocus();
    dialog.exec();
}

void QuoteDialog::registerCustomer() {
    const QString name = ui_->quoteCustomerName->text().trimmed();
    if (name.isEmpty()) {
        showFeedback(tr("Informe o nome ou a razão social do cliente."), "error");
        return;
    }
    controller_.registerCustomer(name.toStdString());
    ui_->quoteCustomerBox->addItem(name);
    ui_->quoteCustomerBox->setCurrentIndex(static_cast<int>(controller_.draft().customer));
    ui_->quoteCustomerName->clear();
    showFeedback(tr("Cliente cadastrado e selecionado."), "success");
}

void QuoteDialog::refreshDraft() {
    const QSignalBlocker dateBlock(ui_->quoteRequestedAt);
    const QSignalBlocker customerBlock(ui_->quoteCustomerBox);
    ui_->quoteRequestedAt->setDateTime(QDateTime::fromSecsSinceEpoch(controller_.draft().requestedAt));
    ui_->quoteCustomerBox->setCurrentIndex(static_cast<int>(controller_.draft().customer));
    refreshItems();
    refreshSavedDrafts();
    refreshState();
}

void QuoteDialog::refreshItems() {
    const QuoteDraft& draft = controller_.draft();
    QTableWidget* table = ui_->quoteItems;
    const QSignalBlocker block(table);
    table->clearContents();
    table->clearSelection();
    table->setCurrentCell(-1, -1);
    table->setRowCount(static_cast<int>(draft.items.size()));
    int row = 0;
    for (const QuoteItem& item : draft.items) {
        const QStringList values = itemCells(item);
        for (int column = 0; column < table->columnCount(); ++column) {
            QTableWidgetItem* cell = new QTableWidgetItem(values[column]);
            if (column == 1 || column >= 3) {
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            table->setItem(row, column, cell);
        }
        ++row;
    }
    ui_->quoteTotal->setText(tr("Total · %1").arg(formatMoney(draft.total())));
    refreshState();
}

void QuoteDialog::refreshSavedDrafts() {
    ui_->savedQuotes->clear();
    ui_->savedQuotes->addItem(tr("Selecione um orçamento"));
    for (const std::pair<const int, QuoteDraft>& entry : controller_.savedDrafts()) {
        const QuoteDraft& draft = entry.second;
        const QString customer = QString::fromStdString(controller_.customerName(draft.customer));
        QString title = tr("%1 · %2").arg(draft.number).arg(customer);
        if (draft.sentAt) {
            title += tr(" · Enviado");
        }
        ui_->savedQuotes->addItem(title, draft.number);
    }
    const int current = ui_->savedQuotes->findData(controller_.draft().number);
    if (current >= 0) {
        ui_->savedQuotes->setCurrentIndex(current);
    }
}

void QuoteDialog::refreshState() {
    const QuoteDraft& draft = controller_.draft();
    ui_->simulateQuoteStock->setEnabled(stock_ && !draft.items.empty());
    const bool editable = !draft.sentAt.has_value();
    const bool productSelected = editable && ui_->quoteProducts->currentIndex() >= 0;
    const std::initializer_list<QWidget*> editors = {
        ui_->quoteRequestedAt, ui_->quoteCustomerBox, ui_->quoteCustomerName, ui_->registerQuoteCustomer,
        ui_->quoteSearch, ui_->quoteSearchButton, ui_->quoteProducts, ui_->saveQuoteDraft, ui_->issueQuotePdf};
    for (QWidget* editor : editors) {
        editor->setEnabled(editable);
    }
    ui_->quoteRequestedAt->setEnabled(editable && (!controller_.tracksQuotes() || draft.number == 0));
    setProductControlsEnabled(productSelected);
    const bool canSend = draft.issuedAt.has_value() && editable;
    ui_->recordQuoteSend->setEnabled(canSend);

    if (draft.sentAt) {
        const QString sentAt = QDateTime::fromSecsSinceEpoch(*draft.sentAt).toString("dd/MM/yyyy HH:mm");
        const QuoteTime minutes = (*draft.sentAt - draft.requestedAt) / 60;
        ui_->quoteStatus->setText(tr("Orçamento %1 · Versão %2 enviada em %3 · %4 min de atendimento")
                                     .arg(draft.number)
                                     .arg(draft.pdfVersion)
                                     .arg(sentAt)
                                     .arg(minutes));
    } else if (draft.issuedAt) {
        ui_->quoteStatus->setText(
            tr("Orçamento %1 · PDF versão %2 · Envio não registrado").arg(draft.number).arg(draft.pdfVersion));
    } else if (draft.number != 0) {
        ui_->quoteStatus->setText(
            tr("Orçamento %1 · Rascunho · PDF atual pendente").arg(draft.number));
    } else {
        ui_->quoteStatus->setText(tr("Novo rascunho"));
    }
    syncSelectedItem();
}

void QuoteDialog::syncSelectedItem() {
    const int row = ui_->quoteItems->currentRow();
    const bool selected = row >= 0 && !controller_.draft().sentAt;
    ui_->removeQuoteItem->setEnabled(selected);
    ui_->changeQuoteQuantity->setEnabled(selected);
    ui_->quoteEditedQuantity->setEnabled(selected);
    if (selected) {
        const QuoteItem& item = controller_.draft().items[row];
        setQuantityUnit(*ui_->quoteEditedQuantity, item.product.unitOfMeasure);
        ui_->quoteEditedQuantity->setValue(static_cast<double>(item.quantity) / 1000);
    }
}

void QuoteDialog::issuePdf() {
    try {
        if (!stock_) {
            showFeedback(tr("Serviço de estoque indisponível."), "error");
            return;
        }
        if (showIssueError(controller_.checkIssue(*stock_, currentMinute()))) {
            return;
        }
        QFileDialog dialog(this, tr("Salvar PDF do orçamento"), QString(), tr("PDF (*.pdf)"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(QStringLiteral("pdf"));
        const int number = controller_.currentQuoteNumber();
        if (number == 0) {
            dialog.selectFile(QStringLiteral("orcamento.pdf"));
        } else {
            dialog.selectFile(QStringLiteral("orcamento-%1-v%2.pdf").arg(number).arg(controller_.draft().pdfVersion + 1));
        }
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        const QString pdfPath = dialog.selectedFiles().front();
        const QuoteIssueCheck result = controller_.issue(
            *stock_, currentMinute(), [this, &pdfPath](const QuoteDraft& draft) {
                const QString customer = QString::fromStdString(controller_.customerName(draft.customer));
                return writeQuotePdf(pdfPath, storeName_, customer, draft);
            });
        if (showIssueError(result)) {
            refreshState();
            return;
        }
        refreshDraft();
        showFeedback(tr("PDF gerado. Registre o envio depois de encaminhá-lo ao cliente."), "success");
    } catch (const std::exception&) {
        showFeedback(tr("Não foi possível concluir a emissão do PDF."), "error");
    }
}

static std::optional<QuoteTime> promptSendTime(QWidget* parent, int number, int pdfVersion) {
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("quoteSendDialog"));
    dialog.setWindowTitle(QuoteDialog::tr("Registrar primeiro envio"));
    QVBoxLayout layout(&dialog);
    QLabel version(QuoteDialog::tr("Confira no PDF: orçamento %1, versão %2.").arg(number).arg(pdfVersion),
                   &dialog);
    QLabel label(QuoteDialog::tr("Data e hora em que o PDF foi enviado"), &dialog);
    QDateTimeEdit sentAt(QDateTime::fromSecsSinceEpoch(currentMinute()), &dialog);
    sentAt.setObjectName(QStringLiteral("quoteSentAt"));
    sentAt.setDisplayFormat(QStringLiteral("dd/MM/yyyy HH:mm"));
    sentAt.setCalendarPopup(true);
    label.setBuddy(&sentAt);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons.button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("confirmQuoteSend"));
    buttons.button(QDialogButtonBox::Ok)->setText(QuoteDialog::tr("Confirmar envio"));
    buttons.button(QDialogButtonBox::Cancel)->setText(QuoteDialog::tr("Cancelar"));
    layout.addWidget(&version);
    layout.addWidget(&label);
    layout.addWidget(&sentAt);
    layout.addWidget(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return sentAt.dateTime().toSecsSinceEpoch();
}

void QuoteDialog::recordSend() {
    const QuoteDraft& draft = controller_.draft();
    if (!draft.issuedAt || draft.sentAt) {
        return;
    }
    const std::optional<QuoteTime> sentAt = promptSendTime(this, draft.number, draft.pdfVersion);
    if (!sentAt) {
        return;
    }
    try {
        const QuoteTime now = currentMinute();
        if (*sentAt < *draft.issuedAt || *sentAt > now) {
            showFeedback(tr("Informe um horário entre a emissão do PDF e o momento atual."), "error");
            return;
        }
        if (!controller_.recordFirstSend(*sentAt, now)) {
            showFeedback(tr("A versão mudou. Consulte o orçamento em Envios e indicador."), "error");
            return;
        }
        refreshDraft();
        showFeedback(tr("Primeiro envio registrado. A versão enviada está bloqueada."), "success");
    } catch (const std::exception&) {
        showFeedback(tr("Não foi possível confirmar o registro do envio. Consulte o orçamento antes de repetir."),
                     "error");
    }
}

void QuoteDialog::openQuoteTracking() {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("quoteTrackingDialog"));
    dialog.setWindowTitle(tr("Envios e tempo de orçamento"));
    dialog.resize(550, 340);
    QVBoxLayout layout(&dialog);
    QFormLayout lookup;
    QSpinBox number(&dialog);
    number.setObjectName(QStringLiteral("trackedQuoteNumber"));
    number.setRange(1, std::numeric_limits<int>::max());
    if (controller_.draft().number > 0) {
        number.setValue(controller_.draft().number);
    }
    QPushButton search(tr("Consultar orçamento"), &dialog);
    search.setObjectName(QStringLiteral("findTrackedQuote"));
    QLabel details(&dialog);
    details.setObjectName(QStringLiteral("trackedQuoteDetails"));
    details.setWordWrap(true);
    QPushButton send(tr("Registrar primeiro envio"), &dialog);
    send.setObjectName(QStringLiteral("sendTrackedQuote"));
    send.setEnabled(false);
    lookup.addRow(tr("&Número"), &number);
    lookup.addRow(&search, &send);
    lookup.addRow(&details);
    layout.addLayout(&lookup);

    const QDate today = QDate::currentDate();
    QDateEdit from(QDate(today.year(), today.month(), 1), &dialog);
    QDateEdit through(today, &dialog);
    from.setObjectName(QStringLiteral("quotePeriodFrom"));
    through.setObjectName(QStringLiteral("quotePeriodThrough"));
    for (QDateEdit* date : {&from, &through}) {
        date->setDisplayFormat(QStringLiteral("dd/MM/yyyy"));
        date->setCalendarPopup(true);
    }
    QDateTimeEdit cutoff(QDateTime::fromSecsSinceEpoch(currentMinute()), &dialog);
    cutoff.setObjectName(QStringLiteral("quoteTimingCutoff"));
    cutoff.setDisplayFormat(QStringLiteral("dd/MM/yyyy HH:mm"));
    cutoff.setCalendarPopup(true);
    QPushButton calculate(tr("Apurar tempo médio"), &dialog);
    calculate.setObjectName(QStringLiteral("calculateQuoteTiming"));
    QLabel timing(&dialog);
    timing.setObjectName(QStringLiteral("quoteTimingResult"));
    timing.setWordWrap(true);
    QFormLayout report;
    report.addRow(tr("Solicitações &de"), &from);
    report.addRow(tr("Solicitações &até"), &through);
    report.addRow(tr("Data de &corte"), &cutoff);
    report.addRow(&calculate);
    report.addRow(&timing);
    layout.addLayout(&report);
    QDialogButtonBox close(QDialogButtonBox::Close, &dialog);
    close.button(QDialogButtonBox::Close)->setText(tr("Fechar"));
    layout.addWidget(&close);

    std::optional<QuoteRecord> record;
    const std::function<void()> find = [&] {
        record.reset();
        send.setEnabled(false);
        try {
            record = controller_.findTrackedQuote(number.value());
            if (!record) {
                details.setText(tr("Orçamento não encontrado."));
                return;
            }
            QString description = tr("Solicitado em %1").arg(
                QDateTime::fromSecsSinceEpoch(record->requestedAt).toString("dd/MM/yyyy HH:mm"));
            if (record->issuedAt) {
                description += tr(" · PDF versão %1").arg(record->pdfVersion);
            } else {
                description += tr(" · Sem emissão confirmada");
            }
            if (record->sentAt) {
                description += tr(" · Primeiro envio em %1").arg(
                    QDateTime::fromSecsSinceEpoch(*record->sentAt).toString("dd/MM/yyyy HH:mm"));
            }
            details.setText(description);
            send.setEnabled(record->issuedAt.has_value() && !record->sentAt.has_value());
        } catch (const std::exception&) {
            details.setText(tr("Não foi possível consultar o orçamento."));
        }
    };
    connect(&number, &QSpinBox::valueChanged, &dialog, [&] {
        record.reset();
        send.setEnabled(false);
        details.clear();
    });
    connect(&search, &QPushButton::clicked, &dialog, find);
    connect(&send, &QPushButton::clicked, &dialog, [&] {
        if (!record || !record->issuedAt) {
            return;
        }
        const std::optional<QuoteTime> sentAt = promptSendTime(&dialog, record->number, record->pdfVersion);
        if (!sentAt) {
            return;
        }
        const QuoteTime now = currentMinute();
        if (*sentAt < *record->issuedAt || *sentAt > now) {
            details.setText(tr("Informe um horário entre a emissão do PDF e o momento atual."));
            return;
        }
        try {
            if (!controller_.recordTrackedSend(*record, *sentAt, now)) {
                find();
                details.setText(tr("A versão mudou. Consulte novamente o orçamento antes de confirmar."));
                return;
            }
            find();
            refreshDraft();
        } catch (const std::exception&) {
            details.setText(tr("Não foi possível confirmar o registro do envio. Consulte antes de repetir."));
        }
    });
    connect(&calculate, &QPushButton::clicked, &dialog, [&] {
        if (from.date() > through.date() || cutoff.dateTime().toSecsSinceEpoch() > currentMinute()) {
            timing.setText(tr("Informe um período válido e uma data de corte até o momento atual."));
            return;
        }
        try {
            const QuoteTiming result = controller_.summarizeTiming(
                from.date().startOfDay().toSecsSinceEpoch(), through.date().addDays(1).startOfDay().toSecsSinceEpoch(),
                cutoff.dateTime().toSecsSinceEpoch());
            QString average = tr("indisponível");
            if (result.averageSeconds) {
                average = tr("%1 min").arg(BRAZILIAN_PORTUGUESE.toString(*result.averageSeconds / 60.0, 'f', 2));
            }
            timing.setText(tr("Média: %1 · Enviados: %2 · Pendentes: %3 · Corte: %4")
                               .arg(average).arg(result.sent).arg(result.pending)
                               .arg(cutoff.dateTime().toString("dd/MM/yyyy HH:mm")));
        } catch (const std::exception&) {
            timing.setText(tr("Não foi possível apurar o indicador. Tente novamente."));
        }
    });
    connect(&close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    find();
    dialog.exec();
}

bool QuoteDialog::showIssueError(const QuoteIssueCheck& check) {
    switch (check.status) {
        case QuoteIssueStatus::Ready:
            return false;
        case QuoteIssueStatus::Incomplete:
            if (controller_.draft().customer == 0) {
                if (ui_->quoteCustomerBox->count() == 1) {
                    showFeedback(tr("Informe o nome e clique em Cadastrar cliente para gerar o PDF."), "error");
                    ui_->quoteCustomerName->setFocus();
                } else {
                    showFeedback(tr("Selecione um cliente para gerar o PDF."), "error");
                    ui_->quoteCustomerBox->setFocus();
                }
            } else {
                showFeedback(tr("Adicione pelo menos um item para gerar o PDF."), "error");
                ui_->quoteSearch->setFocus();
            }
            break;
        case QuoteIssueStatus::AlreadySent:
            showFeedback(tr("A versão enviada está bloqueada."), "error");
            break;
        case QuoteIssueStatus::FutureRequest:
            showFeedback(tr("A data e a hora do pedido precisam ser iguais ou anteriores à emissão."), "error");
            break;
        case QuoteIssueStatus::StockUnavailable:
            showFeedback(tr("Não foi possível consultar o saldo de %1.")
                             .arg(QString::fromStdString(check.item->product.name)), "error");
            break;
        case QuoteIssueStatus::InsufficientStock: {
            const QuoteItem& item = *check.item;
            const std::string& unit = item.product.unitOfMeasure;
            showFeedback(tr("%1 · Solicitado: %2 %4 · Disponível: %3 %4.")
                             .arg(QString::fromStdString(item.product.name),
                                  formatQuantity(item.quantity, unit),
                                  formatQuantity(check.available, unit),
                                  QString::fromStdString(unit)),
                         "error");
            break;
        }
        case QuoteIssueStatus::WriteFailed:
            showFeedback(tr("Não foi possível gravar o PDF no local escolhido."), "error");
            break;
        case QuoteIssueStatus::VersionChanged:
            showFeedback(tr("A versão mudou. Consulte o orçamento em Envios e indicador."), "error");
            break;
        case QuoteIssueStatus::IssueNotConfirmed:
            showFeedback(tr("O PDF foi gravado, mas a emissão não foi confirmada. Consulte o orçamento antes de enviar."),
                         "error");
            break;
    }

    return true;
}

void QuoteDialog::showFeedback(const QString& message, const char* state) {
    ui_->quoteFeedback->setProperty("state", state);
    ui_->quoteFeedback->setText(message);
    ui_->quoteFeedback->style()->unpolish(ui_->quoteFeedback);
    ui_->quoteFeedback->style()->polish(ui_->quoteFeedback);
}

bool QuoteDialog::confirmDiscard() {
    return !controller_.dirty() ||
           QMessageBox::question(this, tr("Alterações no rascunho"),
                                 tr("Descartar as alterações que ainda não foram salvas?"),
                                 QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) ==
               QMessageBox::Discard;
}
} // namespace gui
