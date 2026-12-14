#include "physical_count_dialog.hpp"
#include "estoque/types.hpp"
#include "ui_physical_count_dialog.h"

#include <QDateTime>
#include <QDoubleValidator>
#include <QLocale>
#include <QMessageBox>

#include <cmath>
#include <exception>

namespace gui {
using gestao::inventory::CountConfirmation;
using gestao::inventory::CountObservation;
using gestao::inventory::CountProduct;
using gestao::inventory::CountStatus;
using gestao::inventory::PhysicalCounts;

namespace {
const QLocale BRAZILIAN_PORTUGUESE(QLocale::Portuguese, QLocale::Brazil);

QString formatQuantity(std::int64_t quantity, int precision) {
    return BRAZILIAN_PORTUGUESE.toString(static_cast<double>(quantity) / 1000.0, 'f', precision);
}

QString formatPercentage(std::int64_t numerator, std::int64_t denominator) {
    if (denominator == 0) {
        return PhysicalCountDialog::tr("indisponível");
    }
    const double percent = 100.0 * static_cast<double>(numerator) / static_cast<double>(denominator);
    return BRAZILIAN_PORTUGUESE.toString(percent, 'f', 1) + QStringLiteral("%");
}
} // namespace

PhysicalCountDialog::PhysicalCountDialog(PhysicalCounts& counts, const QString& initialCode, QWidget* parent)
    : QDialog(parent), counts_(counts), ui_(std::make_unique<Ui::PhysicalCountDialog>()),
      quantityValidator_(new QDoubleValidator(0, MAX_QUANTITY, 3, this)) {
    ui_->setupUi(this);
    QLocale quantityLocale = BRAZILIAN_PORTUGUESE;
    quantityLocale.setNumberOptions(QLocale::RejectGroupSeparator);
    quantityValidator_->setLocale(quantityLocale);
    quantityValidator_->setNotation(QDoubleValidator::StandardNotation);
    ui_->physicalQuantity->setValidator(quantityValidator_);
    ui_->closeCountDialog->button(QDialogButtonBox::Close)->setText(tr("Fechar"));
    const QDate today = QDate::currentDate();
    ui_->countMonth->setDate(QDate(today.year(), today.month(), 1));
    ui_->countProductCode->setText(initialCode);

    connect(ui_->countMonth, &QDateEdit::dateChanged, this, [this] {
        ui_->countFeedback->clear();
        clearProduct();
        reloadSession();
    });
    connect(ui_->openCountSession, &QPushButton::clicked, this, &PhysicalCountDialog::openSession);
    connect(ui_->closeCountSession, &QPushButton::clicked, this, &PhysicalCountDialog::closeSession);
    connect(ui_->lookupCountProduct, &QPushButton::clicked, this, &PhysicalCountDialog::lookupProduct);
    connect(ui_->countProductCode, &QLineEdit::returnPressed, this, &PhysicalCountDialog::lookupProduct);
    connect(ui_->countProductCode, &QLineEdit::textChanged, this, &PhysicalCountDialog::clearProduct);
    connect(ui_->lookupPendingCount, &QPushButton::clicked, this, &PhysicalCountDialog::lookupPending);
    connect(ui_->recountProduct, &QPushButton::clicked, this, &PhysicalCountDialog::beginCount);
    connect(ui_->confirmPhysicalCount, &QPushButton::clicked, this, &PhysicalCountDialog::confirmCount);
    connect(ui_->physicalQuantity, &QLineEdit::returnPressed, this, &PhysicalCountDialog::confirmCount);
    connect(ui_->closeCountDialog, &QDialogButtonBox::rejected, this, &QDialog::reject);

    reloadSession();
    if (session_ && !initialCode.isEmpty()) {
        lookupProduct();
    }
}

PhysicalCountDialog::~PhysicalCountDialog() = default;

std::string PhysicalCountDialog::selectedMonth() const {
    return ui_->countMonth->date().toString(QStringLiteral("yyyy-MM")).toStdString();
}

void PhysicalCountDialog::reloadSession() {
    try {
        session_ = counts_.findSession(selectedMonth());
        renderSession();
    } catch (const std::exception&) {
        session_.reset();
        renderSession();
        ui_->openCountSession->setEnabled(false);
        ui_->countSummary->setText(tr("Não foi possível consultar a sessão. Reabra a janela para tentar novamente."));
    }
}

void PhysicalCountDialog::openSession() {
    try {
        session_ = counts_.openSession(selectedMonth(), QDateTime::currentSecsSinceEpoch());
        renderSession();
        ui_->countFeedback->clear();
    } catch (const std::exception&) {
        ui_->countFeedback->setText(tr("Não foi possível abrir a sessão. Tente novamente."));
    }
}

void PhysicalCountDialog::closeSession() {
    if (!session_ || session_->closedAt) {
        return;
    }
    if (QMessageBox::question(this, tr("Encerrar contagem mensal"),
                              tr("Encerrar a sessão e fixar os resultados deste mês?"),
                              QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    try {
        const bool closed = counts_.closeSession(session_->month, QDateTime::currentSecsSinceEpoch());
        if (closed) {
            ui_->countFeedback->setText(tr("Sessão encerrada."));
        } else {
            ui_->countFeedback->setText(tr("A sessão já foi encerrada."));
        }
        clearProduct();
        reloadSession();
    } catch (const std::exception&) {
        ui_->countFeedback->setText(tr("Não foi possível confirmar o encerramento."));
    }
}

void PhysicalCountDialog::renderSession() {
    const bool open = session_ && !session_->closedAt;
    ui_->openCountSession->setEnabled(!session_);
    ui_->closeCountSession->setEnabled(open);
    ui_->lookupCountProduct->setEnabled(session_.has_value());
    ui_->countProductCode->setEnabled(session_.has_value());
    ui_->lookupPendingCount->setEnabled(open && session_->counted < session_->planned);
    if (!session_) {
        ui_->countSummary->setText(tr("Ainda não há uma sessão neste mês."));
        return;
    }

    QString status = tr("Em andamento");
    if (session_->closedAt) {
        status = tr("Encerrada");
    }
    ui_->countSummary->setText(
        tr("%1 · Acurácia: %2 · Cobertura: %3\n"
           "Contados: %4 de %5 · Sem contagem: %6")
            .arg(status, formatPercentage(session_->matching, session_->counted),
                 formatPercentage(session_->counted, session_->planned))
            .arg(session_->counted).arg(session_->planned).arg(session_->planned - session_->counted));
}

void PhysicalCountDialog::clearProduct() {
    product_.reset();
    ui_->countProductDetails->clear();
    ui_->physicalQuantity->clear();
    ui_->physicalQuantity->setEnabled(false);
    ui_->confirmPhysicalCount->setEnabled(false);
    ui_->recountProduct->setEnabled(false);
}

void PhysicalCountDialog::lookupProduct() {
    clearProduct();
    ui_->countFeedback->clear();
    if (!session_) {
        return;
    }
    const QString code = ui_->countProductCode->text().trimmed();
    if (code.isEmpty()) {
        ui_->countFeedback->setText(tr("Informe o código do produto."));
        return;
    }
    try {
        product_ = counts_.findProduct(session_->month, code.toUtf8().toStdString());
        if (!product_) {
            ui_->countFeedback->setText(tr("Produto fora da lista prevista para esta sessão."));
            return;
        }
        renderProduct();
        if (!product_->observation) {
            beginCount();
        }
    } catch (const std::exception&) {
        ui_->countFeedback->setText(tr("Não foi possível consultar o produto."));
    }
}

void PhysicalCountDialog::lookupPending() {
    if (!session_) {
        return;
    }
    try {
        const std::optional<std::string> code = counts_.nextPending(session_->month);
        if (!code) {
            ui_->countFeedback->setText(tr("Todos os produtos previstos já foram contados."));
            reloadSession();
            return;
        }
        ui_->countProductCode->setText(QString::fromStdString(*code));
        lookupProduct();
    } catch (const std::exception&) {
        ui_->countFeedback->setText(tr("Não foi possível consultar os produtos pendentes."));
    }
}

void PhysicalCountDialog::renderProduct() {
    const CountProduct& product = *product_;
    QString details = tr("%1 · Saldo atual: %2 %3")
                          .arg(QString::fromStdString(product.name),
                               formatQuantity(product.balance, product.decimalPlaces),
                               QString::fromStdString(product.unit));
    if (product.observation) {
        const CountObservation& count = *product.observation;
        details += tr("\nÚltima contagem · Sistema: %1 · Físico: %2 · Diferença: %3\n%4 · %5")
                       .arg(formatQuantity(count.referenceBalance, 3), formatQuantity(count.physicalBalance, 3),
                            formatQuantity(count.physicalBalance - count.referenceBalance, 3),
                            QString::fromStdString(count.actor),
                            QDateTime::fromSecsSinceEpoch(count.recordedAt).toString(QStringLiteral("dd/MM/yyyy HH:mm")));
    }
    ui_->countProductDetails->setText(details);
    ui_->recountProduct->setEnabled(session_ && !session_->closedAt && product.observation.has_value());
}

void PhysicalCountDialog::beginCount() {
    if (!session_ || session_->closedAt || !product_) {
        return;
    }
    quantityValidator_->setDecimals(product_->decimalPlaces);
    ui_->physicalQuantity->setEnabled(true);
    ui_->confirmPhysicalCount->setEnabled(true);
    ui_->recountProduct->setEnabled(false);
    ui_->physicalQuantity->setFocus();
}

void PhysicalCountDialog::confirmCount() {
    if (!session_ || !product_ || session_->closedAt || !ui_->confirmPhysicalCount->isEnabled()) {
        return;
    }
    if (!ui_->physicalQuantity->hasAcceptableInput()) {
        ui_->countFeedback->setText(tr("Informe uma quantidade válida para a precisão do produto."));
        return;
    }
    const double quantity = quantityValidator_->locale().toDouble(ui_->physicalQuantity->text());
    std::int64_t revision = 0;
    if (product_->observation) {
        revision = product_->observation->revision;
    }
    const CountConfirmation confirmation{session_->month, product_->code, product_->stockVersion, revision,
                                         std::llround(quantity * 1000.0), QDateTime::currentSecsSinceEpoch(),
                                         "estoquista"};
    CountStatus status;
    try {
        status = counts_.confirm(confirmation);
    } catch (const std::exception&) {
        ui_->countFeedback->setText(tr("Não foi possível confirmar a gravação. Tente novamente."));
        return;
    }
    switch (status) {
        case CountStatus::Saved:
        case CountStatus::AlreadyRecorded:
            reloadSession();
            lookupProduct();
            if (product_) {
                ui_->countFeedback->setText(tr("Contagem registrada."));
            } else {
                ui_->countFeedback->setText(tr("Contagem registrada. Consulte novamente para atualizar a tela."));
            }
            return;
        case CountStatus::StockChanged:
            clearProduct();
            ui_->countFeedback->setText(tr("O saldo mudou. Consulte o produto e faça uma nova conferência."));
            return;
        case CountStatus::CountChanged:
            clearProduct();
            ui_->countFeedback->setText(tr("A contagem foi alterada. Consulte o produto antes de recontar."));
            return;
        case CountStatus::SessionClosed:
            clearProduct();
            reloadSession();
            ui_->countFeedback->setText(tr("A sessão foi encerrada."));
            return;
        case CountStatus::ProductNotPlanned:
            clearProduct();
            ui_->countFeedback->setText(tr("Produto fora da lista prevista."));
            return;
        case CountStatus::InvalidQuantity:
            ui_->countFeedback->setText(tr("Informe uma quantidade válida para a precisão do produto."));
            return;
    }
}

} // namespace gui
