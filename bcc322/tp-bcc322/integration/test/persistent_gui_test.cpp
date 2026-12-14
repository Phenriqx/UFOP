#include "../persistent_stock_service.hpp"
#include "../stock_indicators.hpp"
#include "gestao/persistence/sqlite_physical_counts.hpp"
#include "gestao/persistence/sqlite_quote_records.hpp"
#include "main_window.hpp"
#include "quote_controller.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDeadlineTimer>
#include <QDialog>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QProcess>
#include <QScopeGuard>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <iostream>

namespace gi = gestao::integration;
namespace gp = gestao::persistence;

namespace {

std::string databasePath;

bool permit(const std::string& actor, StockAction action) {
    if (action == StockAction::Query) {
        return actor == "leitor";
    }
    if (action == StockAction::Adjustment) {
        return actor == "gestor";
    }
    return actor == "estoquista";
}

StockServicePtr createStock() {
    return gestao::integration::createPersistentStockService({databasePath}, permit);
}

void registerProduct(StockService& service, const Product& product) {
    dynamic_cast<gestao::integration::PersistentStockService&>(service).registerProduct(product);
}

class WaitForWithdrawalRelease final : public Rule<WithdrawalData> {
public:
    bool allows(const WithdrawalData&) const override {
        std::cout << "ready\n" << std::flush;
        return std::cin.get() != EOF;
    }
};

int runWithdrawalWorker(const std::string& path, const std::string& reference) {
    gi::PersistentStockService stock(gp::createSqliteFactory({path}), permit);
    stock.addWithdrawalRule(std::make_shared<WaitForWithdrawalRelease>());
    const OperationResult result =
        stock.recordWithdrawal({"piso", 7, reference, WithdrawalPurpose::ORDER}, "estoquista");
    if (result.status == OperationStatus::SUCCESS) {
        return 0;
    }
    if (result.status == OperationStatus::INSUFFICIENT_BALANCE) {
        return 2;
    }

    return 3;
}

bool waitForWithdrawalReady(QProcess& worker) {
    const QDeadlineTimer deadline(10000);
    while (!worker.canReadLine()) {
        const qint64 remaining = deadline.remainingTime();
        if (remaining == 0 || !worker.waitForReadyRead(static_cast<int>(remaining))) {
            return false;
        }
    }

    return worker.readLine().trimmed() == QByteArray("ready");
}

class PersistentGuiTest : public QObject {
    Q_OBJECT

private slots:
    void physicalCountPreservesStockAndSurvivesReopen() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        databasePath = directory.filePath("physical-counts.sqlite").toStdString();
        const gp::SqliteConfig config{databasePath};
        gi::PersistentStockService writer(gp::createSqliteFactory(config), permit);
        for (const char* code : {"cimento", "piso", "areia"}) {
            writer.registerProduct({code, code, "saco", 0});
            QVERIFY(writer.recordReceipt({code, 40, "NF"}, "estoquista").success);
        }
        const std::string month = QDate::currentDate().toString("yyyy-MM").toStdString();
        {
            const std::shared_ptr<gestao::inventory::PhysicalCounts> counts = gp::createSqlitePhysicalCounts(config);
            gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true, nullptr, nullptr,
                                   nullptr, counts.get());
            window.show();
            QPushButton* open = window.findChild<QPushButton*>("openPhysicalCounts");
            QVERIFY(open && open->isVisible());
            bool finished = false;
            QTimer::singleShot(0, &window, [&] {
                QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                const QScopeGuard close([dialog] {
                    if (dialog) {
                        dialog->reject();
                    }
                });
                QVERIFY(dialog);
                QPushButton* start = dialog->findChild<QPushButton*>("openCountSession");
                QLineEdit* code = dialog->findChild<QLineEdit*>("countProductCode");
                QLineEdit* quantity = dialog->findChild<QLineEdit*>("physicalQuantity");
                QPushButton* lookup = dialog->findChild<QPushButton*>("lookupCountProduct");
                QPushButton* confirm = dialog->findChild<QPushButton*>("confirmPhysicalCount");
                QLabel* summary = dialog->findChild<QLabel*>("countSummary");
                QLabel* feedback = dialog->findChild<QLabel*>("countFeedback");
                QVERIFY(start && code && quantity && lookup && confirm && summary && feedback);
                start->click();
                QVERIFY(summary->text().contains("Acurácia: indisponível"));
                code->setText("cimento");
                lookup->click();
                QVERIFY(confirm->isEnabled());
                quantity->setText("40");
                confirm->click();
                QVERIFY(feedback->text().contains("Contagem registrada"));
                QVERIFY(summary->text().contains("Contados: 1 de 3"));
                QVERIFY(!confirm->isEnabled());
                QCOMPARE(writer.history().size(), 3U);
                QCOMPARE(writer.query({"cimento", ""}, "leitor").items.at(0).recordedBalance, 40.0);

                code->setText("piso");
                lookup->click();
                quantity->setText("38");
                confirm->click();
                QVERIFY(summary->text().contains("Acurácia: 50,0%"));
                QCOMPARE(writer.history().size(), 3U);

                code->setText("areia");
                lookup->click();
                QVERIFY(writer.recordReceipt({"areia", 1, "NF extra"}, "estoquista").success);
                quantity->setText("40");
                confirm->click();
                QVERIFY(feedback->text().contains("O saldo mudou"));
                QVERIFY(!confirm->isEnabled());
                QVERIFY(!counts->findProduct(month, "areia")->observation);
                finished = true;
            });
            open->click();
            QVERIFY(finished);
        }
        QVERIFY(writer.adjustInventory({"piso", 38, "Contagem física"}, "gestor").success);
        QCOMPARE(writer.query({"piso", ""}, "leitor").items.at(0).recordedBalance, 38.0);
        const std::shared_ptr<gestao::inventory::PhysicalCounts> counts = gp::createSqlitePhysicalCounts(config);
        gui::MainWindow reopened(createStock, nullptr, registerProduct, nullptr, true, nullptr, nullptr,
                                 nullptr, counts.get());
        reopened.show();
        QPushButton* open = reopened.findChild<QPushButton*>("openPhysicalCounts");
        QVERIFY(open);
        bool finished = false;
        QTimer::singleShot(0, &reopened, [&] {
            QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            const QScopeGuard close([dialog] {
                if (dialog) {
                    dialog->reject();
                }
            });
            QVERIFY(dialog);
            QLineEdit* code = dialog->findChild<QLineEdit*>("countProductCode");
            QPushButton* lookup = dialog->findChild<QPushButton*>("lookupCountProduct");
            QLabel* details = dialog->findChild<QLabel*>("countProductDetails");
            QLabel* summary = dialog->findChild<QLabel*>("countSummary");
            QVERIFY(code && lookup && details && summary);
            code->setText("piso");
            lookup->click();
            QVERIFY(details->text().contains("Saldo atual: 38"));
            QVERIFY(details->text().contains("Sistema: 40,000 · Físico: 38,000"));
            QVERIFY(summary->text().contains("Acurácia: 50,0%"));
            QVERIFY(summary->text().contains("Cobertura: 66,7%"));
            QVERIFY(summary->text().contains("Sem contagem: 1"));
            finished = true;
        });
        open->click();
        QVERIFY(finished);
    }

    void quoteTimingSurvivesReopen() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        databasePath = directory.filePath("quotes.sqlite").toStdString();
        const gp::SqliteConfig config{databasePath};
        const QString pdf = directory.filePath("orcamento.pdf");
        const gui::QuoteTime request = QDateTime::currentSecsSinceEpoch() / 60 * 60 - 1800;
        {
            gi::PersistentStockService stock(gp::createSqliteFactory(config), permit);
            stock.registerProduct({"cimento", "Cimento", "saco", 0});
            QVERIFY(stock.recordReceipt({"cimento", 40, "NF"}, "estoquista").success);
            const std::shared_ptr<gui::QuoteRecords> records = gp::createSqliteQuoteRecords(config);
            gui::QuoteController failed(records.get());
            failed.newDraft(request);
            failed.registerCustomer("Cliente");
            QVERIFY(failed.setSalePrice("cimento", 2500));
            QVERIFY(failed.addItem({"cimento", "Cimento", "saco"}, 1000));
            QCOMPARE(failed.issue(stock, request + 60, [](const gui::QuoteDraft&) { return false; }).status,
                     gui::QuoteIssueStatus::WriteFailed);
            const std::optional<gui::QuoteRecord> unissued = records->find(failed.draft().number);
            QVERIFY(unissued && !unissued->issuedAt);
            QVERIFY(!records->recordFirstSend(failed.draft().number, 1, request + 120, request + 120));
        }

        int number = 0;
        {
            const std::shared_ptr<gui::QuoteRecords> records = gp::createSqliteQuoteRecords(config);
            gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true, nullptr, nullptr,
                                   records.get());
            window.show();
            QPushButton* open = window.findChild<QPushButton*>("openQuotesButton");
            QVERIFY(open);
            open->click();
            QDateTimeEdit* requested = window.findChild<QDateTimeEdit*>("quoteRequestedAt");
            QLineEdit* customer = window.findChild<QLineEdit*>("quoteCustomerName");
            QPushButton* addCustomer = window.findChild<QPushButton*>("registerQuoteCustomer");
            QLineEdit* product = window.findChild<QLineEdit*>("quoteSearch");
            QPushButton* search = window.findChild<QPushButton*>("quoteSearchButton");
            QLineEdit* price = window.findChild<QLineEdit*>("quoteSalePrice");
            QPushButton* setPrice = window.findChild<QPushButton*>("setQuoteSalePrice");
            QPushButton* add = window.findChild<QPushButton*>("addQuoteItem");
            QPushButton* save = window.findChild<QPushButton*>("saveQuoteDraft");
            QPushButton* issue = window.findChild<QPushButton*>("issueQuotePdf");
            QComboBox* drafts = window.findChild<QComboBox*>("savedQuotes");
            QLabel* status = window.findChild<QLabel*>("quoteStatus");
            QVERIFY(requested && customer && addCustomer && product && search && price && setPrice &&
                    add && save && issue && drafts && status);
            requested->setDateTime(QDateTime::fromSecsSinceEpoch(request));
            customer->setText("Cliente");
            addCustomer->click();
            product->setText("cimento");
            search->click();
            price->setText("25,00");
            setPrice->click();
            add->click();
            save->click();
            number = drafts->currentData().toInt();
            QVERIFY(number > 1 && !requested->isEnabled());

            QTimer::singleShot(0, &window, [&] {
                QDialog* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QFileDialog* picker = qobject_cast<QFileDialog*>(modal);
                if (picker) {
                    picker->selectFile(pdf);
                    QMetaObject::invokeMethod(picker, "accept");
                    if (picker->isVisible()) {
                        picker->reject();
                    }
                } else if (modal) {
                    modal->reject();
                }
            });
            issue->click();
            QFile savedPdf(pdf);
            QVERIFY(savedPdf.open(QIODevice::ReadOnly));
            QCOMPARE(savedPdf.read(5), QByteArray("%PDF-"));
            QVERIFY(status->text().contains("PDF versão 1"));
        }

        gui::QuoteTime confirmed = 0;
        {
            const std::shared_ptr<gui::QuoteRecords> records = gp::createSqliteQuoteRecords(config);
            const std::optional<gui::QuoteRecord> issued = records->find(number);
            QVERIFY(issued && issued->issuedAt && issued->requestedAt == request &&
                    issued->pdfVersion == 1 && !issued->sentAt);
            gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true, nullptr, nullptr,
                                   records.get());
            window.show();
            QPushButton* open = window.findChild<QPushButton*>("openQuotesButton");
            QVERIFY(open);
            open->click();
            QPushButton* tracking = window.findChild<QPushButton*>("openQuoteTracking");
            QVERIFY(tracking && tracking->isVisible());
            bool finished = false;
            QTimer::singleShot(0, &window, [&] {
                QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                const QScopeGuard close([dialog] {
                    if (dialog) {
                        dialog->reject();
                    }
                });
                QVERIFY(dialog && dialog->objectName() == "quoteTrackingDialog");
                QSpinBox* lookup = dialog->findChild<QSpinBox*>("trackedQuoteNumber");
                QPushButton* find = dialog->findChild<QPushButton*>("findTrackedQuote");
                QPushButton* send = dialog->findChild<QPushButton*>("sendTrackedQuote");
                QLabel* details = dialog->findChild<QLabel*>("trackedQuoteDetails");
                QDateEdit* from = dialog->findChild<QDateEdit*>("quotePeriodFrom");
                QPushButton* calculate = dialog->findChild<QPushButton*>("calculateQuoteTiming");
                QLabel* timing = dialog->findChild<QLabel*>("quoteTimingResult");
                QVERIFY(lookup && find && send && details && from && calculate && timing);
                lookup->setValue(number);
                find->click();
                QVERIFY(send->isEnabled() && details->text().contains("PDF versão 1"));
                QTimer::singleShot(0, dialog, [&] {
                    QDialog* confirmation = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!confirmation || confirmation == dialog) {
                        return;
                    }
                    QDateTimeEdit* time = confirmation->findChild<QDateTimeEdit*>("quoteSentAt");
                    if (time) {
                        confirmed = time->dateTime().toSecsSinceEpoch();
                        confirmation->accept();
                    } else {
                        confirmation->reject();
                    }
                });
                send->click();
                QVERIFY(confirmed != 0 && !send->isEnabled() && details->text().contains("Primeiro envio"));
                from->setDate(QDateTime::fromSecsSinceEpoch(request).date());
                calculate->click();
                QVERIFY(timing->text().contains("Enviados: 1") && timing->text().contains("Pendentes: 1"));
                finished = true;
            });
            tracking->click();
            QVERIFY(finished);
        }
        const std::shared_ptr<gui::QuoteRecords> reopened = gp::createSqliteQuoteRecords(config);
        const std::optional<gui::QuoteRecord> sent = reopened->find(number);
        QVERIFY(sent && sent->sentAt == confirmed);
        QVERIFY(reopened->allocate(request) > number);
    }

    void quoteAvailabilityReadsPersistedBalance() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const gp::SqliteConfig config{directory.filePath(QStringLiteral("quote.sqlite")).toStdString()};
        gi::PersistentStockService writer(gp::createSqliteFactory(config), permit);
        writer.registerProduct({"areia", "Areia", "kg", 3});
        QVERIFY(writer.recordReceipt({"areia", 1.625, "NF"}, "estoquista").success);

        const gi::PersistentStockService reader(gp::createSqliteFactory(config), permit);
        const std::vector<gui::QuoteItem> items{{{"areia", "Areia", "kg"}, 1650, 1250}};
        const std::vector<gui::QuoteAvailability> first = gui::simulateQuoteAvailability(reader, items);
        QCOMPARE(first.size(), 1U);
        QCOMPARE(first.front().status, gui::QuoteAvailabilityStatus::Insufficient);
        QCOMPARE(first.front().projected.value_or(0), -25);
        QCOMPARE(reader.history().size(), 1U);

        QVERIFY(writer.recordReceipt({"areia", 0.5, "NF 2"}, "estoquista").success);
        const std::vector<gui::QuoteAvailability> next = gui::simulateQuoteAvailability(reader, items);
        QCOMPARE(next.front().status, gui::QuoteAvailabilityStatus::Available);
        QCOMPARE(next.front().projected.value_or(0), 475);
        QCOMPARE(reader.history().size(), 2U);
    }

    void registerMoveAndReopen() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        databasePath = (directory.path() + QStringLiteral("/stock.sqlite")).toUtf8().toStdString();

        {
            gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true,
                                   gi::persistentMovementIndicators);
            QComboBox* actions = window.findChild<QComboBox*>(QStringLiteral("actionBox"));
            QLineEdit* code = window.findChild<QLineEdit*>(QStringLiteral("codeEdit"));
            QLineEdit* name = window.findChild<QLineEdit*>(QStringLiteral("nameEdit"));
            QLineEdit* quantity = window.findChild<QLineEdit*>(QStringLiteral("quantityEdit"));
            QLineEdit* reference = window.findChild<QLineEdit*>(QStringLiteral("referenceEdit"));
            QPushButton* execute = window.findChild<QPushButton*>(QStringLiteral("executeButton"));
            QLabel* movements = window.findChild<QLabel*>(QStringLiteral("movementTotalValue"));
            QPushButton* reset = window.findChild<QPushButton*>(QStringLiteral("resetButton"));
            QVERIFY(actions && code && name && quantity && reference && execute && movements && reset);
            QVERIFY(reset->isHidden());
            window.show();

            actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::RegisterProduct)));
            code->setText(QStringLiteral("cimento"));
            name->setText(QStringLiteral("Cimento"));
            QTest::mouseClick(execute, Qt::LeftButton);

            actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
            quantity->setText(QStringLiteral("40"));
            reference->setText(QStringLiteral("NF 1"));
            QTest::mouseClick(execute, Qt::LeftButton);
            QCOMPARE(movements->text(), QStringLiteral("1"));
        }

        {
            gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true,
                                   gi::persistentMovementIndicators);
            QComboBox* actions = window.findChild<QComboBox*>(QStringLiteral("actionBox"));
            QLineEdit* code = window.findChild<QLineEdit*>(QStringLiteral("codeEdit"));
            QPushButton* execute = window.findChild<QPushButton*>(QStringLiteral("executeButton"));
            QTableWidget* table = window.findChild<QTableWidget*>(QStringLiteral("stockTable"));
            QLabel* movements = window.findChild<QLabel*>(QStringLiteral("movementTotalValue"));
            QLabel* displayed = window.findChild<QLabel*>(QStringLiteral("kpiDisplayedValue"));
            QVERIFY(actions && code && execute && table && movements && displayed);
            window.show();

            actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
            code->setText(QStringLiteral("cimento"));
            QTest::mouseClick(execute, Qt::LeftButton);
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 2)->text(), QStringLiteral("40"));
            QCOMPARE(movements->text(), QStringLiteral("1"));
            QCOMPARE(displayed->text(), QStringLiteral("1"));
        }
    }

    void movementHistoryFiltersAndPagesPersistedRecords() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        databasePath = directory.filePath(QStringLiteral("history.sqlite")).toStdString();
        {
            gi::PersistentStockService stock(gp::createSqliteFactory({databasePath}), permit);
            stock.registerProduct({"areia", "Areia", "kg", 3});
            stock.registerProduct({"piso", "Piso", "unidade", 0});
            stock.registerProduct({"cimento", "Cimento", "saco", 0});
            QVERIFY(stock.recordReceipt({"areia", 1.625, "NF areia"}, "estoquista").success);
            for (int index = 0; index < 19; ++index) {
                QVERIFY(stock.recordReceipt({"areia", 1, "NF areia"}, "estoquista").success);
            }
            QVERIFY(stock.recordReceipt({"piso", 4, "NF piso"}, "estoquista").success);
            QVERIFY(stock.adjustInventory({"areia", 20, "contagem física"}, "gestor").success);
            QCOMPARE(stock.historyPage("@", "estoquista", {21, 0}).status, QueryStatus::ACCESS_DENIED);
        }

        gui::MainWindow window(createStock, nullptr, registerProduct, nullptr, true,
                               gi::persistentMovementIndicators, gi::readPersistentHistory);
        window.show();
        QLineEdit* stockCode = window.findChild<QLineEdit*>("codeEdit");
        QPushButton* history = window.findChild<QPushButton*>("openMovementHistoryButton");
        QVERIFY(stockCode && history && history->isVisible());
        stockCode->setText("areia");

        bool finished = false;
        QTimer::singleShot(0, &window, [&] {
            QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            const QScopeGuard closeDialog([dialog] {
                if (dialog) {
                    dialog->reject();
                }
            });
            QVERIFY(dialog && dialog->objectName() == QStringLiteral("movementHistoryDialog"));
            QTableWidget* table = dialog->findChild<QTableWidget*>("movementHistoryTable");
            QLineEdit* code = dialog->findChild<QLineEdit*>("movementHistoryCode");
            QLabel* feedback = dialog->findChild<QLabel*>("movementHistoryFeedback");
            QPushButton* previous = dialog->findChild<QPushButton*>("movementHistoryPrevious");
            QPushButton* next = dialog->findChild<QPushButton*>("movementHistoryNext");
            QVERIFY(table && code && feedback && previous && next);
            QCOMPARE(table->rowCount(), 20);
            QCOMPARE(table->item(0, 0)->text(), QStringLiteral("MOV-1"));
            QCOMPARE(table->item(0, 3)->text(), QLocale().toString(1.625, 'g', 13));
            QCOMPARE(table->item(19, 0)->text(), QStringLiteral("MOV-20"));
            QVERIFY(!previous->isEnabled() && next->isEnabled());

            next->click();
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 0)->text(), QStringLiteral("MOV-22"));
            QCOMPARE(table->item(0, 2)->text(), QStringLiteral("Ajuste"));
            QCOMPARE(table->item(0, 6)->text(), QStringLiteral("gestor"));
            QVERIFY(table->item(0, 7)->text().contains(QStringLiteral("contagem física")));
            QVERIFY(previous->isEnabled() && !next->isEnabled());
            previous->click();
            QCOMPARE(table->item(0, 0)->text(), QStringLiteral("MOV-1"));

            code->setText(" piso ");
            QTest::keyClick(code, Qt::Key_Return);
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 0)->text(), QStringLiteral("MOV-21"));
            QCOMPARE(table->item(0, 7)->text(), QStringLiteral("NF piso"));
            QVERIFY(!previous->isEnabled() && !next->isEnabled());

            code->setText("cimento");
            QTest::keyClick(code, Qt::Key_Return);
            QCOMPARE(table->rowCount(), 0);
            QVERIFY(feedback->text().contains(QStringLiteral("Nenhuma movimentação")));
            code->setText("ausente");
            QTest::keyClick(code, Qt::Key_Return);
            QVERIFY(feedback->text().contains(QStringLiteral("não cadastrado")));
            code->setText("@");
            QTest::keyClick(code, Qt::Key_Return);
            QVERIFY(feedback->text().contains(QStringLiteral("inválido")));
            code->clear();
            QTest::keyClick(code, Qt::Key_Return);
            QVERIFY(feedback->text().contains(QStringLiteral("Informe o código")));
            finished = true;
        });
        QTest::mouseClick(history, Qt::LeftButton);
        QVERIFY(finished);
    }

    void withdrawalsFromSeparateProcesses() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("concurrent.sqlite"));
        gi::PersistentStockService stock(gp::createSqliteFactory({path.toStdString()}), permit);
        stock.registerProduct({"piso", "Piso", "unidade", 0});
        QVERIFY(stock.recordReceipt({"piso", 10, "NF"}, "estoquista").success);

        QProcess first;
        QProcess second;
        first.start(QCoreApplication::applicationFilePath(), {"--withdraw-worker", path, "pedido-1"});
        QVERIFY2(waitForWithdrawalReady(first), first.readAllStandardError().constData());
        second.start(QCoreApplication::applicationFilePath(), {"--withdraw-worker", path, "pedido-2"});
        QVERIFY2(waitForWithdrawalReady(second), second.readAllStandardError().constData());

        QCOMPARE(first.write("go\n"), 3);
        QVERIFY(first.waitForFinished());
        QCOMPARE(first.exitStatus(), QProcess::NormalExit);
        QCOMPARE(first.exitCode(), 0);
        QCOMPARE(second.write("go\n"), 3);
        QVERIFY(second.waitForFinished());
        QCOMPARE(second.exitStatus(), QProcess::NormalExit);
        QCOMPARE(second.exitCode(), 2);

        QCOMPARE(stock.query({"piso", ""}, "leitor").items.at(0).recordedBalance, 3.0);
        const std::vector<StockMovement> history = stock.history();
        QCOMPARE(history.size(), 2U);
        QCOMPARE(history.back().reference, std::string("pedido-1"));
    }

    void indicatorsOnLargeHistory() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const gp::SqliteConfig config{directory.filePath(QStringLiteral("large.sqlite")).toStdString()};
        const gp::FactoryHandle factory = gp::createSqliteFactory(config);
        const gp::UnitOfWorkHandle writer = factory->createUnitOfWork();
        writer->stock().add({"piso", "Piso", "unidade", 0, 0, 0});
        const std::int64_t count = 12000;
        for (std::int64_t index = 0; index < count; index += 3) {
            writer->stock().recordChange({std::to_string(index), "piso", index, 2000, "receipt", "estoquista",
                                          "2026-12-09T12:00:00Z", "NF", {}, {}});
            writer->stock().recordChange({std::to_string(index + 1), "piso", index + 1, 1000, "withdrawal",
                                          "estoquista", "2026-12-09T12:00:00Z", "pedido", {}, std::string("order")});
            writer->stock().recordChange({std::to_string(index + 2), "piso", index + 2, 0, "adjustment", "gestor",
                                          "2026-12-09T12:00:00Z", "inventario", std::string("contagem"), {}});
        }
        writer->commit();

        gi::PersistentStockService stock(gp::createSqliteFactory(config), permit);
        QElapsedTimer timer;
        timer.start();
        const gui::MovementSummary previous = gui::summarizeMovements(stock.history());
        const qint64 fullHistoryUs = timer.nsecsElapsed() / 1000;
        timer.restart();
        const gui::MovementSummary current = gi::persistentMovementIndicators(stock);
        const qint64 indicatorsUs = timer.nsecsElapsed() / 1000;
        QCOMPARE(current.receipts, previous.receipts);
        QCOMPARE(current.withdrawals, previous.withdrawals);
        QCOMPARE(current.adjustments, previous.adjustments);
        QCOMPARE(current.total, static_cast<std::size_t>(count));
        qInfo().noquote() << "Indicadores com" << count << "movimentos: historico completo"
                          << fullHistoryUs << "us, agregacao" << indicatorsUs << "us";
    }
};

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && QByteArray(argv[1]) == "--withdraw-worker") {
        QCoreApplication app(argc, argv);
        const QStringList args = app.arguments();
        return runWithdrawalWorker(args.at(2).toStdString(), args.at(3).toStdString());
    }

    QApplication app(argc, argv);
    PersistentGuiTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "persistent_gui_test.moc"
